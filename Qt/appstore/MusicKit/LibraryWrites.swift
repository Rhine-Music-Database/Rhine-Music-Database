import Foundation
import MusicKit

enum LibraryWrites {
    private static func fields(_ params: PlayParameters?) -> Object {
        guard let params, let data = try? JSONEncoder().encode(params),
              let values = try? JSONSerialization.jsonObject(with: data) as? Object else { return [:] }
        return values
    }

    static func recordCreation(_ playlist: Playlist) {
        Resources.recordCreation(playlist.id.rawValue)
        Resources.recordCreation(fields(playlist.playParameters).text("id"))
    }

    static func song(_ id: String) async throws -> Song {
        if id.hasPrefix("library-") {
            return try await LocalLibrary.song(id)
        }
        let request = MusicCatalogResourceRequest<Song>(
            matching: \.id, equalTo: MusicItemID(try Resources.identifier(id)))
        guard let song = try await request.response().items.first else { throw MusicFailure.invalid }
        return song
    }

    /// 通过原生 MusicLibraryRequest 查找本机资料库歌单，用于支持 MusicLibrary.shared.add 写入。
    static func nativePlaylist(_ id: String) async throws -> Playlist? {
        let rawID = try Resources.rawPlaylistID(id)
        var request = MusicLibraryRequest<Playlist>()
        request.filter(matching: \.id, equalTo: MusicItemID(rawID))
        request.limit = 1
        return try await request.response().items.first
    }

    private static func libraryPlaylist(_ id: String) async throws -> Object {
        guard id.hasPrefix("library-") else { throw MusicFailure.invalid }
        let path = try Resources.location("playlist", id, catalog: "")
        return try await Catalog.fetch(path)
    }

    private static func writablePlaylist(_ id: String, forRename: Bool = false) async throws -> Object {
        let row = try await libraryPlaylist(id)
        guard let resource = row.rows.first,
              Resources.allowsPlaylistWrite(resource, id: id, forRename: forRename)
        else { throw MusicFailure.message("此歌单不可编辑。") }
        return row
    }

#if os(iOS)
    private static func playlist(_ id: String, forRename: Bool = false, editingEntries: Bool = false) async throws -> Playlist {
        let row = try await writablePlaylist(id, forRename: forRename)
        if editingEntries, let native = try await nativePlaylist(id) { return native }
        guard let playlist = try JSONDecoder().decode(
                MusicItemCollection<Playlist>.self,
                from: JSONSerialization.data(withJSONObject: row)
            ).first
        else { throw MusicFailure.message("此歌单不可编辑。") }
        return playlist
    }
#endif

#if os(macOS)
    // macOS 不提供 MusicLibrary 的歌单写入方法。创建请求不可自动重试。
    static func createPlaylist(name: String, description: String = "") async throws -> Object {
        var attributes = ["name": name]
        if !description.isEmpty {
            attributes["description"] = description
        }
        let response = try await Catalog.fetch("/v1/me/library/playlists", post: true,
            cacheSongs: false, body: ["attributes": attributes])
        guard let row = response.rows.first, row.text("type") == "library-playlists" else {
            throw MusicFailure.invalid
        }
        let id = try Resources.identifier(row.text("id"))
        Resources.recordCreation(id)
        guard let item = Resources.item(row) else { throw MusicFailure.invalid }
        return item
    }
#endif

