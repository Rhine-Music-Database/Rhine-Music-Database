import Foundation
@MainActor private let service: any MusicServiceProtocol = {
#if USE_MUSICKIT_MOCK
    return MockMusicKitService()
#else
    return LiveMusicKitService()
#endif
}()

@MainActor @_cdecl("rhineMusicObserve")
func observe(
    _ callback: (@convention(c) () -> Void)?,
    _ subscription: (@convention(c) () -> Void)?,
    _ library: (@convention(c) () -> Void)?
) {
#if !USE_MUSICKIT_MOCK && !USE_MUSICKIT_LOCAL
    (service as? LiveMusicKitService)?.subscriptionChanged = subscription.map { notify in { notify() } }
    (service as? LiveMusicKitService)?.libraryChanged = library.map { notify in { notify() } }
#endif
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
            var failure: Object = ["code": 400, "message": error.localizedDescription, "authExpired": expired]
            if let playback = error as? PlaybackFailure {
                failure["musicKitStage"] = playback.stage.rawValue
                failure["musicKitError"] = playback.code
            }
            deliver(failure, context, callback)
        }
    }
}

@MainActor @_cdecl("rhineMusicReset")
func reset() {
    for task in requests.values { task.cancel() }
#if !USE_MUSICKIT_LOCAL && !USE_MUSICKIT_MOCK
    Catalog.clearSongs()
    service.control("clearLyricMatches", 0)
    (service as? LiveMusicKitService)?.netease = NeteaseSong()
#endif
    service.control("stop", 0)
}

@MainActor @_cdecl("rhineMusicAuthorized")
func authorized() -> Bool { service.authorized }

@MainActor @_cdecl("rhineMusicQueue")
func updateQueue(_ json: UnsafePointer<CChar>, _ mode: UnsafePointer<CChar>) {
    let data = Data(String(cString: json).utf8)
    guard let tracks = try? JSONDecoder().decode([QueueTrack].self, from: data) else { return }
    service.setQueue(tracks, mode: String(cString: mode))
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

@MainActor private var importTask: Task<Void, Never>?
@MainActor private var importCallback: (@convention(c) (UnsafePointer<CChar>) -> Void)?
@MainActor private var importGeneration: UInt64 = 0

private func deliverImport(_ value: Object, _ callback: (@convention(c) (UnsafePointer<CChar>) -> Void)?) {
    guard let callback else {
        return
    }
    let data = try? JSONSerialization.data(withJSONObject: value)
    let json = data.map { String(decoding: $0, as: UTF8.self) } ?? "{}"
    json.withCString { callback($0) }
}

@MainActor @_cdecl("rhineMusicCancelImport")
func cancelImport() {
    importGeneration &+= 1
    importTask?.cancel()
    importTask = nil
}

@MainActor @_cdecl("rhineMusicStartImport")
func startImport(
    _ input: UnsafePointer<CChar>,
    _ callback: (@convention(c) (UnsafePointer<CChar>) -> Void)?
) {
    importGeneration &+= 1
    let generation = importGeneration
    importTask?.cancel()
    importCallback = callback
    let data = Data(String(cString: input).utf8)
    let options = (try? JSONSerialization.jsonObject(with: data)) as? Object ?? [:]

#if !USE_MUSICKIT_MOCK && !USE_MUSICKIT_LOCAL
    let shareText = options.text("shareText")
    let targetKind = options.text("target")
    let normalizedTarget = targetKind == "favorites" ? "favorites" : "newPlaylist"
    let customName = options.text("playlistName").trimmingCharacters(in: .whitespacesAndNewlines)

    importTask = Task { @MainActor in
        defer { importTask = nil }
        var finished = false
        guard service.authorized else {
            finished = true
            deliverImport(["phase": "failed", "target": normalizedTarget, "message": "请先授权访问 Apple Music。"], importCallback)
            return
        }
        deliverImport([
            "phase": "parsing",
            "target": normalizedTarget,
            "stage": "正在解析歌单链接…",
            "completed": 0,
            "total": 0,
            "currentTitle": "",
            "matchedCount": 0,
            "unmatchedCount": 0,
            "duplicateCount": 0,
        ], importCallback)

        do {
            let parsed = try await PlaylistOutParser.fetchPlaylist(from: shareText)
            try Task.checkCancellation()

            let target: ImportTarget
            if normalizedTarget == "favorites" {
                target = .favorites
            } else {
                let finalName = customName.isEmpty ? parsed.name : customName
                target = .newPlaylist(
                    name: finalName,
                    description: "由外部歌单分享链接导入（PlaylistOut）"
                )
            }

            let addFavoriteToLibrary = options["addFavoriteToLibrary"] as? Bool ?? false
            let addPlaylistToLibrary = options["addPlaylistToLibrary"] as? Bool ?? false
            let backend = AppleMusicImportBackend(
                addFavoriteSongsToLibrary: addFavoriteToLibrary,
                addPlaylistSongsToLibrary: addPlaylistToLibrary
            )
            let result = try await PlaylistImporter.run(
                playlist: parsed,
                target: target,
                backend: backend
            ) { update in
                Task { @MainActor in
                    guard importGeneration == generation && !finished else {
                        return
                    }
                    deliverImport([
                        "phase": "running",
                        "target": normalizedTarget,
                        "stage": update.stage.rawValue,
                        "completed": update.completed,
                        "total": update.total,
                        "currentTitle": update.currentTitle,
                        "matchedCount": update.matchedCount,
                        "unmatchedCount": update.unmatchedCount,
                        "duplicateCount": update.duplicateCount,
                        "playlistName": parsed.name,
                        "platform": parsed.platform,
                    ], importCallback)
                }
            }

            let unmatchedRows: [Object] = result.unmatched.map { entry in
                [
                    "title": entry.track.title,
                    "artist": entry.track.artists.joined(separator: " / "),
                    "reason": entry.reason.rawValue,
                ]
            }
            let failedRows: [Object] = result.failedWrites.map { entry in
                [
                    "title": entry.candidate.title,
                    "artist": entry.candidate.artistName,
                    "message": entry.message,
                ]
            }

            finished = true
            guard importGeneration == generation else {
                return
            }
            deliverImport([
                "phase": "completed",
                "playlistName": result.playlistName,
                "targetPlaylistName": normalizedTarget == "favorites" ? "喜爱歌曲" : (customName.isEmpty ? parsed.name : customName),
                "createdPlaylistID": result.createdPlaylistID ?? "",
                "platform": parsed.platform,
                "target": normalizedTarget,
                "isTruncated": result.isTruncated,
                "declaredTrackCount": result.declaredTrackCount ?? result.sourceTrackCount,
                "sourceTrackCount": result.sourceTrackCount,
                "writtenCount": result.writtenCount,
                "skippedDuplicates": result.totalSkippedDuplicates,
                "unmatched": unmatchedRows,
                "failedWrites": failedRows,
            ], importCallback)

            if result.writtenCount > 0 {
                (service as? LiveMusicKitService)?.libraryChanged?()
            }
        } catch is CancellationError {
            finished = true
            guard importGeneration == generation else {
                return
            }
            deliverImport(["phase": "cancelled", "target": normalizedTarget, "message": "已取消导入。"], importCallback)
        } catch {
            finished = true
            guard importGeneration == generation else {
                return
            }
            deliverImport(["phase": "failed", "target": normalizedTarget, "message": error.localizedDescription], importCallback)
        }
    }
#else
    _ = generation
    _ = options
    deliverImport(["phase": "failed", "message": "当前模式不支持导入。"], importCallback)
#endif
}
