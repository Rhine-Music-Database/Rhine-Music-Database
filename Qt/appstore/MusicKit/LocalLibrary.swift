import Foundation
import MusicKit

// A device-only path: no catalog requests, subscription checks or third-party lyrics.
enum LocalLibrary {
    static func song(_ id: String) async throws -> Song {
        guard id.hasPrefix("library-") else { throw MusicFailure.invalid }
        var request = MusicLibraryRequest<Song>()
        let raw = try Resources.identifier(String(id.dropFirst(8)))
        request.filter(matching: \.id, equalTo: MusicItemID(raw))
        request.limit = 1
        guard let result = try await request.response().items.first else { throw MusicFailure.invalid }
        return result
    }

    static func item(_ song: Song, local: Bool) -> Object {
        let attributes: Object = ["name": song.title, "artistName": song.artistName,
            "albumName": song.albumTitle ?? "", "durationInMillis": Int((song.duration ?? 0) * 1000),
            "artwork": ["url": local ? "" : song.artwork?.url(width: 1024, height: 1024)?.absoluteString ?? ""]]
        return ["type": local ? "library-songs" : "songs", "id": song.id.rawValue, "attributes": attributes]
    }

    static func perform(_ op: String, _ args: [Any]) async throws -> Any {
        switch op {
        case "account": return ["uid": "apple", "nickname": "本机资料库"]
        case "vip": return ["vipLevel": "unknown"]
        case "lyrics", "likedState", "subscriptionStatus": return Object()
        case "userPlaylists", "likedAlbums": return try Resources.page(["data": [Object]()])
        case "detail":
            let entry = args.first as? Object ?? [:]
            return [entry, [Object](), [String]()] as [Any]
        case "songs":
            var items = [Object]()
            for id in args.first as? [String] ?? [] {
                if let result = try? await song(id), let row = Resources.item(item(result, local: true)) {
                    items.append(row)
                }
            }
            return items
        case "search", "likedSongs", "discover":
            var request = MusicLibraryRequest<Song>()
            request.limit = 50
            if op == "search" {
                guard args.dropFirst().first as? String == "song" else {
                    return try Resources.page(["data": [Object]()])
                }
                request.filter(text: args.first as? String ?? "")
            }
            request.offset = Resources.offset(op, args)
            let items = try await request.response().items
            return try Resources.page(["data": items.map { item($0, local: true) },
                                       "next": items.hasNextBatch ? "more" : ""], offset: request.offset)
        case "suggest": return [String]()
        default: throw MusicFailure.message("本机资料库测试只支持读取和播放歌曲。")
        }
    }
}
