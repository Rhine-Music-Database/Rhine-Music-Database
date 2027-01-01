import Foundation
import MusicKit

#if os(iOS) || RHINE_NATIVE_IMPORT_CHECKS
@MainActor @_cdecl("rhineMusicImportScope")
func rhineMusicImportScope(_ key: UnsafePointer<CChar>, _ begin: Bool) {
    AppleMusicImportBackend.scopes[String(cString: key)] = begin ? ImportPlaylist() : nil
}

// 新建歌单的系统索引可能暂时落后。只在同一任务内复用创建和追加返回的原生对象。
@MainActor final class ImportPlaylist {
    var playlist: Playlist?
}
#endif

// 仅保留 MusicKit 的请求、原生对象和授权边界。匹配、批次、取消和进度由 C++ 所有。
enum AppleMusicImportBackend {
#if os(iOS) || RHINE_NATIVE_IMPORT_CHECKS
    @MainActor static var scopes = [String: ImportPlaylist]()

    @MainActor private static func create(_ key: String, name: String, description: String) async throws -> String {
        guard let scope = scopes[key], scope.playlist == nil else { throw MusicFailure.invalid }
        let playlist = try await MusicLibrary.shared.createPlaylist(name: name, description: description)
        LibraryWrites.recordCreation(playlist)
        try Task.checkCancellation()
        guard scopes[key] === scope else { throw CancellationError() }
        scope.playlist = playlist
        return "library-" + (try Resources.rawPlaylistID(playlist.id.rawValue))
    }

    @MainActor private static func append(_ key: String, playlistID: String, songID: String) async throws {
        guard let scope = scopes[key] else { throw MusicFailure.invalid }
        let playlist: Playlist
        if let current = scope.playlist {
            guard try Resources.rawPlaylistID(current.id.rawValue) == playlistID else { throw MusicFailure.invalid }
            playlist = current
        } else {
            guard let existing = try await LibraryWrites.nativePlaylist(playlistID) else { throw MusicFailure.invalid }
            playlist = existing
        }
        let song = try await LibraryWrites.song(songID)
        try Task.checkCancellation()
        guard scopes[key] === scope else { throw CancellationError() }
        scope.playlist = try await MusicLibrary.shared.add(song, to: playlist)
    }
#endif

    private static func catalogID(_ id: String) throws -> String {
        guard !id.isEmpty, id.utf8.count <= 24, id.utf8.allSatisfy({ (48...57).contains($0) })
        else { throw MusicFailure.invalid }
        return id
    }

    private static func candidate(_ row: Object) -> Object? {
        guard row.text("type") == "songs", let id = try? catalogID(row.text("id")) else { return nil }
        let attributes = row.object("attributes")
        return ["id": id, "title": attributes.text("name"), "artist": attributes.text("artistName"),
                "album": attributes.text("albumName"), "duration": attributes["durationInMillis"] as? Int ?? 0,
                "isrc": attributes.text("isrc"), "playable": !attributes.object("playParams").isEmpty]
    }

    private static func search(_ query: String) async throws -> [Object] {
        guard !query.isEmpty else { throw MusicFailure.invalid }
        var request = MusicCatalogSearchRequest(term: query, types: [Song.self])
        request.limit = 15
        for attempt in 0..<2 {
            try Task.checkCancellation()
            do {
                let response = try await request.response()
                return response.songs.map { song in
                    ["id": song.id.rawValue, "title": song.title, "artist": song.artistName,
                     "album": song.albumTitle ?? "", "duration": Int(((song.duration ?? 0) * 1000).rounded()),
                     "isrc": song.isrc ?? "", "playable": song.playParameters != nil] as Object
                }
            } catch is CancellationError {
                throw CancellationError()
            } catch {
                if attempt == 0 { try await Task.sleep(nanoseconds: 500_000_000) }
            }
        }
        let country = try await Catalog.countryCode()
        let result = try await Catalog.fetch("/v1/catalog/\(country)/search",
            ["term": query, "types": "songs", "limit": "15"], cacheSongs: false)
        return result.object("results").object("songs").rows.compactMap(candidate)
    }

    static func perform(_ action: String, _ payload: Object) async throws -> Any {
        try Task.checkCancellation()
        switch action {
        case "search":
            return try await search(payload.text("term"))
        case "isrc":
            guard let codes = payload["codes"] as? [String], (1...25).contains(codes.count) else {
                throw MusicFailure.invalid
            }
            let country = try await Catalog.countryCode()
            let ids = try codes.map(Resources.identifier).joined(separator: ",")
            let rows = try await Catalog.fetch("/v1/catalog/\(country)/songs",
                ["filter[isrc]": ids], cacheSongs: false)
            return rows.rows.compactMap(candidate)
        case "cloud":
            let subscription = try await MusicSubscription.current
            guard subscription.hasCloudLibraryEnabled else {
#if os(macOS)
                throw MusicFailure.message("请先在“音乐 → 设置 → 通用”中开启“同步资料库”。")
#else
                throw MusicFailure.message("请先在系统“设置 → App → 音乐”中开启“同步资料库”，再执行写入。")
#endif
            }
            return true
        case "create":
            let name = payload.text("name")
            let description = payload.text("description")
            guard !name.isEmpty else { throw MusicFailure.invalid }
#if os(macOS) && !RHINE_NATIVE_IMPORT_CHECKS
            let item = try await LibraryWrites.createPlaylist(name: name, description: description)
            return item.text("id")
#else
            return try await create(payload.text("importID"), name: name, description: description)
#endif
        case "favorite":
            _ = try await Catalog.fetch("/v1/me/favorites",
                ["ids[songs]": try catalogID(payload.text("id"))], post: true, cacheSongs: false)
            return true
        case "library", "append", "appendNative":
            guard let values = payload["ids"] as? [String], (1...15).contains(values.count) else {
                throw MusicFailure.invalid
            }
            let ids = try values.map(catalogID)
            if action == "library" {
                _ = try await Catalog.fetch("/v1/me/library",
                    ["ids[songs]": ids.joined(separator: ",")], post: true, cacheSongs: false)
                return true
            }
            let raw = try Resources.rawPlaylistID(payload.text("playlistID"))
            if action == "appendNative" {
#if os(iOS) || RHINE_NATIVE_IMPORT_CHECKS
                guard ids.count == 1 else { throw MusicFailure.invalid }
                try await append(payload.text("importID"), playlistID: raw, songID: ids[0])
                return true
#else
                throw MusicFailure.invalid
#endif
            }
            _ = try await Catalog.fetch("/v1/me/library/playlists/\(raw)/tracks",
                post: true, cacheSongs: false, body: ["data": ids.map { ["id": $0, "type": "songs"] }])
            return true
        default: throw MusicFailure.invalid
        }
    }
}
