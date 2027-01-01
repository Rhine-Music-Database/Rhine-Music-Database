import Foundation

typealias Object = [String: Any]

struct QueueTrack: Codable, Equatable {
    let id: String
    let libraryId: String?
    var current: Bool?
    var row: Int?

    // 每次换曲只补足接下来的三首，避免连续向还未落定的系统队尾追加。
    static let lookahead = 3

    // Order the desired queue starting at the anchor track. When wrap is enabled,
    // tracks preceding the anchor follow the tail so loop-all avoids a full rebuild.
    static func upcoming(_ tracks: [Self], from anchor: String, wrap: Bool, currentIndex: Int = 0) -> [Self] {
        let index: Int
        if let selected = tracks.firstIndex(where: { $0.current == true }) {
            // 从实际选中行反推已安装队列的起点。重复的歌曲 ID 不能用作行号。
            guard tracks.indices.contains(currentIndex), wrap || selected >= currentIndex else { return [] }
            index = (selected - currentIndex + tracks.count) % tracks.count
            guard tracks[index].id == anchor else { return [] }
        } else {
            guard let first = tracks.firstIndex(where: { $0.id == anchor }) else { return [] }
            index = first
        }
        let after = Array(tracks[index...])
        return wrap ? after + Array(tracks[..<index]) : after
    }

    // Return only the new suffix when desired preserves the installed prefix.
    // Returns nil when the prefix changed (e.g. shuffle or reorder).
    static func appendableTail(_ desired: [Self], installed: [String], currentIndex: Int) -> [Self]? {
        guard !installed.isEmpty, desired.count >= installed.count else { return nil }
        for (index, id) in installed.enumerated() where desired[index].id != id {
            return nil
        }
        let available = max(0, currentIndex + 1 + lookahead - installed.count)
        return Array(desired.dropFirst(installed.count).prefix(available))
    }

    var resourceID: String {
        guard let libraryId, !libraryId.isEmpty else { return id }
        return "library-" + libraryId
    }
}

// Only numeric stage/error codes are exported to the performance recording.
struct PlaybackFailure: LocalizedError {
    enum Stage: Int {
        case library = 1, subscription, catalog, parameters, prepare, audio, play

        var label: String {
            switch self {
            case .library: return "读取资料库歌曲"
            case .subscription: return "检查订阅"
            case .catalog: return "读取目录歌曲"
            case .parameters: return "检查播放权限"
            case .prepare: return "准备播放"
            case .audio: return "启动音频会话"
            case .play: return "开始播放"
            }
        }
    }
    enum PrepareRetryAction: Equatable {
        case reinstallCurrent(delayMs: Int)
        case refreshCatalog(delayMs: Int, preferNativeCatalog: Bool)
        case refreshLibrary(delayMs: Int)

        var delayMs: Int {
            switch self {
            case .reinstallCurrent(let delayMs),
                 .refreshCatalog(let delayMs, _),
                 .refreshLibrary(let delayMs):
                return delayMs
            }
        }
    }

    static func isPrepareError6(_ error: Error) -> Bool {
        var current: NSError? = error as NSError
        for _ in 0..<4 {
            guard let item = current else {
                break
            }
            if item.domain == "MPMusicPlayerControllerErrorDomain" && item.code == 6 {
                return true
            }
            current = item.userInfo[NSUnderlyingErrorKey] as? NSError
        }
        return false
    }

    static func canRetryCatalog(_ error: Error, track: Object) -> Bool {
        let id = track.text("id")
        return isPrepareError6(error)
            && !track.text("libraryId").isEmpty && !id.isEmpty && !id.hasPrefix("library-")
    }

    /// 针对 MPMusicPlayerControllerErrorDomain Code=6 生成分层恢复步骤。
    static func prepareRetrySteps(for error: Error, track: Object) -> [PrepareRetryAction] {
        guard isPrepareError6(error) else {
            return []
        }
        let id = track.text("id")
        guard !id.isEmpty else {
            return []
        }
        if id.hasPrefix("library-") {
            return [
                .reinstallCurrent(delayMs: 150),
                .refreshLibrary(delayMs: 350),
            ]
        }
        if !track.text("libraryId").isEmpty {
            return [
                .refreshCatalog(delayMs: 150, preferNativeCatalog: false),
                .refreshCatalog(delayMs: 350, preferNativeCatalog: true),
            ]
        }
        return [
            .reinstallCurrent(delayMs: 150),
            .refreshCatalog(delayMs: 350, preferNativeCatalog: true),
        ]
    }

