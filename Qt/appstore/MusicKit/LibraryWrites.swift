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
    private static func playlist(_ id: String, forRename: Bool = false) async throws -> Playlist {
        let row = try await writablePlaylist(id, forRename: forRename)
        if let native = try await nativePlaylist(id) { return native }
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

    // 只执行一条由 C++ 核验过的命令。不要在 SDK 内重试写入或轮询收藏同步状态。
    static func perform(_ action: String, _ values: Object) async throws -> Any {
        try Task.checkCancellation()
        let id = values.text("id")
        let pid = values.text("pid")
        let trackID = values.text("tracks")
        switch action {
        case "setFavorite":
            guard let type = Resources.types[values.text("kind")] else { throw MusicFailure.invalid }
            _ = try await Catalog.fetch("/v1/me/favorites", ["ids[\(type)]": try Resources.identifier(id)],
                post: true, cacheSongs: false)
            return true
        case "removeRating":
            let library = id.hasPrefix("library-")
            let raw = try Resources.identifier(library ? String(id.dropFirst(8)) : id)
            let resource = library ? "library-songs" : "songs"
            try await Catalog.delete("/v1/me/ratings/\(resource)/\(raw)")
            return true
        case "addLibrary":
            _ = try await Catalog.fetch("/v1/me/library", ["ids[songs]": try Resources.identifier(id)],
                post: true, cacheSongs: false)
            return true
        case "append":
            _ = try await writablePlaylist(pid)
            try Task.checkCancellation()
            let playlistID = try Resources.rawPlaylistID(pid)
            let library = trackID.hasPrefix("library-")
            let raw = try Resources.identifier(library ? String(trackID.dropFirst(8)) : trackID)
            _ = try await Catalog.fetch("/v1/me/library/playlists/\(playlistID)/tracks",
                post: true, cacheSongs: false, body: ["data": [["id": raw, "type": library ? "library-songs" : "songs"]]])
            return true
        case "create":
#if os(macOS)
            let created = try await createPlaylist(name: values.text("name"))
#else
            let result = try await MusicLibrary.shared.createPlaylist(name: values.text("name"))
            recordCreation(result)
            let item: Object = [
                "type": "library-playlists", "id": result.id.rawValue,
                "attributes": ["name": result.name, "canEdit": true] as Object,
            ]
            guard let created = Resources.item(item) else { throw MusicFailure.invalid }
#endif
            return ["applied": true, "item": created] as Object
#if os(iOS)
        case "appendNative":
            let list = try await playlist(pid)
            let track = try await song(trackID)
            try Task.checkCancellation()
            _ = try await MusicLibrary.shared.add(track, to: list)
            return true
        case "rename":
            let response = try await libraryPlaylist(id)
            guard let resource = response.rows.first else { throw MusicFailure.invalid }
            let name = try await Resources.renamePlaylist(resource, id: id, lookup: nativePlaylist) { list in
                do {
                    let edited = try await MusicLibrary.shared.edit(list, name: values.text("name"))
                    return edited.name
                } catch MusicLibrary.Error.permissionDenied {
                    throw MusicFailure.authorization
                } catch MusicLibrary.Error.editPlaylistFailed {
                    throw MusicFailure.message("Apple Music 未能修改歌单名称，请刷新资料库后重试。")
                }
            }
            return ["applied": true, "name": name] as Object
        case "remove", "reorder":
            let list = try await playlist(pid, forRename: action == "reorder")
            let loaded = try await list.with([.entries], preferredSource: .library)
            guard var batch = loaded.entries else { throw MusicFailure.invalid }
            var entries = Array(batch)
            while batch.hasNextBatch {
                try Task.checkCancellation()
                guard let next = try await batch.nextBatch(), !next.isEmpty else { throw MusicFailure.invalid }
                entries += next
                batch = next
            }
            let path = try Resources.location("playlist", pid, catalog: "")
            let remote = try await Catalog.all(path + "/tracks", ["include": "catalog"])
            let ids = entries.map { entry -> [String] in
                guard let item = entry.item else { return [] }
                let params = fields(item.playParameters)
                return [item.id.rawValue, params.text("id"), params.text("catalogId")]
            }
            let indices = try Resources.editIndices(action, values: values, entries: ids, serverTracks: remote)
            try Task.checkCancellation()
            do {
                let edited = try await MusicLibrary.shared.edit(list, items: indices.map { entries[$0] })
                recordCreation(edited)
                Resources.recordCreation(pid)
            } catch MusicLibrary.Error.permissionDenied {
                throw MusicFailure.message("Apple Music 未授权编辑此歌单")
            } catch MusicLibrary.Error.editPlaylistFailed {
                throw MusicFailure.message("系统拒绝编辑，请确认歌单由本应用创建")
            }
            return ["applied": true]
#endif
        default: throw MusicFailure.invalid
        }
    }
}
