import Foundation
import MusicKit

// MusicDataRequest owns both tokens. Only send requests to Apple's API, including
// when following pagination links from a previous response.
enum Catalog {
    static func fetch(_ path: String, _ params: [String: String] = [:], post: Bool = false) async throws -> Object {
        try Task.checkCancellation()
        guard var url = URLComponents(string: path), url.scheme == nil, url.host == nil,
            url.path.hasPrefix("/v1/")
        else { throw MusicFailure.invalid }
        url.scheme = "https"
        url.host = "api.music.apple.com"
        if !params.isEmpty {
            url.queryItems = params.map { URLQueryItem(name: $0.key, value: $0.value) }
            url.percentEncodedQuery = url.percentEncodedQuery?.replacingOccurrences(of: "+", with: "%2B")
        }
        guard let address = url.url else { throw MusicFailure.invalid }
        var request = URLRequest(url: address, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 25)
        request.httpMethod = post ? "POST" : "GET"
        let response = try await MusicDataRequest(urlRequest: request).response()
        try Task.checkCancellation()
        switch response.urlResponse.statusCode {
        case 200...299: break
        case 401, 403: throw MusicFailure.message("请检查 Apple Music 授权、订阅和应用签名配置。")
        case 429: throw MusicFailure.message("Apple Music 请求过于频繁，请稍后重试。")
        default: throw MusicFailure.message("Apple Music 请求失败（\(response.urlResponse.statusCode)）")
        }
        if response.data.isEmpty && post { return [:] }
        guard let result = try JSONSerialization.jsonObject(with: response.data) as? Object else {
            throw MusicFailure.invalid
        }
        return result
    }

    static func all(_ path: String, _ params: [String: String] = [:]) async throws -> [Object] {
        var result = [Object]()
        var seen = Set<String>()
        var next = path
        while !next.isEmpty {
            guard seen.insert(next).inserted else { throw MusicFailure.invalid }
            let response = try await fetch(next, next == path ? params : [:])
            guard response["data"] is [Object] else { throw MusicFailure.invalid }
            result += response.rows
            next = response.text("next")
        }
        return result
    }

    static func detail(_ ref: Object, _ catalog: String) async throws -> [Any] {
        let kind = ref.text("kind")
        let path = try Resources.location(kind, ref.text("id"), catalog: catalog)
        let response = try await fetch(path, kind == "song" ? ["include": "artists,albums"] : [:])
        guard let row = response.rows.first, var item = Resources.item(row) else { throw MusicFailure.invalid }
        var songs: [Object] = []
        if kind == "playlist" || kind == "album" {
            let rows = try await all(path + "/tracks")
            songs = rows.filter { $0.text("type").hasSuffix("songs") }.compactMap(Resources.item)
            item["trackCount"] = songs.count
        }
        return [item, songs, songs.map { $0.text("id") }]
    }

    static func favorites(_ kind: String, _ ids: [String], _ catalog: String) async throws -> Object {
        guard let type = Resources.types[kind] else { throw MusicFailure.invalid }
        let values = try ids.filter { !$0.hasPrefix("library-") }.map(Resources.identifier)
        if values.isEmpty { return [:] }
        let response = try await fetch("\(catalog)/\(type)", ["ids": values.joined(separator: ",")])
        var states = Object()
        for row in response.rows {
            if let flag = row.object("attributes")["inFavorites"] as? Bool {
                states[row.text("id")] = flag ? "subscribed" : "not-subscribed"
            }
        }
        return states
    }