    /// 执行 prepareToPlay 并按错误类型分层退避重试，避免切歌瞬态或缓存失效直接报错。
    static func prepareWithRetry(
        track: Object,
        sleep: (Int) async throws -> Void,
        prepare: () async throws -> Void,
        applyStep: (PrepareRetryAction) async throws -> Void
    ) async throws {
        do {
            try await prepare()
            return
        } catch is CancellationError {
            throw CancellationError()
        } catch {
            let steps = prepareRetrySteps(for: error, track: track)
            guard !steps.isEmpty else {
                throw PlaybackFailure(stage: .prepare, cause: error)
            }
            var lastError = error
            for step in steps {
                try Task.checkCancellation()
                try await sleep(step.delayMs)
                try Task.checkCancellation()
                do {
                    try await applyStep(step)
                    try Task.checkCancellation()
                    try await prepare()
                    return
                } catch is CancellationError {
                    throw CancellationError()
                } catch {
                    guard isPrepareError6(error) else {
                        throw PlaybackFailure(stage: .prepare, cause: error)
                    }
                    lastError = error
                }
            }
            throw PlaybackFailure(stage: .prepare, cause: lastError)
        }
    }

    let stage: Stage
    let cause: Error
    var code: Int { (cause as NSError).code }
    var errorDescription: String? {
        let detail = cause is DecodingError ? "无法解析系统返回的音乐数据" : cause.localizedDescription
        return "Apple Music " + stage.label + "失败（" + String(code) + "）：" + detail
    }
}

enum MusicFailure: LocalizedError {
    case message(String)
    case authorization
    case invalid

    var errorDescription: String? {
        switch self {
        case .message(let text): return text
        case .authorization: return "请在系统设置中允许访问媒体与 Apple Music，然后重新连接。"
        case .invalid: return "Apple Music 返回的数据不完整，或该资源在当前地区不可用。"
        }
    }
}

extension Dictionary where Key == String, Value == Any {
    func text(_ key: String) -> String { self[key] as? String ?? "" }
    func object(_ key: String) -> Object { self[key] as? Object ?? [:] }
    var rows: [Object] { self["data"] as? [Object] ?? [] }
}

// A library ID is private to the current account. Keep both identities when Apple
// supplies a catalog counterpart, including on tracks nested in library playlists.
enum Resources {
    static let types = ["song": "songs", "artist": "artists", "album": "albums", "playlist": "playlists"]

    static func identifier(_ value: String) throws -> String {
        guard !value.isEmpty, value != ".", value != "..", value.utf8.count <= 256,
            value.allSatisfy({ $0.isASCII && ($0.isLetter || $0.isNumber || "._-".contains($0)) })
        else { throw MusicFailure.invalid }
        return value
    }

    /// 去掉 library- 前缀并校验，得到 REST 路径使用的歌单 ID。
    /// 只在值本身带前缀时才去除，避免误删真实 ID 的前 8 个字符。
    static func rawPlaylistID(_ value: String) throws -> String {
        let prefix = "library-"
        let rawValue = value.hasPrefix(prefix) ? String(value.dropFirst(prefix.count)) : value
        return try identifier(rawValue)
    }

    // canEdit permits appending. MusicLibrary.edit requires a playlist created by this app.
    private static func createdHere(_ value: String) -> Bool {
        guard let rawID = try? rawPlaylistID(value) else { return false }
#if USE_MUSICKIT_MOCK
        return rawID.hasPrefix("mock-")
#else
        return UserDefaults.standard.bool(forKey: "echo.createdPlaylist." + rawID)
            || UserDefaults.standard.bool(forKey: "echo.createdPlaylist.library-" + rawID)
#endif
    }

    static func recordCreation(_ value: String) {
        guard let rawID = try? rawPlaylistID(value) else { return }
#if !USE_MUSICKIT_MOCK
        UserDefaults.standard.set(true, forKey: "echo.createdPlaylist." + rawID)
#endif
    }

    // Keep queue identity stable even when the library also supplies a catalog ID.
    static func playbackIDs(_ track: Object) throws -> [String] {
        let id = try identifier(track.text("id"))
        if id.hasPrefix("library-") { return [id] }
        let library = track.text("libraryId")
        return library.isEmpty ? [id] : ["library-" + (try identifier(library)), id]
    }

