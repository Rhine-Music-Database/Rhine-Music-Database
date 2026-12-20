import Foundation
import MusicKit

enum LibraryWrites {
    static func song(_ id: String) async throws -> Song {
        if id.hasPrefix("library-") {
            let path = try Resources.location("song", id, catalog: "")
            let row = try await Catalog.fetch(path)
            let data = try JSONSerialization.data(withJSONObject: row)
            guard let song = try JSONDecoder().decode(MusicItemCollection<Song>.self, from: data).first
            else { throw MusicFailure.invalid }
            return song
        }
        let request = MusicCatalogResourceRequest<Song>(
            matching: \.id, equalTo: MusicItemID(try Resources.identifier(id)))
        guard let song = try await request.response().items.first else { throw MusicFailure.invalid }
        return song
    }

    private static func playlist(_ id: String, appendOnly: Bool = false) async throws -> Playlist {
        guard id.hasPrefix("library-") else { throw MusicFailure.invalid }
        let path = try Resources.location("playlist", id, catalog: "")
        let row = try await Catalog.fetch(path)
        guard row.rows.first?.object("attributes")["canEdit"] as? Bool == true,
            let playlist = try JSONDecoder().decode(
                MusicItemCollection<Playlist>.self,
                from: JSONSerialization.data(withJSONObject: row)
            ).first
        else { throw MusicFailure.message("此歌单不可编辑。") }
        guard appendOnly || Resources.createdHere(playlist.id.rawValue) else {
            throw MusicFailure.message("只能修改此应用创建的歌单。")
        }
        return playlist
    }

    static func perform(_ route: String, _ values: Object, _ catalog: String) async throws -> Object {
        try Task.checkCancellation()
        let library = MusicLibrary.shared
        let id = values.text("id")
        switch route {
        case "/playlist/create":
            let result = try await library.createPlaylist(name: values.text("name"))
            Resources.recordCreation(result.id.rawValue)
            let item: Object = [
                "type": "library-playlists", "id": result.id.rawValue,
                "attributes": ["name": result.name, "canEdit": true] as Object,
            ]
            guard let created = Resources.item(item) else { throw MusicFailure.invalid }
            return ["item": created]
        case "/playlist/name/update":
            let list = try await playlist(id)
            try Task.checkCancellation()
            try await library.edit(list, name: values.text("name"))
            return [:]
        case "/playlist/tracks":
            let list = try await playlist(values.text("pid"), appendOnly: values.text("op") == "add")
            let track = try await song(values.text("tracks"))
            try Task.checkCancellation()
            if values.text("op") == "add" {
                try await library.add(track, to: list)
            } else if values.text("op") == "del" {
                // edit(items:) replaces the entire list. Never drop a truncated page,
                // an unavailable item, a video or another copy of the same recording.
                let loaded = try await list.with([.entries])
                guard var batch = loaded.entries else { throw MusicFailure.invalid }
                var entries = Array(batch)
                while batch.hasNextBatch {
                    guard let next = try await batch.nextBatch(), !next.isEmpty else { throw MusicFailure.invalid }
                    entries += next
                    batch = next
                }
                guard entries.allSatisfy({ $0.item != nil }),
                    let index = entries.firstIndex(where: { $0.item?.id == track.id })
                else { throw MusicFailure.message("无法核对歌单中的录音，请在 Apple Music 中编辑。") }
                entries.remove(at: index)
                try Task.checkCancellation()
                try await library.edit(list, items: entries)
            } else {
                throw MusicFailure.invalid
            }
            return [:]
        default:
            let kinds = [
                "/like": "song", "/playlist/subscribe": "playlist",
                "/artist/sub": "artist", "/album/sub": "album",
            ]
            guard let kind = kinds[route], let type = Resources.types[kind],
                !id.hasPrefix("library-")
            else { throw MusicFailure.invalid }
            guard route == "/like" ? values["like"] as? Bool == true : values["t"] as? Int == 1
            else { throw MusicFailure.message("请在 Apple Music 中取消收藏。") }
            _ = try await Catalog.fetch(
                "/v1/me/favorites", ["ids[\(type)]": try Resources.identifier(id)], post: true)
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
