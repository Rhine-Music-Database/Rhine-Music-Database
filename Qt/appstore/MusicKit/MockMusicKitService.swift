#if USE_MUSICKIT_MOCK
import Foundation
#if os(iOS)
import AVFAudio
#endif

@MainActor
final class MockMusicKitService: MusicServiceProtocol {
    enum Scenario: String { case normal, denied, restricted, unsubscribed, timeout, empty, playbackError }
    let scenario: Scenario
    private var rows: [Object]
    private var favorites = Set<String>()
    private var created = Set<String>()
    private let clock: () -> Double
    private var current = ""
    private var position = 0.0
    private var started: Double?
    private var duration = 0.0
    private var ended = 0
    private var advances = 0
    private var currentRow = -1
    private var upcoming: (id: String, row: Int, advances: Bool)?
    private var failure = ""
    private(set) var authorized = false
    var changed: (() -> Void)?
#if os(iOS)
    private var audio: AVAudioPlayer?
#endif

    init(fixture: URL? = Bundle.main.url(forResource: "MockLibrary", withExtension: "json"),
         scenario: Scenario = Scenario(rawValue: ProcessInfo.processInfo.environment["MUSICKIT_SCENARIO"] ?? "") ?? .normal,
         clock: @escaping () -> Double = { ProcessInfo.processInfo.systemUptime * 1000 }) {
        self.scenario = scenario
        self.clock = clock
        let data = fixture.flatMap { try? Data(contentsOf: $0) }
        rows = (data.flatMap { try? JSONSerialization.jsonObject(with: $0) as? Object })?.rows ?? []
    }

    private func items(_ type: String) -> [Object] { rows.filter { $0.text("type") == type } }
    private func song(_ id: String) -> Object? { items("songs").first { $0.text("id") == id }.flatMap(Resources.item) }

    private func mutate(_ route: String, _ values: Object) throws -> Object {
        let id = values.text("id")
        switch route {
        case "/like" where values["like"] as? Bool == false:
            guard !id.isEmpty else { throw MusicFailure.invalid }
            favorites.remove("song:" + id)
            return ["state": "not-subscribed"]
        case "/playlist/create":
            let raw = "mock-" + UUID().uuidString
            let row: Object = ["id": raw, "type": "library-playlists",
                               "attributes": ["name": values.text("name"), "canEdit": true] as Object]
            created.insert(raw)
            rows.append(row)
            return ["applied": true, "item": Resources.item(row)!]
        case "/playlist/name/update", "/playlist/tracks":
            let target = route == "/playlist/tracks" ? values.text("pid") : id
            guard let index = rows.firstIndex(where: { Resources.item($0)?.text("id") == target }),
                  created.contains(rows[index].text("id")) else { throw MusicFailure.invalid }
            var attributes = rows[index].object("attributes")
            if route == "/playlist/name/update" {
                attributes["name"] = values.text("name")
            } else {
                var tracks = rows[index].object("relationships").object("tracks").rows
                let songID = values.text("tracks")
                guard song(songID) != nil else { throw MusicFailure.invalid }
                switch values.text("op") {
                case "add": tracks.append(["type": "songs", "id": songID])
                case "del":
                    let positions = tracks.indices.filter { tracks[$0].text("id") == songID }
                    guard !positions.isEmpty else { throw MusicFailure.message("未在歌单中找到此曲，请刷新后重试") }
                    guard positions.count == 1 else { throw MusicFailure.message("歌单有重复歌曲，无法单独移除") }
                    tracks.remove(at: positions[0])
                default: throw MusicFailure.invalid
                }
                attributes["trackCount"] = tracks.count
                rows[index]["relationships"] = ["tracks": ["data": tracks]]
            }
            rows[index]["attributes"] = attributes
            if route == "/playlist/name/update" {
                return ["applied": true, "name": attributes.text("name")]
            }
            return [:]
        default:
            let kinds = ["/like": "song", "/playlist/subscribe": "playlist", "/artist/sub": "artist", "/album/sub": "album"]
            guard let kind = kinds[route], !id.isEmpty,
                  route == "/like" ? values["like"] as? Bool == true : values["t"] as? Int == 1
            else { throw MusicFailure.invalid }
            favorites.insert(kind + ":" + id)
            return ["state": "subscribed"]
        }
    }

