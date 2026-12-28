import Foundation

enum ImportTarget: Equatable, Sendable {
    case favorites
    case newPlaylist(name: String, description: String)
}

/// 目标歌单或喜爱歌曲中已存在曲目的三重索引，用于写入前去重。
struct ExistingTrackIndex: Sendable {
    var catalogIDs: Set<String>
    var isrcs: Set<String>
    var fingerprints: Set<String>

    init(
        catalogIDs: Set<String> = [],
        isrcs: Set<String> = [],
        fingerprints: Set<String> = []
    ) {
        self.catalogIDs = catalogIDs
        self.isrcs = isrcs
        self.fingerprints = fingerprints
    }

    func contains(_ candidate: CatalogCandidate) -> Bool {
        if catalogIDs.contains(candidate.catalogId) {
            return true
        }
        let normalizedISRC = candidate.isrc.trimmingCharacters(in: .whitespacesAndNewlines).uppercased()
        if !normalizedISRC.isEmpty && isrcs.contains(normalizedISRC) {
            return true
        }
        let fingerprint = TrackMatcher.candidateFingerprint(for: candidate)
        return !fingerprint.isEmpty && fingerprints.contains(fingerprint)
    }
}

struct FailedWriteEntry: Sendable {
    let candidate: CatalogCandidate
    let message: String
}

struct UnmatchedEntry: Sendable {
    let track: SourceTrack
    let reason: UnmatchReason
}

struct BatchWriteResult: Sendable {
    let succeededCount: Int
    let failed: [FailedWriteEntry]
}

struct PlaylistWriteResult: Sendable {
    let playlistID: String
    let playlistName: String
    let succeededCount: Int
    let failed: [FailedWriteEntry]
}

struct SingleTrackWriteResult: Sendable, Equatable {
    let createdPlaylistID: String?
}

enum ImportStage: String, Sendable {
    case deduplicating = "正在整理与去重"
    case matching = "正在匹配 Apple Music 曲库"
    case checkingExisting = "正在核对目标去重"
    case writing = "正在写入 Apple Music"
    case completed = "导入完成"
}

struct ImportProgress: Sendable {
    let stage: ImportStage
    let completed: Int
    let total: Int
    let currentTitle: String
    let matchedCount: Int
    let unmatchedCount: Int
    let duplicateCount: Int
}

struct ImportReport: Sendable {
    let playlistName: String
    let target: ImportTarget
    let isTruncated: Bool
    let declaredTrackCount: Int?
    let sourceTrackCount: Int
    let sourceDuplicatesCount: Int
    let matchDuplicatesCount: Int
    let alreadyInTargetCount: Int
    let writtenCount: Int
    let createdPlaylistID: String?
    let unmatched: [UnmatchedEntry]
    let failedWrites: [FailedWriteEntry]

    var totalSkippedDuplicates: Int {
        sourceDuplicatesCount + matchDuplicatesCount + alreadyInTargetCount
    }
}

protocol PlaylistImportBackend: Sendable {
    func lookupByISRC(_ isrc: String) async throws -> [CatalogCandidate]
    func lookupByISRCs(_ isrcs: [String]) async throws -> [String: [CatalogCandidate]]
    func searchCatalog(query: String, limit: Int) async throws -> [CatalogCandidate]
    func existingFavoritesIndex(candidateCatalogIDs: [String]) async throws -> ExistingTrackIndex
    func addToFavorites(
        candidates: [CatalogCandidate],
        onProgress: @Sendable (Int, String) -> Void
    ) async throws -> BatchWriteResult
    func createPlaylistAndAdd(
        name: String,
        description: String,
        candidates: [CatalogCandidate],
        onProgress: @Sendable (Int, String) -> Void
    ) async throws -> PlaylistWriteResult
    func appendToPlaylist(
        playlistID: String,
        candidates: [CatalogCandidate],
        onProgress: @Sendable (Int, String) -> Void
    ) async throws -> BatchWriteResult
}

extension PlaylistImportBackend {
    func lookupByISRC(_ isrc: String) async throws -> [CatalogCandidate] {
        return []
    }