    static func perform(_ op: String, _ args: [Any]) async throws -> Any {
        let first = args.first as? String ?? ""
        let ref = args.first as? Object ?? [:]
        let second = args.dropFirst().first
        let offset = max(0, (op == "search" ? args.last : second) as? Int ?? 0)
        let paging = ["limit": "25", "offset": String(offset)]
        switch op {
        case "account":
            guard MusicAuthorization.currentStatus == .authorized else { throw MusicFailure.authorization }
            return ["uid": "apple", "nickname": "Apple Music"]
        case "vip":
            let status = try await MusicSubscription.current
            return [
                "vipLevel": status.canPlayCatalogContent ? "vip" : "none",
                "cloudLibrary": status.hasCloudLibraryEnabled,
            ] as Object
        case "userPlaylists":
            let rows = try await all("/v1/me/library/playlists", ["limit": "100"])
            return try Resources.page(["data": rows])
        case "likedSongs", "likedAlbums":
            let start = max(0, args.first as? Int ?? 0)
            let type = op == "likedSongs" ? "songs" : "albums"
            let response = try await fetch(
                "/v1/me/library/" + type,
                ["limit": "50", "offset": String(start), "include": "catalog"])
            return try Resources.page(response, offset: start)
        case "resolveLink":
            guard let url = URLComponents(string: first), url.scheme == "https", url.host == "music.apple.com"
            else { throw MusicFailure.invalid }
            let parts = url.path.split(separator: "/").map(String.init)
            let song = url.queryItems?.first { $0.name == "i" }?.value
            guard let kind = parts.first(where: { Resources.types[$0] != nil }) else { throw MusicFailure.invalid }
            return ["kind": song == nil ? kind : "song", "id": try Resources.identifier(song ?? parts.last ?? "")]
        default: break
        }
        let catalog = op == "search" ? "" : "/v1/catalog/" + (try await MusicDataRequest.currentCountryCode)
        try Task.checkCancellation()
        switch op {
        case "search":
            let kind = second as? String ?? ""
            let types: [String: MusicCatalogSearchable.Type] = [
                "song": Song.self, "artist": Artist.self, "album": Album.self, "playlist": Playlist.self]
            guard let type = types[kind] else { throw MusicFailure.invalid }
            var request = MusicCatalogSearchRequest(term: first, types: [type])
            request.limit = 25
            request.offset = offset
            let response = try await request.response()
            func page<T: MusicItem>(_ items: MusicItemCollection<T>, _ transform: (T) -> Object) throws -> Object {
                try Resources.page(["data": items.map(transform), "next": items.hasNextBatch ? "more" : ""], offset: offset)
            }
            func row(_ id: MusicItemID, _ title: String, _ artist: String, _ artwork: Artwork?) -> Object {
                let attributes: Object = ["name": title, "artistName": artist,
                    "artwork": ["url": artwork?.url(width: 1024, height: 1024)?.absoluteString ?? ""]]
                return ["id": id.rawValue, "type": Resources.types[kind] ?? "", "attributes": attributes]
            }
            switch kind {
            case "song": return try page(response.songs) { LocalLibrary.item($0, local: false) }
            case "album": return try page(response.albums) { row($0.id, $0.title, $0.artistName, $0.artwork) }
            case "artist": return try page(response.artists) { row($0.id, $0.name, "", $0.artwork) }
            default: return try page(response.playlists) { row($0.id, $0.name, $0.curatorName ?? "", $0.artwork) }
            }
        case "suggest":
            let result = try await fetch(catalog + "/search/hints", ["term": first])
            return result.object("results")["terms"] as? [String] ?? []
        case "detail":
            return try await detail(ref, catalog)
        case "songs":
            let ids = try (args.first as? [String] ?? []).map(Resources.identifier)
            var songs = [Object]()
            for library in [false, true] {
                let group = ids.filter { $0.hasPrefix("library-") == library }
                for start in stride(from: 0, to: group.count, by: 100) {
                    let query = group.dropFirst(start).prefix(100).map { library ? String($0.dropFirst(8)) : $0 }
                    let result = try await fetch(
                        (library ? "/v1/me/library" : catalog) + "/songs",
                        ["ids": query.joined(separator: ",")])
                    songs += result.rows.compactMap(Resources.item)
                }
            }
            return songs
        case "artistAlbums", "trackPage":
            let id = try Resources.identifier(op == "artistAlbums" ? first : ref.text("id"))
            let suffix = op == "artistAlbums" ? "/albums" : "/view/top-songs"
            return try await Resources.page(fetch(catalog + "/artists/" + id + suffix, paging), offset: offset)
        case "discover":
            if first == "daily" {
                let groups = try await fetch("/v1/me/recommendations")
                let rows = groups.rows.flatMap { $0.object("relationships").object("contents").rows }
                return try Resources.page(["data": rows])
            }
            if first == "recent" {
                return try await Resources.page(fetch("/v1/me/recent/played/tracks", paging), offset: offset)
            }
            let type = first == "albums" ? "albums" : first == "charts" ? "songs" : "playlists"
            let result = try await fetch(
                catalog + "/charts", ["types": type, "limit": "25", "offset": String(offset)])
            guard let group = (result.object("results")[type] as? [Object])?.first else {
                throw MusicFailure.invalid
            }
            return try Resources.page(group, offset: offset)
        case "likedState":
            return try await favorites("song", args.first as? [String] ?? [], catalog)
        case "subscriptionStatus":
            let id = second as? String ?? ""
            return try await favorites(first, [id], catalog)[id] ?? "unknown"
        case "mutate":
            return try await LibraryWrites.perform(first, second as? Object ?? [:], catalog)
        default: throw MusicFailure.message("Apple Music 未提供此操作。")
        }
    }
}