    func perform(_ op: String, _ args: [Any]) async throws -> Any {
        guard !rows.isEmpty else { throw MusicFailure.message("缺少离线测试数据") }
        if op == "loginBegin" {
            if scenario == .restricted { throw MusicFailure.message("设备限制了媒体访问") }
            guard scenario != .denied else { throw MusicFailure.authorization }
            authorized = true
            return true
        }
        guard authorized else { throw MusicFailure.authorization }
        let first = args.first as? String ?? ""
        let ref = args.first as? Object ?? [:]
        func page(_ data: [Object]) throws -> Object { try Resources.page(["data": data]) }
        switch op {
        case "mutate": return try mutate(first, args.dropFirst().first as? Object ?? [:])
        case "userPlaylists":
            let favorite: Object = ["type": "library-playlists", "id": "p.favorites",
                "attributes": ["name": "Favorite Songs", "canEdit": false, "isPublic": false,
                    "hasCatalog": true, "playParams": ["globalId": "pl.mock"]] as Object]
            return try page([favorite] + items("library-playlists") + items("playlists"))
        case "account": return ["uid": "apple", "nickname": "Echo Mock"]
        case "vip": return ["vipLevel": scenario == .unsubscribed ? "none" : "vip",
                            "canBecomeSubscriber": scenario == .unsubscribed, "cloudLibrary": scenario != .unsubscribed] as Object
        case "search", "discover", "likedSongs", "likedAlbums", "artistAlbums", "trackPage":
            if scenario == .timeout { throw URLError(.timedOut) }
            if op == "likedSongs" {
                let songs = items("songs")
                var result = try page(songs)
                let ids = songs.map { $0.text("id") }
                result["favoriteStates"] = try await perform("likedState", [ids])
                return result
            }
            var type = "songs"
            if op == "search" {
                type = Resources.types[args.dropFirst().first as? String ?? ""] ?? ""
            } else if (op == "discover" && ["daily", "playlists"].contains(first)) {
                type = "playlists"
            } else if op == "likedAlbums" || op == "artistAlbums" || (op == "discover" && first == "albums") {
                type = "albums"
            }
            if op == "search" && scenario == .empty { return try page([]) }
            return try page(items(type).filter { row in
                let a = row.object("attributes")
                return op != "search" || first.isEmpty || [a.text("name"), a.text("albumName"), a.text("artistName")]
                    .contains { $0.localizedCaseInsensitiveContains(first) }
            })
        case "detail":
            if ref.text("id") == "library-p.favorites" {
                let songs = items("songs").compactMap(Resources.item).filter { favorites.contains("song:" + $0.text("id")) }
                return [ref, songs] as [Any]
            }
            guard let row = rows.first(where: { Resources.item($0)?.text("id") == ref.text("id") }),
                let item = Resources.item(row) else { throw MusicFailure.invalid }
            let tracks = row.object("relationships").object("tracks").rows.compactMap { song($0.text("id")) }
            return [item, tracks] as [Any]
        case "songs": return (args.first as? [String] ?? []).compactMap(song)
        case "categories":
            if scenario == .timeout { throw URLError(.timedOut) }
            if scenario == .empty { return [[String: String]]() }
            return [["id": "14", "name": "流行乐"], ["id": "21", "name": "摇滚"],
                    ["id": "7", "name": "电子音乐"], ["id": "11", "name": "爵士乐"]]
        case "suggest": return ["Echo Lab", "回声"]
        case "translateLyrics": return Object()
        case "likedState":
            var states = Object()
            for id in args.first as? [String] ?? [] {
                states[id] = favorites.contains("song:" + id) ? "subscribed" : "not-subscribed"
            }
            return states
        case "subscriptionStatus":
            let id = args.dropFirst().first as? String ?? ""
            return favorites.contains(first + ":" + id) ? "subscribed" : "not-subscribed"
        case "lyrics":
            guard ref.text("id") == "101" else { return Object() }
            // 离线样本直接给出固定文档，真实解析由公共层的同一组输入验证。
            return ["version": 1, "timing": "line", "source": "mock", "offsetMs": 0,
                    "plainText": "离线试听\n节拍继续\n即将切歌",
                    "lines": [["startMs": 0, "text": "离线试听"], ["startMs": 4000, "text": "节拍继续"],
                              ["startMs": 8000, "text": "即将切歌"]]] as Object
        case "playback":
            guard scenario != .unsubscribed else { throw MusicFailure.message("完整播放需要有效的 Apple Music 订阅。") }
            guard scenario != .playbackError else { throw MusicFailure.message("模拟播放失败") }
            try load(ref.text("id"), at: args.dropFirst().first as? Double ?? 0, paused: args.dropFirst(2).first as? Bool ?? false)
            return ["qualityId": "system"]
        default: throw MusicFailure.message("离线模式不支持此操作")
        }
    }

