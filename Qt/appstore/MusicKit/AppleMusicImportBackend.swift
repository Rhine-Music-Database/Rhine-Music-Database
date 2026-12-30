#if !USE_MUSICKIT_MOCK && !USE_MUSICKIT_LOCAL
import Foundation
import MusicKit

/// 基于原生 MusicKit 与 Apple Music Web API 的导入后端实现。
/// 负责目录搜索、喜爱歌曲查重、分批写入与限流/单曲回退。
struct AppleMusicImportBackend: PlaylistImportBackend {
    static let isrcLookupChunkSize = 25
    static let favoriteCheckChunkSize = 50
    static let favoriteWriteChunkSize = 10
    static let playlistWriteChunkSize = 15

    let addFavoriteSongsToLibrary: Bool
    let addPlaylistSongsToLibrary: Bool

    init(
        addFavoriteSongsToLibrary: Bool = false,
        addPlaylistSongsToLibrary: Bool = false
    ) {
        self.addFavoriteSongsToLibrary = addFavoriteSongsToLibrary
        self.addPlaylistSongsToLibrary = addPlaylistSongsToLibrary
    }

    func lookupByISRC(_ isrc: String) async throws -> [CatalogCandidate] {
        let cleaned = isrc.trimmingCharacters(in: .whitespacesAndNewlines).uppercased()
        guard !cleaned.isEmpty else {
            return []
        }
        return try await lookupByISRCs([cleaned])[cleaned] ?? []
    }

    func lookupByISRCs(_ isrcs: [String]) async throws -> [String: [CatalogCandidate]] {
        var normalized = [String]()
        var seen = Set<String>()
        for raw in isrcs {
            let cleaned = raw.trimmingCharacters(in: .whitespacesAndNewlines).uppercased()
            if !cleaned.isEmpty, seen.insert(cleaned).inserted {
                normalized.append(cleaned)
            }
        }
        guard !normalized.isEmpty else {
            return [:]
        }
        let country = try await Catalog.countryCode()
        var grouped = [String: [CatalogCandidate]]()
        for start in stride(from: 0, to: normalized.count, by: Self.isrcLookupChunkSize) {
            try Task.checkCancellation()
            let end = min(start + Self.isrcLookupChunkSize, normalized.count)
            let chunk = Array(normalized[start..<end])
            let response = try await withBackoff {
                try await Catalog.fetch(
                    "/v1/catalog/\(country)/songs",
                    ["filter[isrc]": chunk.joined(separator: ",")],
                    cacheSongs: false
                )
            }
            for candidate in response.rows.compactMap(candidateFromRow) {
                let key = candidate.isrc.trimmingCharacters(in: .whitespacesAndNewlines).uppercased()
                guard !key.isEmpty else {
                    continue
                }
                grouped[key, default: []].append(candidate)
            }
        }
        return grouped
    }

    func searchCatalog(query: String, limit: Int) async throws -> [CatalogCandidate] {
        try Task.checkCancellation()
        let clampedLimit = max(1, min(25, limit))
        var request = MusicCatalogSearchRequest(term: query, types: [Song.self])
        request.limit = clampedLimit

        do {
            let response = try await request.response()
            return response.songs.map { song in
                CatalogCandidate(
                    catalogId: song.id.rawValue,
                    title: song.title,
                    artistName: song.artistName,
                    albumTitle: song.albumTitle ?? "",
                    durationMs: Int(((song.duration ?? 0) * 1000).rounded()),
                    isrc: song.isrc ?? "",
                    isPlayable: song.playParameters != nil,
                    rawSong: song
                )
            }
        } catch is CancellationError {
            throw CancellationError()
        } catch {
            // 原生搜索偶发失败时退避重试一次，仍失败则回退 Web API 搜索。
            try await Task.sleep(nanoseconds: 500_000_000)
            try Task.checkCancellation()
            if let retryResponse = try? await request.response() {
                return retryResponse.songs.map { song in
                    CatalogCandidate(
                        catalogId: song.id.rawValue,
                        title: song.title,
                        artistName: song.artistName,
                        albumTitle: song.albumTitle ?? "",
                        durationMs: Int(((song.duration ?? 0) * 1000).rounded()),
                        isrc: song.isrc ?? "",
                        isPlayable: song.playParameters != nil,
                        rawSong: song
                    )
                }
            }
        }

        // 回退到 Apple Music Catalog REST 搜索接口，提高中文与跨区检索稳定性。
        let country = try await Catalog.countryCode()
        let response = try await withBackoff {
            try await Catalog.fetch(
                "/v1/catalog/\(country)/search",
                ["term": query, "types": "songs", "limit": String(clampedLimit)],
                cacheSongs: false
            )
        }
        let songRows = response.object("results").object("songs").rows
        return songRows.compactMap(candidateFromRow)
    }

