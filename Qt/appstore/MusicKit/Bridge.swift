import Foundation
import MusicKit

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
            let value: Any
            if op == "playback" {
                guard args.count == 4, let track = args.first as? Object, track.text("provider") == "apple",
                    track.text("kind") == "song"
                else { throw MusicFailure.invalid }
                try await Playback.shared.load(
                    track, position: args[1] as? Double ?? 0,
                    paused: args[2] as? Bool ?? false, crossfade: args[3] as? Bool ?? false)
                value = ["qualityId": "system"]
            } else if op == "lyrics", let track = args.first as? Object {
                value = try await LyricSources.load(track)
            } else if op == "translateLyrics", let lines = args.first as? [Object] {
                value = await LyricTranslation.translate(lines)
            } else {
                value = try await Catalog.perform(op, args)
            }
            try Task.checkCancellation()
            deliver(["code": 200, "value": value], context, callback)
        } catch {
            let expired = MusicAuthorization.currentStatus != .authorized
            deliver(
                ["code": 400, "message": error.localizedDescription, "authExpired": expired], context, callback)
        }
    }
}

@MainActor @_cdecl("rhineMusicReset")
func reset() {
    for task in requests.values { task.cancel() }
    Playback.shared.control("stop", 0)
}

@MainActor @_cdecl("rhineMusicAuthorized")
func authorized() -> Bool { MusicAuthorization.currentStatus == .authorized }

@MainActor @_cdecl("rhineMusicUpcoming")
func upcoming(_ id: UnsafePointer<CChar>) {
    Playback.shared.setUpcoming(String(cString: id))
}

@MainActor @_cdecl("rhineMusicControl")
func control(_ action: UnsafePointer<CChar>, _ value: Double) {
    let command = String(cString: action)
    if command == "stop" {
        if let id = playbackRequest { requests[id]?.cancel() }
        if let id = lyricRequest { requests[id]?.cancel() }
    }
    Playback.shared.control(command, value)
}

@MainActor @_cdecl("rhineMusicState")
func state(_ context: UnsafeMutableRawPointer, _ callback: Reply) {
    deliver(Playback.shared.state(), context, callback)
}