    func lookupByISRCs(_ isrcs: [String]) async throws -> [String: [CatalogCandidate]] {
        var grouped = [String: [CatalogCandidate]]()
        var seen = Set<String>()
        for raw in isrcs {
            try Task.checkCancellation()
            let code = raw.trimmingCharacters(in: .whitespacesAndNewlines).uppercased()
            guard !code.isEmpty, seen.insert(code).inserted else {
                continue
            }
            let hits = try await lookupByISRC(code)
            if !hits.isEmpty {
                grouped[code] = hits
            }
        }
        return grouped
    }
}

enum PlaylistImporter {
    static let maxMatchConcurrency = 3
    static let searchLimitPerQuery = 15

    /**
     * 第一层去重：去除源歌单内重复的 songId，以及同指纹且时长相近（4 秒分桶）的曲目。
     * 严格保留原始顺序，返回去重后的列表与跳过数量。
     */
    static func deduplicateSourceTracks(_ tracks: [SourceTrack]) -> (unique: [SourceTrack], duplicates: Int) {
        var unique = [SourceTrack]()
        var seenIDs = Set<String>()
        var seenKeys = Set<String>()
        var duplicates = 0

        for track in tracks {
            if !track.sourceId.isEmpty, seenIDs.contains(track.sourceId) {
                duplicates += 1
                continue
            }
            let durationBucket = track.durationMs > 0 ? String(track.durationMs / 4000) : "0"
            let fingerprintKey = "\(TrackMatcher.sourceFingerprint(for: track))|\(durationBucket)"
            if seenKeys.contains(fingerprintKey) {
                duplicates += 1
                continue
            }
            if !track.sourceId.isEmpty {
                seenIDs.insert(track.sourceId)
            }
            seenKeys.insert(fingerprintKey)
            unique.append(track)
        }
        return (unique, duplicates)
    }

    /**
     * 第二层去重：对已匹配的 Apple Music 候选按 catalogId、ISRC 和归一化指纹去重。
     * 避免网易云同一首歌的不同上架条目被重复写入目标歌单。
     */
    static func deduplicateMatchedCandidates(
        _ candidates: [CatalogCandidate]
    ) -> (unique: [CatalogCandidate], duplicates: Int) {
        var unique = [CatalogCandidate]()
        var seenIDs = Set<String>()
        var seenISRCs = Set<String>()
        var seenFingerprints = Set<String>()
        var duplicates = 0

        for candidate in candidates {
            if seenIDs.contains(candidate.catalogId) {
                duplicates += 1
                continue
            }
            let normalizedISRC = candidate.isrc.trimmingCharacters(in: .whitespacesAndNewlines).uppercased()
            if !normalizedISRC.isEmpty && seenISRCs.contains(normalizedISRC) {
                duplicates += 1
                continue
            }
            let fingerprint = TrackMatcher.candidateFingerprint(for: candidate)
            if !fingerprint.isEmpty && seenFingerprints.contains(fingerprint) {
                duplicates += 1
                continue
            }
            seenIDs.insert(candidate.catalogId)
            if !normalizedISRC.isEmpty {
                seenISRCs.insert(normalizedISRC)
            }
            if !fingerprint.isEmpty {
                seenFingerprints.insert(fingerprint)
            }
            unique.append(candidate)
        }
        return (unique, duplicates)
    }