    private func candidateFromRow(_ row: Object) -> CatalogCandidate? {
        guard let item = Resources.item(row) else {
            return nil
        }
        let attributes = row.object("attributes")
        let hasPlayParams = !attributes.object("playParams").isEmpty
        return CatalogCandidate(
            catalogId: item.text("catalogId").isEmpty ? item.text("id") : item.text("catalogId"),
            title: item.text("title"),
            artistName: item.text("artist"),
            albumTitle: item.text("album"),
            durationMs: item["duration"] as? Int ?? 0,
            isrc: item.text("isrc"),
            isPlayable: hasPlayParams
        )
    }

    func existingFavoritesIndex(candidateCatalogIDs: [String]) async throws -> ExistingTrackIndex {
        var index = ExistingTrackIndex()
        let catalogPrefix = "/v1/catalog/" + (try await Catalog.countryCode())

        // 第一步：直接向 Apple Music 查询候选目录 ID 的 inFavorites 状态。
        for start in stride(from: 0, to: candidateCatalogIDs.count, by: Self.favoriteCheckChunkSize) {
            try Task.checkCancellation()
            let end = min(start + Self.favoriteCheckChunkSize, candidateCatalogIDs.count)
            let chunk = Array(candidateCatalogIDs[start..<end])
            let states = try await withBackoff {
                try await Catalog.favorites("song", chunk, catalogPrefix)
            }
            for (catalogID, state) in states {
                if state as? String == "subscribed" {
                    index.catalogIDs.insert(catalogID)
                }
            }
        }

        // 第二步：尽力扫描系统“喜爱歌曲”歌单，补齐 ISRC 与归一化指纹以拦截跨上架重复。
        do {
            let playlists = try await Catalog.all("/v1/me/library/playlists", ["limit": "100"])
            if let favoriteRow = playlists.first(where: Resources.isFavoritePlaylist) {
                let rawID = try Resources.identifier(favoriteRow.text("id"))
                let rows = try await Catalog.all(
                    "/v1/me/library/playlists/\(rawID)/tracks",
                    ["include": "catalog", "limit": "100"]
                )
                for row in rows where row.text("type").hasSuffix("songs") {
                    guard let item = Resources.item(row) else {
                        continue
                    }
                    let catalogID = item.text("catalogId")
                    if !catalogID.isEmpty {
                        index.catalogIDs.insert(catalogID)
                    }
                    let isrc = item.text("isrc").trimmingCharacters(in: .whitespacesAndNewlines).uppercased()
                    if !isrc.isEmpty {
                        index.isrcs.insert(isrc)
                    }
                    let candidate = CatalogCandidate(
                        catalogId: catalogID.isEmpty ? item.text("id") : catalogID,
                        title: item.text("title"),
                        artistName: item.text("artist"),
                        albumTitle: item.text("album"),
                        durationMs: item["duration"] as? Int ?? 0,
                        isrc: isrc
                    )
                    let fingerprint = TrackMatcher.candidateFingerprint(for: candidate)
                    if !fingerprint.isEmpty {
                        index.fingerprints.insert(fingerprint)
                    }
                }
            }
        } catch is CancellationError {
            throw CancellationError()
        } catch {
            // 系统喜爱歌单读取失败时不阻断主流程，仍保留第一步的 catalogID 精确查重。
        }

        return index
    }

