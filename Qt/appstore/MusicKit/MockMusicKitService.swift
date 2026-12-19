#if USE_MUSICKIT_MOCK
import Foundation
#if os(iOS)
import AVFAudio
#endif

@MainActor
final class MockMusicKitService: MusicServiceProtocol {
    enum Scenario: String { case normal, denied, restricted, unsubscribed, timeout, empty, playbackError }
    let scenario: Scenario
    private let rows: [Object]
    private let clock: () -> Double
    private var current = ""
    private var position = 0.0
    private var started: Double?
    private var duration = 0.0
    private var ended = 0
    private var upcoming = ""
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
        case "account": return ["uid": "apple", "nickname": "Echo Mock"]
        case "vip": return ["vipLevel": scenario == .unsubscribed ? "none" : "vip", "cloudLibrary": false] as Object
        case "search", "discover", "userPlaylists", "likedSongs", "likedAlbums", "artistAlbums", "trackPage":
            if scenario == .timeout { throw URLError(.timedOut) }
            var type = "songs"
            if op == "search" {
                type = Resources.types[args.dropFirst().first as? String ?? ""] ?? ""
            } else if op == "userPlaylists" || (op == "discover" && ["daily", "playlists"].contains(first)) {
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
            guard let row = rows.first(where: { $0.text("id") == ref.text("id") }),
                let item = Resources.item(row) else { throw MusicFailure.invalid }
            let tracks = row.object("relationships").object("tracks").rows.compactMap { song($0.text("id")) }
            return [item, tracks, tracks.map { $0.text("id") }] as [Any]
        case "songs": return (args.first as? [String] ?? []).compactMap(song)
        case "suggest": return ["Echo Lab", "回声"]
        case "likedState", "translateLyrics": return Object()
        case "subscriptionStatus": return "not-subscribed"
        case "lyrics":
            guard ref.text("id") == "101" else { return Object() }
            var lyrics = LyricFormats.lrc("[00:00.00]离线试听\n[00:04.00]节拍继续\n[00:08.00]即将切歌", plain: "") ?? [:]
            lyrics["source"] = "mock"
            return lyrics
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

    func setUpcoming(_ id: String) { upcoming = id }
    private var time: Double { position + (started.map { clock() - $0 } ?? 0) }

    func control(_ action: String, _ value: Double) {
        switch action {
        case "stop":
            current = ""; upcoming = ""; failure = ""; started = nil; duration = 0; position = 0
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
            if !upcoming.isEmpty {
                do { try load(upcoming, at: 0, paused: false) }
                catch { control("stop", 0); failure = error.localizedDescription }
            } else {
                control("pause", 0)
                ended += 1
            }
        }
        return ["musicKitTrack": current, "playing": started != nil, "requested": started != nil,
            "buffering": false, "seekable": duration > 0, "position": min(time, duration),
            "duration": duration, "ended": ended, "error": failure, "audioVariant": "Mock"]
    }
}
#endif
