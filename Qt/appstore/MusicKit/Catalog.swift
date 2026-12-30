import Foundation
import MusicKit

// MusicDataRequest owns both tokens. Only send requests to Apple's API, including
// when following pagination links from a previous response.
enum Catalog {
    // Keep a bounded set of native songs for playback and preloading. Library
    // IDs from the web API need not exist in the device's local media database.
    private final class Entry {
        let song: Song
        init(_ song: Song) { self.song = song }
    }
    private static let songs: NSCache<NSString, Entry> = {
        let cache = NSCache<NSString, Entry>()
        cache.countLimit = 400
        return cache
    }()
    private static var cachedCountryCode: String?
    private static var cachedSubscription: (canPlay: Bool, expires: Date)?
    @MainActor private static var cachedAudioVariants = [String: [String]]()

    static func clearSongs() {
        songs.removeAllObjects()
        cachedCountryCode = nil
        cachedSubscription = nil
        Task { @MainActor in
            cachedAudioVariants.removeAll()
        }
    }

    /// 按纯数字目录 ID 查询扩展字段 audioVariants（macOS 实时播放音质缺失时的回退来源）。
    @MainActor
    static func fetchAudioVariants(_ id: String) async -> [String] {
        guard !id.isEmpty, id.count <= 20, id.allSatisfy({ $0.isASCII && $0.isNumber }),
              let safeID = try? Resources.identifier(id) else {
            return []
        }
        if let cached = cachedAudioVariants[safeID] {
            return cached
        }
        do {
            let country = try await countryCode()
            let response = try await fetch(
                "/v1/catalog/\(country)/songs/\(safeID)",
                ["extend": "audioVariants"],
                cacheSongs: false
            )
            let variants = response.rows.first?.object("attributes")["audioVariants"] as? [String] ?? []
            cachedAudioVariants[safeID] = variants
            return variants
        } catch {
            // 音质扩展查询失败不影响正常播放。
            return []
        }
    }

    static func countryCode() async throws -> String {
        if let code = cachedCountryCode, !code.isEmpty {
            return code
        }
        let code = try await MusicDataRequest.currentCountryCode
        cachedCountryCode = code
        return code
    }

    static func canPlayCatalog() async throws -> Bool {
        if let cached = cachedSubscription, cached.expires > Date() {
            return cached.canPlay
        }
        let canPlay = try await MusicSubscription.current.canPlayCatalogContent
        cachedSubscription = (canPlay, Date().addingTimeInterval(60))
        return canPlay
    }

    private static func remember(_ song: Song, id: String) {
        guard song.playParameters != nil else { return }
        songs.setObject(Entry(song), forKey: id as NSString)
    }

    static func cachedSong(_ id: String) -> Song? {
        songs.object(forKey: id as NSString)?.song
    }

    static func evictSong(_ id: String) {
        songs.removeObject(forKey: id as NSString)
    }

    static func evictSongs(for track: Object) {
        for id in (try? Resources.playbackIDs(track)) ?? [] {
            evictSong(id)
        }
    }

    /// 通过原生 MusicCatalogResourceRequest 拉取目录歌曲，失败时回退 REST fetchSong。
    static func fetchNativeSong(_ id: String) async throws -> Song {
        do {
            let request = MusicCatalogResourceRequest<Song>(
                matching: \.id,
                equalTo: MusicItemID(try Resources.identifier(id))
            )
            if let song = try await request.response().items.first, song.playParameters != nil {
                remember(song, id: id)
                return song
            }
        } catch is CancellationError {
            throw CancellationError()
        } catch {
            // 原生目录请求失败时回退 REST 获取，避免单一路径瞬态异常阻塞重试。
        }
        return try await fetchSong(id)
    }

    // The queue caller batches at most 50 tracks. Avoid a request per track,
    // and retry library misses by catalog identity when available.
    static func queueSongs(_ tracks: [QueueTrack]) async -> [String: Song] {
        var songs = [String: Song]()
        for track in tracks {
            songs[track.id] = cachedSong(track.resourceID) ?? cachedSong(track.id)
        }
        for library in [true, false] {
            var keys = [String: String]()
            for track in tracks where songs[track.id] == nil {
                let id = library ? track.resourceID : track.id
                guard id.hasPrefix("library-") == library,
                    let raw = try? Resources.identifier(library ? String(id.dropFirst(8)) : id) else { continue }
                keys[raw] = track.id
            }
            guard !keys.isEmpty, !Task.isCancelled else { continue }
            do {
                let base = library ? "/v1/me/library" : "/v1/catalog/" + (try await countryCode())
                let response = try await fetch(
                    base + "/songs",
                    ["ids": keys.keys.sorted().joined(separator: ",")],
                    cacheSongs: false)
                let rows = response.rows
                let decoded = await Task.detached(priority: .userInitiated) {
                    decodeSongs(from: rows)
                }.value
                for (rawID, song) in decoded {
                    guard let id = keys[rawID] else { continue }
                    remember(song, id: library ? "library-" + rawID : rawID)
                    songs[id] = song
                }
            } catch {
                if !Task.isCancelled { NSLog("MusicKit queue batch failed (%ld)", (error as NSError).code) }
            }
        }
        return songs
    }