    func addToFavorites(
        candidates: [CatalogCandidate],
        onProgress: @Sendable (Int, String) -> Void = { _, _ in }
    ) async throws -> BatchWriteResult {
        try await ensureCloudLibraryAvailable()
        var succeeded = 0
        var processed = 0
        var failed = [FailedWriteEntry]()

        // /v1/me/favorites 逐首写入更稳定，并支持退避重试。
        for candidate in candidates {
            try Task.checkCancellation()
            do {
                let safeID = try Resources.identifier(candidate.catalogId)
                try await postWithBackoff("/v1/me/favorites", params: ["ids[songs]": safeID])
                // 仅在用户开启应用内“添加喜爱歌曲到资料库”时主动补写 /v1/me/library。
                if addFavoriteSongsToLibrary {
                    do {
                        try await postWithBackoff("/v1/me/library", params: ["ids[songs]": safeID])
                    } catch is CancellationError {
                        throw CancellationError()
                    } catch {
                        // 喜爱状态已受理，加入资料库失败不回滚已写入的喜爱计数。
                    }
                }
                succeeded += 1
            } catch is CancellationError {
                throw CancellationError()
            } catch {
                failed.append(FailedWriteEntry(
                    candidate: candidate,
                    message: error.localizedDescription
                ))
            }
            processed += 1
            onProgress(processed, candidate.title)
        }

        return BatchWriteResult(succeededCount: succeeded, failed: failed)
    }

    func createPlaylistAndAdd(
        name: String,
        description: String,
        candidates: [CatalogCandidate],
        onProgress: @Sendable (Int, String) -> Void = { _, _ in }
    ) async throws -> PlaylistWriteResult {
        try await ensureCloudLibraryAvailable()
#if os(macOS)
        let item = try await LibraryWrites.createPlaylist(name: name, description: description)
        let id = item.text("id")
        let result = try await appendToPlaylist(playlistID: id, candidates: candidates, onProgress: onProgress)
        return PlaylistWriteResult(playlistID: id, playlistName: name,
            succeededCount: result.succeededCount, failed: result.failed)
#else
        let library = MusicLibrary.shared
        var playlist = try await library.createPlaylist(name: name, description: description)
        let rawPlaylistID = playlist.id.rawValue
        LibraryWrites.recordCreation(playlist)

        var succeeded = 0
        var processed = 0
        var failed = [FailedWriteEntry]()
        var writtenIDs = Set<String>()
        var libraryCandidateIDs = [String]()

        for start in stride(from: 0, to: candidates.count, by: Self.playlistWriteChunkSize) {
            try Task.checkCancellation()
            let end = min(start + Self.playlistWriteChunkSize, candidates.count)
            let chunk = Array(candidates[start..<end]).filter { !writtenIDs.contains($0.catalogId) }
            guard !chunk.isEmpty else {
                continue
            }

            let payloadRows: [Object] = chunk.map { candidate in
                ["id": candidate.catalogId, "type": "songs"]
            }
            // 优先使用 REST 分批追加，保持跨平台一致性与大歌单写入吞吐。
            do {
                try await postWithBackoff(
                    "/v1/me/library/playlists/\(try Resources.identifier(rawPlaylistID))/tracks",
                    body: ["data": payloadRows]
                )
                for candidate in chunk {
                    writtenIDs.insert(candidate.catalogId)
                    libraryCandidateIDs.append(candidate.catalogId)
                }
                succeeded += chunk.count
                processed += chunk.count
                onProgress(processed, chunk.last?.title ?? "")
            } catch is CancellationError {
                throw CancellationError()
            } catch {
                // 分批追加失败时退避 600ms，逐首兜底调用原生 MusicLibrary.shared.add。
                try await Task.sleep(nanoseconds: 600_000_000)
                for candidate in chunk {
                    try Task.checkCancellation()
                    guard !writtenIDs.contains(candidate.catalogId) else {
                        continue
                    }
                    do {
                        let song: Song
                        if let cached = candidate.rawSong as? Song {
                            song = cached
                        } else {
                            song = try await LibraryWrites.song(candidate.catalogId)
                        }
                        playlist = try await library.add(song, to: playlist)
                        writtenIDs.insert(candidate.catalogId)
                        libraryCandidateIDs.append(candidate.catalogId)
                        succeeded += 1
                    } catch is CancellationError {
                        throw CancellationError()
                    } catch {
                        failed.append(FailedWriteEntry(
                            candidate: candidate,
                            message: error.localizedDescription
                        ))
                    }
                    processed += 1
                    onProgress(processed, candidate.title)
                }
            }
        }

        if addPlaylistSongsToLibrary {
            try await addCatalogSongsToLibrary(libraryCandidateIDs)
        }

        return PlaylistWriteResult(
            playlistID: "library-" + rawPlaylistID,
            playlistName: name,
            succeededCount: succeeded,
            failed: failed
        )
#endif
    }