    /**
     * 执行完整的“源去重 -> 分级匹配 -> 匹配去重 -> 目标查重 -> 批量写入”流程。
     * 保留原歌单顺序；当去重后无新增曲目时不会创建空歌单。
     */
    static func run(
        playlist: ParsedPlaylist,
        target: ImportTarget,
        backend: any PlaylistImportBackend,
        onProgress: @Sendable (ImportProgress) -> Void = { _ in }
    ) async throws -> ImportReport {
        try Task.checkCancellation()
        onProgress(ImportProgress(
            stage: .deduplicating,
            completed: 0,
            total: playlist.tracks.count,
            currentTitle: playlist.name,
            matchedCount: 0,
            unmatchedCount: 0,
            duplicateCount: 0
        ))

        let sourceDedup = deduplicateSourceTracks(playlist.tracks)
        let uniqueSources = sourceDedup.unique
        let sourceDuplicates = sourceDedup.duplicates

        // 优先对所有带 ISRC 的源曲目做一次批量预查，显著减少大歌单对 Apple Music 的请求次数。
        var uniqueISRCs = [String]()
        var seenISRCs = Set<String>()
        for source in uniqueSources {
            let code = source.isrc.trimmingCharacters(in: .whitespacesAndNewlines).uppercased()
            if !code.isEmpty, seenISRCs.insert(code).inserted {
                uniqueISRCs.append(code)
            }
        }
        let preloadedISRC: [String: [CatalogCandidate]]?
        if !uniqueISRCs.isEmpty {
            do {
                preloadedISRC = try await backend.lookupByISRCs(uniqueISRCs)
            } catch is CancellationError {
                throw CancellationError()
            } catch {
                // 批量 ISRC 预查失败时回退到单曲检索流程，不阻断导入。
                preloadedISRC = nil
            }
        } else {
            preloadedISRC = [:]
        }

        // 使用有界并发（最多 3 路）执行多阶段检索，同时按原始索引收集以保持歌单顺序。
        var indexedDecisions = [(index: Int, source: SourceTrack, decision: MatchDecision)]()
        indexedDecisions.reserveCapacity(uniqueSources.count)
        var completedCount = 0
        var runningMatched = 0
        var runningUnmatched = 0

        try await withThrowingTaskGroup(of: (Int, SourceTrack, MatchDecision).self) { group in
            var nextIndex = 0
            func enqueueNext() {
                guard nextIndex < uniqueSources.count else {
                    return
                }
                let index = nextIndex
                let source = uniqueSources[index]
                nextIndex += 1
                group.addTask {
                    try Task.checkCancellation()
                    let decision = try await matchTrack(
                        source,
                        preloadedISRC: preloadedISRC,
                        backend: backend
                    )
                    return (index, source, decision)
                }
            }

            let initialCount = min(maxMatchConcurrency, uniqueSources.count)
            for _ in 0..<initialCount {
                enqueueNext()
            }

            while let result = try await group.next() {
                try Task.checkCancellation()
                indexedDecisions.append(result)
                completedCount += 1
                switch result.2 {
                case .matched:
                    runningMatched += 1
                case .unmatched:
                    runningUnmatched += 1
                }
                onProgress(ImportProgress(
                    stage: .matching,
                    completed: completedCount,
                    total: uniqueSources.count,
                    currentTitle: result.1.title,
                    matchedCount: runningMatched,
                    unmatchedCount: runningUnmatched,
                    duplicateCount: sourceDuplicates
                ))
                enqueueNext()
            }
        }

        indexedDecisions.sort { $0.index < $1.index }

        var matchedCandidates = [CatalogCandidate]()
        var unmatchedEntries = [UnmatchedEntry]()
        for entry in indexedDecisions {
            switch entry.decision {
            case .matched(let candidate, _, _):
                matchedCandidates.append(candidate)
            case .unmatched(let reason):
                unmatchedEntries.append(UnmatchedEntry(track: entry.source, reason: reason))
            }
        }

        let matchDedup = deduplicateMatchedCandidates(matchedCandidates)
        let uniqueMatched = matchDedup.unique
        let matchDuplicates = matchDedup.duplicates

        var toWrite = uniqueMatched
        var alreadyInTargetCount = 0
        if case .favorites = target, !uniqueMatched.isEmpty {
            try Task.checkCancellation()
            onProgress(ImportProgress(
                stage: .checkingExisting,
                completed: 0,
                total: uniqueMatched.count,
                currentTitle: "核对喜爱歌曲",
                matchedCount: uniqueMatched.count,
                unmatchedCount: unmatchedEntries.count,
                duplicateCount: sourceDuplicates + matchDuplicates
            ))
            let existing = try await backend.existingFavoritesIndex(
                candidateCatalogIDs: uniqueMatched.map(\.catalogId)
            )
            var filtered = [CatalogCandidate]()
            filtered.reserveCapacity(uniqueMatched.count)
            for candidate in uniqueMatched {
                if existing.contains(candidate) {
                    alreadyInTargetCount += 1
                } else {
                    filtered.append(candidate)
                }
            }
            toWrite = filtered
        }

        // 若没有可写入的新曲目，不创建空播放列表。
        if toWrite.isEmpty {
            onProgress(ImportProgress(
                stage: .completed,
                completed: 0,
                total: 0,
                currentTitle: "",
                matchedCount: uniqueMatched.count,
                unmatchedCount: unmatchedEntries.count,
                duplicateCount: sourceDuplicates + matchDuplicates + alreadyInTargetCount
            ))
            return ImportReport(
                playlistName: playlist.name,
                target: target,
                isTruncated: playlist.isTruncated,
                declaredTrackCount: playlist.declaredTrackCount,
                sourceTrackCount: playlist.tracks.count,
                sourceDuplicatesCount: sourceDuplicates,
                matchDuplicatesCount: matchDuplicates,
                alreadyInTargetCount: alreadyInTargetCount,
                writtenCount: 0,
                createdPlaylistID: nil,
                unmatched: unmatchedEntries,
                failedWrites: []
            )
        }

        try Task.checkCancellation()
        onProgress(ImportProgress(
            stage: .writing,
            completed: 0,
            total: toWrite.count,
            currentTitle: playlist.name,
            matchedCount: uniqueMatched.count,
            unmatchedCount: unmatchedEntries.count,
            duplicateCount: sourceDuplicates + matchDuplicates + alreadyInTargetCount
        ))

        let totalToWrite = toWrite.count
        let matchedTotal = uniqueMatched.count
        let unmatchedTotal = unmatchedEntries.count
        let duplicateTotal = sourceDuplicates + matchDuplicates + alreadyInTargetCount
        let writtenCount: Int
        let failedWrites: [FailedWriteEntry]
        let createdPlaylistID: String?
        switch target {
        case .favorites:
            // Apple Music“喜爱歌曲”默认按最近喜爱时间倒序排列，倒序写入以保持源歌单顺序。
            let orderedFavorites = Array(toWrite.reversed())
            let result = try await backend.addToFavorites(candidates: orderedFavorites) { processed, currentTitle in
                onProgress(ImportProgress(
                    stage: .writing,
                    completed: processed,
                    total: totalToWrite,
                    currentTitle: currentTitle,
                    matchedCount: matchedTotal,
                    unmatchedCount: unmatchedTotal,
                    duplicateCount: duplicateTotal
                ))
            }
            writtenCount = result.succeededCount
            failedWrites = result.failed
            createdPlaylistID = nil
        case .newPlaylist(let name, let description):
            let trimmedName = name.trimmingCharacters(in: .whitespacesAndNewlines)
            let finalName = trimmedName.isEmpty ? playlist.name : trimmedName
            let result = try await backend.createPlaylistAndAdd(
                name: finalName,
                description: description,
                candidates: toWrite
            ) { processed, currentTitle in
                onProgress(ImportProgress(
                    stage: .writing,
                    completed: processed,
                    total: totalToWrite,
                    currentTitle: currentTitle,
                    matchedCount: matchedTotal,
                    unmatchedCount: unmatchedTotal,
                    duplicateCount: duplicateTotal
                ))
            }
            writtenCount = result.succeededCount
            failedWrites = result.failed
            createdPlaylistID = result.playlistID
        }

        onProgress(ImportProgress(
            stage: .completed,
            completed: writtenCount,
            total: toWrite.count,
            currentTitle: "",
            matchedCount: uniqueMatched.count,
            unmatchedCount: unmatchedEntries.count,
            duplicateCount: sourceDuplicates + matchDuplicates + alreadyInTargetCount
        ))

        return ImportReport(
            playlistName: playlist.name,
            target: target,
            isTruncated: playlist.isTruncated,
            declaredTrackCount: playlist.declaredTrackCount,
            sourceTrackCount: playlist.tracks.count,
            sourceDuplicatesCount: sourceDuplicates,
            matchDuplicatesCount: matchDuplicates,
            alreadyInTargetCount: alreadyInTargetCount,
            writtenCount: writtenCount,
            createdPlaylistID: createdPlaylistID,
            unmatched: unmatchedEntries,
            failedWrites: failedWrites
        )
    }