    static func item(_ row: Object) -> Object? {
        let type = row.text("type")
        let library = type.hasPrefix("library-")
        let base = library ? String(type.dropFirst(8)) : type
        guard let kind = types.first(where: { $0.value == base })?.key,
            let raw = try? identifier(row.text("id"))
        else { return nil }
        let a = row.object("attributes")
        let edges = row.object("relationships")
        let params = a.object("playParams")
        let counterpart = edges.object("catalog").rows.first ?? [:]
        let catalog = library ? (counterpart.text("id").isEmpty ? params.text("catalogId") : counterpart.text("id")) : raw
        let id = library && (catalog.isEmpty || kind == "playlist") ? "library-" + raw : catalog
        let primary = a.object("artwork").text("url")
        let fallback = counterpart.object("attributes").object("artwork").text("url")
        let artwork = (primary.isEmpty ? fallback : primary)
            .replacingOccurrences(of: "{w}", with: "1024").replacingOccurrences(of: "{h}", with: "1024")
        // 列表和详情可能只返回一种资料库标识。不能以共享的 catalogId 或歌单名判断归属。
        let editable = a["canEdit"] as? Bool
        let libraryPlaylist = type == "library-playlists"
        var owned = libraryPlaylist && editable != false && createdHere(raw)
        if libraryPlaylist && editable != false && !owned && createdHere(params.text("id")) {
            // 详情请求可能省略 playParams，保留已验证的 REST 资料库 ID。
            recordCreation(raw)
            owned = true
        }
        let canAdd = libraryPlaylist && (editable == true || owned)
        let artists = edges.object("artists").rows.map {
            ["id": $0.text("id"), "name": $0.object("attributes").text("name")]
        }
        var result: Object = [
            "id": id, "kind": kind,
            "catalogId": catalog, "libraryId": library ? raw : "",
            "title": a.text("name"),
            "appleFavorites": false, "lastModifiedDate": a.text("lastModifiedDate"),
            "album": a.text("albumName"), "albumID": edges.object("albums").rows.first?.text("id") ?? "",
            "artist": a["artistName"] as? String ?? a.text("curatorName"), "artists": artists,
            "creatorID": owned ? "apple" : "", "owned": owned, "canAddTracks": canAdd, "date": a.text("releaseDate"),
            "cover": artwork, "duration": a["durationInMillis"] as? Int ?? 0,
            "trackCount": a["trackCount"] as? Int ?? 0, "isrc": a.text("isrc"),
            "description": a.object("description")["standard"] as? String
                ?? a.object("editorialNotes").text("standard"),
            "sourceUrl": a.text("url"), "audioVariants": a["audioVariants"] as? [String] ?? [],
        ]
        if type == "library-songs" && catalog.isEmpty {
            result["emptyImport"] = params.isEmpty && a.text("artistName").isEmpty &&
                a.text("albumName").isEmpty && primary.isEmpty && a["durationInMillis"] is Int
        }
        if libraryPlaylist {
            result["canEdit"] = editable
            result["isPublic"] = a["isPublic"] as? Bool
            result["hasCatalog"] = a["hasCatalog"] as? Bool == true
            result["hasGlobalId"] = !params.text("globalId").isEmpty
        }
        return result
    }

    static func allowsPlaylistWrite(_ row: Object, id: String, forRename: Bool) -> Bool {
        guard row.text("type") == "library-playlists", let item = item(row), item.text("id") == id,
            item["canAddTracks"] as? Bool == true else { return false }
        return !forRename || item["owned"] as? Bool == true
    }