    func appendToPlaylist(
        playlistID: String,
        candidates: [CatalogCandidate],
        onProgress: @Sendable (Int, String) -> Void = { _, _ in }
    ) async throws -> BatchWriteResult {
        try await ensureCloudLibraryAvailable()
        let rawPlaylistID = try Resources.rawPlaylistID(playlistID)

        var succeeded = 0
        var processed = 0
        var failed = [FailedWriteEntry]()
        var writtenIDs = Set<String>()
        var libraryCandidateIDs = [String]()
#if os(iOS)
        let library = MusicLibrary.shared
        var cachedNativePlaylist: Playlist?
        var triedNativeLookup = false
#endif

        for start in stride(from: 0, to: candidates.count, by: Self.playlistWriteChunkSize) {
            try Task.checkCancellation()
            let end = min(start + Self.playlistWriteChunkSize, candidates.count)
            let chunk = Array(candidates[start..<end]).filter { !writtenIDs.contains($0.catalogId) }
            guard !chunk.isEmpty else {
                continue
            }

            let payloadRows: [Object] = chunk.map { candidate in
                ["id": candidate.catalogId, "type": "songs"]
            }
            // 优先走 REST 分批追加。
            do {
                try await postWithBackoff(
                    "/v1/me/library/playlists/\(rawPlaylistID)/tracks",
                    body: ["data": payloadRows]
                )
                for candidate in chunk {
                    writtenIDs.insert(candidate.catalogId)
                    libraryCandidateIDs.append(candidate.catalogId)
                }
                succeeded += chunk.count
                processed += chunk.count
                onProgress(processed, chunk.last?.title ?? "")
            } catch is CancellationError {
                throw CancellationError()
            } catch {
                // 分批失败时先降级为逐首 REST，仍失败则尝试原生 MusicLibrary.shared.add 兜底。
                for candidate in chunk {
                    try Task.checkCancellation()
                    guard !writtenIDs.contains(candidate.catalogId) else {
                        continue
                    }
                    do {
                        let safeID = try Resources.identifier(candidate.catalogId)
                        try await postWithBackoff(
                            "/v1/me/library/playlists/\(rawPlaylistID)/tracks",
                            body: ["data": [["id": safeID, "type": "songs"]]]
                        )
                        writtenIDs.insert(candidate.catalogId)
                        libraryCandidateIDs.append(candidate.catalogId)
                        succeeded += 1
                    } catch is CancellationError {
                        throw CancellationError()
                    } catch let restError {
#if os(iOS)
                        if !triedNativeLookup {
                            triedNativeLookup = true
                            cachedNativePlaylist = try? await LibraryWrites.nativePlaylist(playlistID)
                        }
                        if let currentPlaylist = cachedNativePlaylist {
                            do {
                                let song: Song
                                if let cached = candidate.rawSong as? Song {
                                    song = cached
                                } else {
                                    song = try await LibraryWrites.song(candidate.catalogId)
                                }
                                cachedNativePlaylist = try await library.add(song, to: currentPlaylist)
                                writtenIDs.insert(candidate.catalogId)
                                libraryCandidateIDs.append(candidate.catalogId)
                                succeeded += 1
                                processed += 1
                                onProgress(processed, candidate.title)
                                continue
                            } catch is CancellationError {
                                throw CancellationError()
                            } catch {
                                // 原生兜底同样失败时记录原始错误，避免掩盖 REST 失败原因。
                            }
                        }
#endif
                        failed.append(FailedWriteEntry(
                            candidate: candidate,
                            message: restError.localizedDescription
                        ))
                    }
                    processed += 1
                    onProgress(processed, candidate.title)
                }
            }
        }

        if addPlaylistSongsToLibrary {
            try await addCatalogSongsToLibrary(libraryCandidateIDs)
        }

        return BatchWriteResult(succeededCount: succeeded, failed: failed)
    }