    /**
     * 手动搜索补录单曲：复用与批量导入完全一致的后端写入通道。
     * 喜爱歌曲走 addToFavorites；目标歌单已创建时走 appendToPlaylist，否则先创建再写入。
     */
    static func addSingleTrack(
        catalogId: String,
        title: String = "",
        target: ImportTarget,
        existingPlaylistID: String? = nil,
        backend: any PlaylistImportBackend
    ) async throws -> SingleTrackWriteResult {
        try Task.checkCancellation()
        let safeID = try Resources.identifier(catalogId)
        let candidate = CatalogCandidate(
            catalogId: safeID,
            title: title.isEmpty ? safeID : title,
            artistName: ""
        )
        switch target {
        case .favorites:
            let result = try await backend.addToFavorites(
                candidates: [candidate],
                onProgress: { _, _ in }
            )
            guard result.succeededCount > 0 else {
                throw MusicFailure.message(result.failed.first?.message ?? "添加到喜爱歌曲失败。")
            }
            return SingleTrackWriteResult(createdPlaylistID: nil)
        case .newPlaylist(let name, let description):
            if let pid = existingPlaylistID, !pid.isEmpty {
                let result = try await backend.appendToPlaylist(
                    playlistID: pid,
                    candidates: [candidate],
                    onProgress: { _, _ in }
                )
                guard result.succeededCount > 0 else {
                    throw MusicFailure.message(result.failed.first?.message ?? "添加到歌单失败。")
                }
                return SingleTrackWriteResult(createdPlaylistID: pid)
            }
            let result = try await backend.createPlaylistAndAdd(
                name: name,
                description: description,
                candidates: [candidate],
                onProgress: { _, _ in }
            )
            guard result.succeededCount > 0 else {
                throw MusicFailure.message(result.failed.first?.message ?? "创建歌单并添加歌曲失败。")
            }
            return SingleTrackWriteResult(createdPlaylistID: result.playlistID)
        }
    }