    private nonisolated static func decodeSong(_ row: Object) -> Song? {
        guard !row.object("attributes").object("playParams").isEmpty,
            let data = try? JSONSerialization.data(withJSONObject: ["data": [row]]),
            let song = try? JSONDecoder().decode(MusicItemCollection<Song>.self, from: data).first,
            song.playParameters != nil else { return nil }
        return song
    }

    private nonisolated static func decodeSongs(from rows: [Object]) -> [(String, Song)] {
        let validRows = rows.filter { !$0.object("attributes").object("playParams").isEmpty }
        guard !validRows.isEmpty else { return [] }
        if let data = try? JSONSerialization.data(withJSONObject: ["data": validRows]),
           let collection = try? JSONDecoder().decode(MusicItemCollection<Song>.self, from: data),
           collection.count == validRows.count {
            return zip(validRows, collection).compactMap { row, song in
                song.playParameters != nil ? (row.text("id"), song) : nil
            }
        }
        return validRows.compactMap { row in
            guard let song = decodeSong(row) else { return nil }
            return (row.text("id"), song)
        }
    }

    static func fetchSong(_ id: String) async throws -> Song {
        let prefix = id.hasPrefix("library-") ? "" : "/v1/catalog/" + (try await countryCode())
        let path = try Resources.location("song", id, catalog: prefix)
        let response = try await fetch(path)
        let data = try JSONSerialization.data(withJSONObject: response)
        let collection = try JSONDecoder().decode(MusicItemCollection<Song>.self, from: data)
        guard let song = collection.first, song.playParameters != nil else {
            throw MusicFailure.message("Apple Music 未提供此歌曲的播放参数，请检查原曲是否仍可播放。")
        }
        remember(song, id: id)
        return song
    }

    static func fetch(_ path: String, _ params: [String: String] = [:], post: Bool = false,
                      cacheSongs: Bool = true, body: Object? = nil) async throws -> Object {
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
        if let body {
            request.httpBody = try JSONSerialization.data(withJSONObject: body)
            request.setValue("application/json", forHTTPHeaderField: "Content-Type")
        }
        var response = try await MusicDataRequest(urlRequest: request).response()
        if !post && response.urlResponse.statusCode == 401 {
            // Only retry a rejected read once. MusicKit still owns both headers.
            try Task.checkCancellation()
            _ = try await MusicDataRequest.tokenProvider.developerToken(options: .ignoreCache)
            try Task.checkCancellation()
            response = try await MusicDataRequest(urlRequest: request).response()
        }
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
        if cacheSongs && result.rows.count > 1 { rememberSongs(result.rows) }
        return result
    }

    /// 专用于受控 DELETE 请求（如取消歌曲喜爱评级），避免向 fetch 暴露任意 HTTP 方法。
    static func delete(_ path: String, _ params: [String: String] = [:]) async throws {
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
        request.httpMethod = "DELETE"
        let response = try await MusicDataRequest(urlRequest: request).response()
        try Task.checkCancellation()
        switch response.urlResponse.statusCode {
        case 200...299:
            return
        case 401, 403:
            throw MusicFailure.message("请检查 Apple Music 授权、订阅和应用签名配置。")
        case 429:
            throw MusicFailure.message("Apple Music 请求过于频繁，请稍后重试。")
        default:
            throw MusicFailure.message("Apple Music 请求失败（\(response.urlResponse.statusCode)）")
        }
    }