    /// 仅在用户开启“添加播放列表歌曲到资料库”时，按批补写目录曲目到资料库。
    private func addCatalogSongsToLibrary(_ catalogIDs: [String]) async throws {
        var normalized = [String]()
        var seen = Set<String>()
        for rawID in catalogIDs {
            guard !rawID.hasPrefix("library-"),
                let safeID = try? Resources.identifier(rawID),
                seen.insert(safeID).inserted else {
                continue
            }
            normalized.append(safeID)
        }
        guard !normalized.isEmpty else {
            return
        }
        for start in stride(from: 0, to: normalized.count, by: Self.playlistWriteChunkSize) {
            try Task.checkCancellation()
            let end = min(start + Self.playlistWriteChunkSize, normalized.count)
            let chunk = Array(normalized[start..<end])
            do {
                try await postWithBackoff(
                    "/v1/me/library",
                    params: ["ids[songs]": chunk.joined(separator: ",")]
                )
            } catch is CancellationError {
                throw CancellationError()
            } catch {
                // 歌单写入已成功，补写资料库失败不回滚已写入结果。
            }
        }
    }

    private func ensureCloudLibraryAvailable() async throws {
        let subscription = try await MusicSubscription.current
        guard subscription.hasCloudLibraryEnabled else {
#if os(macOS)
            throw MusicFailure.message("请先在“音乐 → 设置 → 通用”中开启“同步资料库”。")
#else
            throw MusicFailure.message("请先在系统“设置 → App → 音乐”中开启“同步资料库”，再执行写入。")
#endif
        }
    }

    private func postWithBackoff(
        _ path: String,
        params: [String: String] = [:],
        body: Object? = nil
    ) async throws {
        _ = try await withBackoff {
            try await Catalog.fetch(
                path,
                params,
                post: true,
                cacheSongs: false,
                body: body
            )
        }
    }

    private func withBackoff<T>(_ operation: () async throws -> T) async throws -> T {
        let delays: [UInt64] = [800_000_000, 1_600_000_000]
        var attempt = 0
        while true {
            try Task.checkCancellation()
            do {
                return try await operation()
            } catch is CancellationError {
                throw CancellationError()
            } catch {
                let message = error.localizedDescription
                let retryable = message.contains("频繁") || message.contains("429")
                    || message.contains("500") || message.contains("502") || message.contains("503")
                guard retryable && attempt < delays.count else {
                    throw error
                }
                let delay = delays[attempt]
                attempt += 1
                try await Task.sleep(nanoseconds: delay)
            }
        }
    }
}
#endif
