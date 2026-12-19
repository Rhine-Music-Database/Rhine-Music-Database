import Foundation
@MainActor private let service: any MusicServiceProtocol = {
#if USE_MUSICKIT_MOCK
    return MockMusicKitService()
#else
    return LiveMusicKitService()
#endif
}()

@MainActor @_cdecl("rhineMusicObserve")
func observe(_ callback: (@convention(c) () -> Void)?) {
    service.changed = callback.map { notify in { notify() } }
}

// All entry points originate on the Qt iOS GUI thread. Copy the input before
// returning to C++. The callback consumes its JSON buffer synchronously.
typealias Reply = @convention(c) (UnsafeMutableRawPointer, UnsafePointer<CChar>) -> Void

private func deliver(_ value: Object, _ context: UnsafeMutableRawPointer, _ callback: Reply) {
    let data = try? JSONSerialization.data(withJSONObject: value)
    let json = data.map { String(decoding: $0, as: UTF8.self) } ?? "{}"
    json.withCString { callback(context, $0) }
}

@MainActor private var lyricRequest: UUID?
@MainActor private var playbackRequest: UUID?
@MainActor private var requests = [UUID: Task<Void, Never>]()

@MainActor @_cdecl("rhineMusicRequest")
func request(_ input: UnsafePointer<CChar>, _ context: UnsafeMutableRawPointer, _ callback: @escaping Reply) {
    let data = Data(String(cString: input).utf8)
    let id = UUID()
    let message = (try? JSONSerialization.jsonObject(with: data)) as? Object ?? [:]
    let op = message.text("operation")
    if op == "playback" {
        if let previous = playbackRequest { requests[previous]?.cancel() }
        playbackRequest = id
    }
    if op == "lyrics" || op == "translateLyrics" {
        if let previous = lyricRequest { requests[previous]?.cancel() }
        lyricRequest = id
    }
    requests[id] = Task {
        defer {
            requests[id] = nil
            if lyricRequest == id { lyricRequest = nil }
            if playbackRequest == id { playbackRequest = nil }
        }
        do {
            try Task.checkCancellation()
            guard let args = message["args"] as? [Any] else { throw MusicFailure.invalid }
            let value = try await service.perform(op, args)
            try Task.checkCancellation()
            deliver(["code": 200, "value": value], context, callback)
        } catch {
            let expired = !service.authorized
            deliver(
                ["code": 400, "message": error.localizedDescription, "authExpired": expired], context, callback)
        }
    }
}

@MainActor @_cdecl("rhineMusicReset")
func reset() {
    for task in requests.values { task.cancel() }
    service.control("stop", 0)
}

@MainActor @_cdecl("rhineMusicAuthorized")
func authorized() -> Bool { service.authorized }

@MainActor @_cdecl("rhineMusicUpcoming")
func upcoming(_ id: UnsafePointer<CChar>) {
    service.setUpcoming(String(cString: id))
}

@MainActor @_cdecl("rhineMusicControl")
func control(_ action: UnsafePointer<CChar>, _ value: Double) {
    let command = String(cString: action)
    if command == "stop" {
        if let id = playbackRequest { requests[id]?.cancel() }
        if let id = lyricRequest { requests[id]?.cancel() }
    }
    service.control(command, value)
}

@MainActor @_cdecl("rhineMusicState")
func state(_ context: UnsafeMutableRawPointer, _ callback: Reply) {
    deliver(service.state(), context, callback)
}