    // REST 仅用于核对权限和资料库标识。改名必须使用本机资料库返回的对象。
    static func renamePlaylist<NativePlaylist>(
        _ row: Object, id: String,
        lookup: (String) async throws -> NativePlaylist?,
        edit: (NativePlaylist) async throws -> String
    ) async throws -> String {
        guard allowsPlaylistWrite(row, id: id, forRename: true) else {
            throw MusicFailure.message("此歌单不可编辑。")
        }
        let raw = try rawPlaylistID(id)
        var candidates = [raw]
        let params = row.object("attributes").object("playParams")
        if let alternate = try? rawPlaylistID(params.text("id")), alternate != raw {
            candidates.append(alternate)
        }
        for candidate in candidates {
            try Task.checkCancellation()
            guard let playlist = try await lookup(candidate) else { continue }
            try Task.checkCancellation()
            do {
                return try await edit(playlist)
            } catch let error as NSError where
                error.domain == "MPModelLibrarySDKPlaylistEditChangeRequestOperationErrorDomain" && error.code == -10004 {
                // 写入结果不确定，不能换一个 ID 再发起编辑。
                throw MusicFailure.message("Apple Music 未能确认改名，请刷新资料库核对歌单名称后再试。")
            }
        }
        throw MusicFailure.message("本机资料库尚未找到此歌单，请等待 Apple Music 同步后重试。")
    }

#if RHINE_PLAYLIST_EDIT
    // 只投影身份。原生条目和播放参数始终留在 MusicKit，避免为大歌单构造整页 JSON。
    static func editIndices(_ action: String, values: Object, entries: [[String]],
                            serverTracks: [Object]) throws -> [Int] {
        let moving = action == "reorder"
        let count = entries.count
        guard (moving || action == "remove"), count > 0, count == serverTracks.count,
              count <= Int(Int32.max) / 12 else { throw MusicFailure.message("歌单尚未同步，请稍后重试") }
        let expected = values["expected"] as? [String] ?? []
        let requested = values["ids"] as? [String] ?? []
        guard !moving || (expected.count == count && requested.count == count) else {
            throw MusicFailure.message("歌单曲目不完整或重复，请刷新后重试")
        }
        var tokens = [String: Int32](minimumCapacity: count * 3)
        func token(_ value: String) -> Int32 {
            if value.isEmpty { return 0 }
            if let existing = tokens[value] { return existing }
            let next = Int32(tokens.count + 1)
            tokens[value] = next
            return next
        }
        var rows = [RhinePlaylistEntry]()
        rows.reserveCapacity(count)
        for (index, server) in serverTracks.enumerated() {
            let local = entries[index]
            let params = server.object("attributes").object("playParams")
            let linked = server.object("relationships").object("catalog").rows.first?.text("id") ?? ""
            let type = server.text("type")
            let raw = server.text("id")
            let row = RhinePlaylistEntry(
                nativeID: token(local.first ?? ""),
                nativeItem: local.count > 1 ? token(local[1]) : 0,
                nativeCatalog: local.count > 2 ? token(local[2]) : 0,
                remoteID: token(raw), remoteItem: token(params.text("id")),
                remoteCatalog: token(params.text("catalogId")), linkedCatalog: token(linked),
                libraryID: moving && type == "library-songs" ? token("library-" + raw) : 0,
                expected: moving ? token(expected[index]) : 0, requested: moving ? token(requested[index]) : 0,
                song: (type == "songs" || type == "library-songs") && (!moving || (try? identifier(raw)) != nil) ? 1 : 0
            )
            if let message = rhineCheckPlaylistEntry(row) {
                throw MusicFailure.message(String(cString: message))
            }
            rows.append(row)
        }
        let song = values.text("tracks")
        let raw = song.hasPrefix("library-") ? String(song.dropFirst(8)) : song
        let target = moving ? 0 : token(try identifier(raw))
        var indices = [Int32](repeating: -1, count: count)
        if let message = rhinePlaylistEdit(moving ? RhinePlaylistReorder : RhinePlaylistRemove, rows,
                                           Int32(count), target, token(values.text("libraryId")), &indices) {
            throw MusicFailure.message(String(cString: message))
        }
        if !moving { indices.removeLast() }
        guard indices.allSatisfy({ $0 >= 0 && $0 < count }) else { throw MusicFailure.invalid }
        return indices.map(Int.init)
    }
#endif

    static func offset(_ operation: String, _ args: [Any]) -> Int {
        let value: Any?
        switch operation {
        case "search": value = args.last
        case "likedSongs", "likedAlbums": value = args.first
        default: value = args.dropFirst().first
        }
        return max(0, value as? Int ?? 0)
    }

    static func page(_ response: Object, offset: Int = 0) throws -> Object {
        guard response["data"] is [Object] else { throw MusicFailure.invalid }
        let rows = response.rows
        return [
            "items": rows.compactMap(item), "rawCount": rows.count,
            "total": response.object("meta")["total"] as? Int ?? offset + rows.count,
            "more": !rows.isEmpty && !response.text("next").isEmpty,
        ]
    }

    static func recommendations(_ load: (String) async throws -> Object) async throws -> [Object] {
        var result = [Object]()
        var next = "/v1/me/recommendations"
        var seen = Set<String>()
        while !next.isEmpty {
            guard seen.insert(next).inserted else { throw MusicFailure.invalid }
            let groups = try await load(next)
            for group in groups.rows {
                var contents = group.object("relationships").object("contents")
                result += contents.rows
                var pages = Set<String>()
                while !contents.text("next").isEmpty {
                    let path = contents.text("next")
                    guard pages.insert(path).inserted else { throw MusicFailure.invalid }
                    contents = try await load(path)
                    result += contents.rows
                }
            }
            next = groups.text("next")
        }
        return result
    }

    static func location(_ kind: String, _ id: String, catalog: String) throws -> String {
        guard let type = types[kind] else { throw MusicFailure.invalid }
        if id.hasPrefix("library-") {
            return "/v1/me/library/\(type)/" + (try identifier(String(id.dropFirst(8))))
        }
        return "\(catalog)/\(type)/" + (try identifier(id))
    }
}