    private func load(_ id: String, at offset: Double, paused: Bool) throws {
        guard let track = song(id), let length = track["duration"] as? Int else { throw MusicFailure.invalid }
        control("stop", 0)
        duration = Double(length)
        current = id
        position = min(duration, max(0, offset))
#if os(iOS)
        let session = AVAudioSession.sharedInstance()
        try session.setCategory(.playback)
        try session.setActive(true)
        guard let file = Bundle.main.url(forResource: "EchoTone", withExtension: "wav") else { throw MusicFailure.invalid }
        audio = try AVAudioPlayer(contentsOf: file)
        if let audio { audio.currentTime = (position / 1000).truncatingRemainder(dividingBy: audio.duration) }
        audio?.numberOfLoops = -1
#endif
        if !paused { control("resume", 0) }
        if !failure.isEmpty { throw MusicFailure.message(failure) }
    }

    func setQueue(_ tracks: [QueueTrack], mode: String) {
        let ordered = QueueTrack.upcoming(tracks, from: current, wrap: mode == "all" || mode == "shuffle")
        upcoming = nil
        currentRow = ordered.first?.row ?? -1
        guard !ordered.isEmpty else { return }
        if mode == "one" || (mode != "off" && tracks.count == 1) {
            upcoming = (current, currentRow, false)
        } else if ordered.count > 1 {
            upcoming = (ordered[1].id, ordered[1].row ?? -1, true)
        }
    }
    private var time: Double { position + (started.map { clock() - $0 } ?? 0) }

    func control(_ action: String, _ value: Double) {
        switch action {
        case "stop":
            currentRow = -1
            current = ""; upcoming = nil; failure = ""; started = nil; duration = 0; position = 0
#if os(iOS)
            audio?.stop()
            audio = nil
#endif
        case "pause", "manual-pause":
            position = time; started = nil
#if os(iOS)
            audio?.pause()
#endif
        case "resume", "manual-resume":
            guard started == nil, !current.isEmpty else { return }
#if os(iOS)
            guard audio?.play() == true else { failure = "测试音频无法播放"; return }
#endif
            started = clock()
        case "seek":
            position = min(duration, max(0, value))
            if started != nil { started = clock() }
#if os(iOS)
            if let audio { audio.currentTime = (position / 1000).truncatingRemainder(dividingBy: audio.duration) }
#endif
        default: return
        }
        changed?()
    }

    func state() -> Object {
        if started != nil && time >= duration {
            if let next = upcoming {
                do {
                    try load(next.id, at: 0, paused: false)
                    currentRow = next.row
                    if next.advances { advances += 1 }
                    else { upcoming = next }
                }
                catch { control("stop", 0); failure = error.localizedDescription }
            } else {
                control("pause", 0)
                ended += 1
            }
        }
        return ["musicKitTrack": current, "musicKitAdvance": advances,
            "musicKitQueueIndex": currentRow,
            "playing": started != nil, "requested": started != nil,
            "buffering": false, "seekable": duration > 0, "position": min(time, duration),
            "duration": duration, "ended": ended, "error": failure, "audioVariant": "Mock"]
    }
}
#endif