    static func perform(_ route: String, _ values: Object, _ catalog: String) async throws -> Object {
        try Task.checkCancellation()
#if os(iOS)
        let library = MusicLibrary.shared
#endif
        let id = values.text("id")
        switch route {
        case "/playlist/create":
#if os(macOS)
            return ["applied": true, "item": try await createPlaylist(name: values.text("name"))]
#else
            let result = try await library.createPlaylist(name: values.text("name"))
            recordCreation(result)
            let item: Object = [
                "type": "library-playlists", "id": result.id.rawValue,
                "attributes": ["name": result.name, "canEdit": true] as Object,
            ]
            guard let created = Resources.item(item) else { throw MusicFailure.invalid }
            return ["applied": true, "item": created]
#endif
        case "/playlist/name/update":
#if os(macOS)
            throw MusicFailure.message("请在音乐 App 中重命名歌单。")
#else
            let response = try await libraryPlaylist(id)
            guard let resource = response.rows.first else { throw MusicFailure.invalid }
            let name = try await Resources.renamePlaylist(resource, id: id, lookup: nativePlaylist) { list in
                do {
                    let edited = try await library.edit(list, name: values.text("name"))
                    return edited.name
                } catch MusicLibrary.Error.permissionDenied {
                    throw MusicFailure.authorization
                } catch MusicLibrary.Error.editPlaylistFailed {
                    throw MusicFailure.message("Apple Music 未能修改歌单名称，请刷新资料库后重试。")
                }
            }
            return ["applied": true, "name": name]
#endif
        case "/playlist/tracks", "/playlist/tracks/order":
            let reorder = route == "/playlist/tracks/order"
            let pid = values.text("pid")
            let op = values.text("op")
#if os(macOS)
            if reorder { throw MusicFailure.invalid }
            if op == "del" {
                throw MusicFailure.message("请在音乐 App 中从歌单移除歌曲。")
            }
            _ = try await writablePlaylist(pid)
#else
            let list = try await playlist(pid, forRename: reorder, editingEntries: reorder || op == "del")
#endif
            let trackID = values.text("tracks")
            try Task.checkCancellation()
            if !reorder && op == "add" {
                let rawPlaylistID = try Resources.rawPlaylistID(pid)
                let isLibraryTrack = trackID.hasPrefix("library-")
                let safeTrackID = try Resources.identifier(
                    isLibraryTrack ? String(trackID.dropFirst(8)) : trackID
                )
                let trackType = isLibraryTrack ? "library-songs" : "songs"
                // 优先走 REST API 追加歌单曲目，保持与未来 macOS / Windows 实现一致。
                do {
                    _ = try await Catalog.fetch(
                        "/v1/me/library/playlists/\(rawPlaylistID)/tracks",
                        post: true,
                        cacheSongs: false,
                        body: ["data": [["id": safeTrackID, "type": trackType]]]
                    )
                } catch is CancellationError {
                    throw CancellationError()
                } catch {
#if os(macOS)
                    throw error
#else
                    // REST 失败时兜底走原生 MusicLibrary.shared.add；优先查询原生歌单实例避免 unsupported。
                    let targetPlaylist = (try? await nativePlaylist(pid)) ?? list
                    let track = try await song(trackID)
                    try Task.checkCancellation()
                    _ = try await library.add(track, to: targetPlaylist)
#endif
                }

                // 仅在用户开启“添加播放列表歌曲到资料库”时主动补写目录曲目到资料库。
                if values["addToLibrary"] as? Bool == true && !isLibraryTrack {
                    do {
                        try Task.checkCancellation()
                        _ = try await Catalog.fetch(
                            "/v1/me/library",
                            ["ids[songs]": safeTrackID],
                            post: true
                        )
                    } catch is CancellationError {
                        throw CancellationError()
                    } catch {
                        // 歌单追加已成功，补写资料库失败不回滚。
                    }
                }
            } else if reorder || op == "del" {
#if os(macOS)
                throw MusicFailure.message("请在音乐 App 中从歌单移除歌曲。")
#else
                // edit(items:) replaces the entire list. Never drop a truncated page,
                // an unavailable item, a video or another copy of the same recording.
                let loaded = try await list.with([.entries], preferredSource: .library)
                guard var batch = loaded.entries else { throw MusicFailure.invalid }
                var entries = Array(batch)
                while batch.hasNextBatch {
                    guard let next = try await batch.nextBatch(), !next.isEmpty else { throw MusicFailure.invalid }
                    entries += next
                    batch = next
                }
                let path = try Resources.location("playlist", pid, catalog: "")
                let remote = try await Catalog.all(path + "/tracks", ["include": "catalog"])
                let ids = entries.map { entry -> Set<String> in
                    guard let item = entry.item else { return [] }
                    return Resources.trackIDs(item.id.rawValue, params: fields(item.playParameters))
                }
                if reorder {
                    guard let expected = values["expected"] as? [String], let order = values["ids"] as? [String]
                    else { throw MusicFailure.invalid }
                    let indices = try Resources.reorderIndices(entries: ids, serverTracks: remote,
                        expected: expected, ids: order)
                    entries = indices.map { entries[$0] }
                } else {
                    let index = try Resources.removalIndex(entries: ids, song: trackID,
                        libraryId: values.text("libraryId"), serverTracks: remote)
                    entries.remove(at: index)
                }
                try Task.checkCancellation()
                do {
                    let edited = try await library.edit(list, items: entries)
                    recordCreation(edited)
                    Resources.recordCreation(pid)
                } catch MusicLibrary.Error.permissionDenied {
                    throw MusicFailure.message("Apple Music 未授权编辑此歌单")
                } catch MusicLibrary.Error.editPlaylistFailed {
                    throw MusicFailure.message("系统拒绝编辑，请确认歌单由本应用创建")
                }
#endif
            } else {
                throw MusicFailure.invalid
            }
            return reorder ? ["applied": true] : [:]
        default:
            let kinds = [
                "/like": "song", "/playlist/subscribe": "playlist",
                "/artist/sub": "artist", "/album/sub": "album",
            ]
            if route == "/like" && values["like"] as? Bool == false {
                // 取消喜爱通过 REST DELETE /v1/me/ratings/... 清除个人评分（rating=1）。
                if id.hasPrefix("library-") {
                    let rawLibraryID = try Resources.identifier(String(id.dropFirst(8)))
                    try await Catalog.delete("/v1/me/ratings/library-songs/\(rawLibraryID)")
                    return ["state": "not-subscribed"]
                }
                let safeID = try Resources.identifier(id)
                try await Catalog.delete("/v1/me/ratings/songs/\(safeID)")
                let libraryID = values.text("libraryId")
                if !libraryID.isEmpty, let rawLibraryID = try? Resources.identifier(libraryID) {
                    do {
                        try Task.checkCancellation()
                        try await Catalog.delete("/v1/me/ratings/library-songs/\(rawLibraryID)")
                    } catch is CancellationError {
                        throw CancellationError()
                    } catch {
                        // 目录评分已清除，资料库评分不存在（如 404）或失败时不阻断确认流程。
                    }
                }
                // 204/202 仅代表受理，轮询 inFavorites 确认同步。
                for delay in [250, 750, 1500] {
                    try await Task.sleep(nanoseconds: UInt64(delay) * 1_000_000)
                    let states = try await Catalog.favorites("song", [id], catalog)
                    if states.text(id) == "not-subscribed" { return ["state": "not-subscribed"] }
                }
                throw MusicFailure.message("Apple Music 已受理取消喜爱，尚未确认同步，请稍后刷新。")
            }
            if route == "/like" && id.hasPrefix("library-") {
                throw MusicFailure.message("此歌曲没有 Apple Music 目录关联，无法设为喜爱。")
            }
            guard let kind = kinds[route], let type = Resources.types[kind],
                !id.hasPrefix("library-")
            else { throw MusicFailure.invalid }
            guard route == "/like" ? values["like"] as? Bool == true : values["t"] as? Int == 1
            else { throw MusicFailure.message("请在 Apple Music 中取消收藏。") }
            // MusicKit Swift 未提供原生喜爱写入接口，先通过 REST 标记喜爱。
            _ = try await Catalog.fetch(
                "/v1/me/favorites", ["ids[\(type)]": try Resources.identifier(id)], post: true)
            // 仅在用户开启应用内“添加喜爱歌曲到资料库”时主动补写 /v1/me/library。
            if route == "/like" && values["addToLibrary"] as? Bool == true
                && values["inLibrary"] as? Bool == false {
                do {
                    try Task.checkCancellation()
                    _ = try await Catalog.fetch("/v1/me/library", ["ids[songs]": id], post: true)
                } catch {
                    throw MusicFailure.message("喜爱请求已受理，但加入资料库失败，请在 Apple Music 中确认。")
                }
            }
            // 202 is only an acknowledgement. Retry reads, never the write.
            for delay in [250, 750, 1500] {
                try await Task.sleep(nanoseconds: UInt64(delay) * 1_000_000)
                let states = try await Catalog.favorites(kind, [id], catalog)
                if states.text(id) == "subscribed" { return ["state": "subscribed"] }
            }
            throw MusicFailure.message("Apple Music 已受理收藏，尚未确认同步，请稍后刷新。")
        }
    }
}