    private static func rememberSongs(_ rows: [Object]) {
        let songRows = rows.filter {
            let type = $0.text("type")
            return type == "library-songs" || type == "songs"
        }
        guard !songRows.isEmpty else { return }
        Task.detached(priority: .utility) {
            let decoded = decodeSongs(from: songRows)
            var types = [String: String]()
            for row in songRows {
                types[row.text("id")] = row.text("type")
            }
            let typeMap = types
            await MainActor.run {
                for (rawID, song) in decoded {
                    let key = typeMap[rawID] == "library-songs" ? "library-" + rawID : rawID
                    remember(song, id: key)
                }
            }
        }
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
            let favorites = ref["appleFavorites"] as? Bool == true || item["appleFavorites"] as? Bool == true
            if favorites {
                item["appleFavorites"] = true
                item["title"] = "喜爱歌曲"
            }
            let rows = try await all(path + "/tracks", favorites ? ["include": "catalog"] : [:])
            songs = rows.filter { $0.text("type").hasSuffix("songs") }.compactMap(Resources.item)
            item["trackCount"] = songs.count
        }
        return [item, songs, songs.map { $0.text("id") }]
    }

    static func favorites(_ kind: String, _ ids: [String], _ catalog: String) async throws -> Object {
        guard let type = Resources.types[kind] else { throw MusicFailure.invalid }
        let values = try ids.filter { !$0.hasPrefix("library-") }.map(Resources.identifier)
        if values.isEmpty { return [:] }
        let response = try await fetch("\(catalog)/\(type)", ["ids": values.joined(separator: ","), "extend": "inFavorites"])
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
        let offset = Resources.offset(op, args)
        let paging = ["limit": "25", "offset": String(offset)]
        switch op {
        case "account":
            guard MusicAuthorization.currentStatus == .authorized else { throw MusicFailure.authorization }
            return ["uid": "apple", "nickname": "Apple Music"]
        case "vip":
            let status = try await MusicSubscription.current
            cachedSubscription = (status.canPlayCatalogContent, Date().addingTimeInterval(60))
            return [
                "vipLevel": status.canPlayCatalogContent ? "vip" : "none",
                "canBecomeSubscriber": status.canBecomeSubscriber,
                "cloudLibrary": status.hasCloudLibraryEnabled,
            ] as Object
        case "userPlaylists":
            let rows = try await all("/v1/me/library/playlists", ["limit": "100"])
            return try Resources.page(["data": rows])
        case "likedSongs", "likedAlbums":
            let start = offset
            let type = op == "likedSongs" ? "songs" : "albums"
            let response = try await fetch(
                "/v1/me/library/" + type,
                ["limit": "50", "offset": String(start), "include": "catalog"])
            var page = try Resources.page(response, offset: start)
            if type == "songs", let items = page["items"] as? [Object] {
                let ids = items.map { $0.text("id") }
                // Favorite membership is independent of library membership.
                if let country = try? await countryCode(),
                    let flags = try? await favorites("song", ids, "/v1/catalog/" + country) {
                    page["favoriteStates"] = flags
                }
            }
            return page
        case "resolveLink":
            return try Resources.resolveLink(first)
        default: break
        }
        let catalog = op == "search" ? "" : "/v1/catalog/" + (try await countryCode())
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
            case "song":
                for song in response.songs { remember(song, id: song.id.rawValue) }
                return try page(response.songs) { LocalLibrary.item($0, local: false) }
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
                        library ? ["ids": query.joined(separator: ","), "include": "catalog"]
                                : ["ids": query.joined(separator: ",")])
                    songs += result.rows.compactMap(Resources.item)
                }
            }
            return songs
        case "artistAlbums", "trackPage":
            let id = try Resources.identifier(op == "artistAlbums" ? first : ref.text("id"))
            let suffix = op == "artistAlbums" ? "/albums" : "/view/top-songs"
            return try await Resources.page(fetch(catalog + "/artists/" + id + suffix, paging), offset: offset)
        case "categories":
            let genres = try await all(catalog + "/genres")
            return genres.compactMap { genre -> [String: String]? in
                let id = genre.text("id")
                let name = genre.object("attributes").text("name")
                guard !id.isEmpty, !name.isEmpty else { return nil }
                return ["id": id, "name": name]
            }
        case "discover":
            if first == "daily" {
                let rows = try await Resources.recommendations { try await fetch($0) }
                return try Resources.page(["data": rows])
            }
            if first == "recent" {
                return try await Resources.page(fetch("/v1/me/recent/played/tracks", paging), offset: offset)
            }
            let type = first == "albums" ? "albums" : first == "charts" ? "songs" : "playlists"
            var params = paging
            params["types"] = type
            if let filter = args.dropFirst(2).first as? String, filter.hasPrefix("genre:") {
                params["genre"] = String(filter.dropFirst("genre:".count))
            }
            let result: Object
            do {
                result = try await fetch(catalog + "/charts", params)
            } catch let error as MusicDataRequest.Error
                where params["genre"] != nil && error.status == 404 && error.code == 40400 {
                // 部分流派只有歌曲榜和专辑榜。该区没有对应榜单时结束分页，保留其他区的结果。
                return try Resources.page(["data": [Object]()], offset: offset)
            }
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
        case "importAddTrack":
            let catalogId = ref.text("catalogId")
            let title = ref.text("title")
            let targetKind = ref.text("target")
            let existingPlaylistID = ref.text("playlistID")
            let playlistName = ref.text("playlistName")
            let target: ImportTarget
            if targetKind == "favorites" {
                target = .favorites
            } else {
                let finalName = playlistName.isEmpty ? "导入歌单" : playlistName
                target = .newPlaylist(
                    name: finalName,
                    description: "由外部歌单分享链接导入（PlaylistOut）"
                )
            }
            let addFavoriteToLibrary = ref["addFavoriteToLibrary"] as? Bool ?? false
            let addPlaylistToLibrary = ref["addPlaylistToLibrary"] as? Bool ?? false
            let result = try await PlaylistImporter.addSingleTrack(
                catalogId: catalogId,
                title: title,
                target: target,
                existingPlaylistID: existingPlaylistID.isEmpty ? nil : existingPlaylistID,
                backend: AppleMusicImportBackend(
                    addFavoriteSongsToLibrary: addFavoriteToLibrary,
                    addPlaylistSongsToLibrary: addPlaylistToLibrary
                )
            )
            return ["createdPlaylistID": result.createdPlaylistID ?? ""]
        default: throw MusicFailure.message("Apple Music 未提供此操作。")
        }
    }
}