    private static func matchTrack(
        _ source: SourceTrack,
        preloadedISRC: [String: [CatalogCandidate]]?,
        backend: any PlaylistImportBackend
    ) async throws -> MatchDecision {
        // 优先走 ISRC 精确反查：批量预查可用时直接命中缓存结果，未预查时回退单条 lookupByISRC。
        let normalizedISRC = source.isrc.trimmingCharacters(in: .whitespacesAndNewlines).uppercased()
        if !normalizedISRC.isEmpty {
            let sourceVersions = TrackMatcher.extractVersionTags(from: source.title)
            let isrcCandidates: [CatalogCandidate]
            if let preloadedISRC {
                isrcCandidates = preloadedISRC[normalizedISRC] ?? []
            } else {
                do {
                    isrcCandidates = try await backend.lookupByISRC(normalizedISRC)
                } catch is CancellationError {
                    throw CancellationError()
                } catch {
                    // ISRC 查询失败不影响后续关键词检索回退。
                    isrcCandidates = []
                }
            }
            if let exact = isrcCandidates.first(where: { candidate in
                !candidate.catalogId.isEmpty
                    && !candidate.catalogId.hasPrefix("library-")
                    && candidate.isPlayable
                    && TrackMatcher.extractVersionTags(from: candidate.title) == sourceVersions
            }) {
                return .matched(exact, confidence: .high, score: 1.0)
            }
        }

        let queries = TrackMatcher.searchQueries(for: source)
        var collected = [CatalogCandidate]()
        var seenIDs = Set<String>()
        var lastDecision: MatchDecision = .unmatched(reason: .noCandidates)

        for query in queries {
            try Task.checkCancellation()
            let results: [CatalogCandidate]
            do {
                results = try await backend.searchCatalog(query: query.term, limit: searchLimitPerQuery)
            } catch is CancellationError {
                throw CancellationError()
            } catch {
                // 单条检索词失败时不中止整首或整张歌单，继续尝试下一个回退词。
                continue
            }
            for candidate in results where seenIDs.insert(candidate.catalogId).inserted {
                collected.append(candidate.withArtistQueryFlag(query.includesArtist))
            }
            let decision = TrackMatcher.bestMatch(for: source, among: collected)
            if case .matched(_, let confidence, _) = decision, confidence == .high {
                return decision
            }
            lastDecision = decision
        }
        return lastDecision
    }
}
