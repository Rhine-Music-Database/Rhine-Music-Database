import Foundation
import MusicKit

// Qt owns playlist order. MusicKit owns the active entry and transport.
@MainActor
final class Playback {
    static let shared = Playback()
    private lazy var player = ApplicationMusicPlayer.shared
    private var active = false
    private var progress = PlaybackState()
    private var pending: Task<Void, Error>?
    private var requested: Bool { progress.requested }
    private var preparing = false
    private var duration = 0.0
    private var failure = ""
    private var lastStatus: MusicKit.MusicPlayer.PlaybackStatus?

    private var lookup: Task<Void, Never>?
    private var trackID = ""

    private func resolve(_ track: Object) async throws -> Song {
        for id in try Resources.playbackIDs(track) {
            try Task.checkCancellation()
            if id.hasPrefix("library-") {
#if !USE_MUSICKIT_LOCAL
                if let song = Catalog.cachedSong(id) { return song }
#endif
                do {
                    if let song = try? await LocalLibrary.song(id), song.playParameters != nil { return song }
                    try Task.checkCancellation()
#if USE_MUSICKIT_LOCAL
                    throw MusicFailure.message("本机资料库没有可用的播放参数。")
#else
                    return try await Catalog.fetchSong(id)
#endif
                } catch {
                    try Task.checkCancellation()
                    if track.text("id").hasPrefix("library-") {
                        throw PlaybackFailure(stage: .library, cause: error)
                    }
                    continue
                }
            }
#if !USE_MUSICKIT_LOCAL
            do {
                guard try await MusicSubscription.current.canPlayCatalogContent else {
                    throw MusicFailure.message("完整播放需要有效的 Apple Music 订阅。")
                }
            } catch { throw PlaybackFailure(stage: .subscription, cause: error) }
            try Task.checkCancellation()
            if let song = Catalog.cachedSong(id) { return song }
            do { return try await Catalog.fetchSong(id) }
            catch { throw PlaybackFailure(stage: .catalog, cause: error) }
#endif
        }
        throw MusicFailure.invalid
    }

    func load(_ track: Object, position: Double, paused: Bool, crossfade: Bool) async throws {
        stop()
        active = true
        let token = progress.generation
        progress.request(!paused)
        preparing = true
        let job = Task {
            guard MusicAuthorization.currentStatus == .authorized else { throw MusicFailure.authorization }
            let song = try await resolve(track)
            try Task.checkCancellation()
            guard song.playParameters != nil else {
                throw PlaybackFailure(stage: .parameters, cause: MusicFailure.message("此歌曲没有可用的播放参数。"))
            }
            duration = song.duration ?? (track["duration"] as? Double ?? 0) / 1000
            trackID = track.text("id")
            // Apple requires the transition to be set before assigning the queue.
            player.transition = crossfade ? .crossfade : .none
            let tracks = (track["queue"] as? [Object] ?? []).map {
                QueueTrack(id: $0.text("id"), libraryId: $0["libraryId"] as? String)
            }
            let first = Entry(song)
            let mode = track.text("queueMode")
            let initial = QueueTrack.initial(tracks, current: trackID)
            let items = await makeEntries(initial, current: first, id: trackID,
                                          songID: song.id.rawValue, length: duration)
            try Task.checkCancellation()
            install(items, current: first)
            desired = initial
            queueMode = mode
            applyRepeat(mode, complete: items.count == tracks.count)
            player.state.shuffleMode = MusicPlayer.ShuffleMode.off
            do { try await player.prepareToPlay() }
            catch {
                try Task.checkCancellation()
#if !USE_MUSICKIT_LOCAL
                // Retry once with the same song's catalog resource. Keep the
                // library identity in Qt and never retry a superseded load.
                guard PlaybackFailure.canRetryCatalog(error, track: track),
                    let index = items.firstIndex(where: { $0.track.trackID == trackID })
                else { throw PlaybackFailure(stage: .prepare, cause: error) }
                do {
                    let catalogSong = try await Catalog.fetchSong(trackID)
                    try Task.checkCancellation()
                    let replacement = Entry(catalogSong)
                    duration = catalogSong.duration ?? duration
                    var retry = items
                    retry[index] = (replacement, .init(entryID: replacement.id, trackID: trackID,
                                                       duration: duration, songID: catalogSong.id.rawValue))
                    install(retry, current: replacement)
                    try await player.prepareToPlay()
                } catch {
                    throw PlaybackFailure(stage: .prepare, cause: error)
                }
#else
                throw PlaybackFailure(stage: .prepare, cause: error)
#endif
            }
            try Task.checkCancellation()
            if position > 0 { player.playbackTime = position / 1000 }
            if requested {
                do { try await player.play() }
                catch { throw PlaybackFailure(stage: .play, cause: error) }
                try Task.checkCancellation()
                if !requested { player.pause() }
            }
        }
        pending = job
        defer {
            if token == progress.generation {
                preparing = false
                pending = nil
            }
        }
        do { try await job.value } catch {
            if token == progress.generation {
                player.stop()
                progress.request(false)
                duration = 0
            }
            throw error
        }
        guard token == progress.generation else { throw CancellationError() }
    }

    private var desired: [QueueTrack] = []
    private var queueMode = ""
    private typealias Entry = MusicPlayer.Queue.Entry

    private var installed: [PlaybackState.Upcoming] = []
    private var lastEntryID: String?

    private func syncEntry() {
        guard let currentEntry = player.queue.currentEntry, currentEntry.id != lastEntryID else { return }
        // MusicKit may trim entries or assign fresh entry IDs when it prepares the queue.
        let song: Song?
        if case .song(let item) = currentEntry.item {
            song = item
        } else {
            song = nil
        }
        guard let matched = progress.resolve(currentEntryID: currentEntry.id,
                                             entryIDs: player.queue.entries.map { $0.id },
                                             currentSongID: song?.id.rawValue) else { return }
        lastEntryID = currentEntry.id
        guard let next = progress.advance(to: matched.entryID) else { return }
        trackID = next.trackID
        duration = next.duration > 0 ? next.duration : (song?.duration ?? 0)
    }

    private typealias MappedEntry = (entry: Entry, track: PlaybackState.Upcoming)

    private func makeEntries(_ tracks: [QueueTrack], current: Entry, id: String, songID: String,
                             length: Double) async -> [MappedEntry] {
        let selected = (current, PlaybackState.Upcoming(entryID: current.id, trackID: id,
                                                        duration: length, songID: songID))
        guard tracks.contains(where: { $0.id == id }) else { return [selected] }
        var result = [MappedEntry]()
        for offset in stride(from: 0, to: tracks.count, by: 50) {
            guard !Task.isCancelled else { return [] }
            let batch = tracks.dropFirst(offset).prefix(50)
#if !USE_MUSICKIT_LOCAL
            let songs = await Catalog.queueSongs(batch.filter { $0.id != id })
#endif
            for track in batch {
                if track.id == id {
                    result.append(selected)
                    continue
                }
#if USE_MUSICKIT_LOCAL
                guard !Task.isCancelled, let song = try? await LocalLibrary.song(track.resourceID),
                    song.playParameters != nil else { continue }
#else
                guard let song = songs[track.id] else { continue }
#endif
                let entry = Entry(song)
                result.append((entry, .init(entryID: entry.id, trackID: track.id,
                                            duration: song.duration ?? 0, songID: song.id.rawValue)))
            }
        }
        return result
    }

    private func install(_ items: [MappedEntry], current: Entry) {
        installed = items.map { $0.track }
        lastEntryID = nil
        progress.install(installed, current: current.id)
        player.queue = ApplicationMusicPlayer.Queue(items.map { $0.entry }, startingAt: current)
    }

    private func applyRepeat(_ mode: String, complete: Bool) {
        player.state.repeatMode = mode == "one" ? .one :
            (mode == "off" || !complete ? MusicPlayer.RepeatMode.none : .all)
    }

    var queueChanged: (() -> Void)?

    func setQueue(_ tracks: [QueueTrack], mode: String) {
        guard active, !preparing, tracks != desired || mode != queueMode,
            let current = player.queue.currentEntry else { return }
        syncEntry()
        guard tracks.contains(where: { $0.id == trackID }) else { return }
        if tracks == desired {
            queueMode = mode
            applyRepeat(mode, complete: player.queue.entries.count == tracks.count)
            return
        }
        lookup?.cancel()
        desired = tracks
        queueMode = mode
        let generation = progress.generation
        let originalID = trackID
        let length = duration
        let currentSongID: String
        if case .song(let item) = current.item {
            currentSongID = item.id.rawValue
        } else {
            currentSongID = originalID
        }
        lookup = Task {
            let items = await makeEntries(tracks, current: current, id: originalID,
                                          songID: currentSongID, length: length)
            guard !Task.isCancelled, generation == progress.generation,
                player.queue.currentEntry != nil else { return }
            syncEntry()
            guard let selected = items.first(where: { $0.track.trackID == trackID }) else { return }
            let previous = player.queue.entries
            // Never replace a running queue to extend the same ordered prefix.
            if previous.count == installed.count,
                items.map({ $0.track.trackID }).starts(with: installed.map({ $0.trackID })) {
                let tail = items.dropFirst(installed.count)
                if !tail.isEmpty {
                    do {
                        try await player.queue.insert(tail.map { $0.entry }, position: .tail)
                    } catch {
                        if !Task.isCancelled { NSLog("MusicKit queue append failed (%ld)", (error as NSError).code) }
                        return
                    }
                    guard !Task.isCancelled, generation == progress.generation else { return }
                    let appended = tail.map { $0.track }
                    installed.append(contentsOf: appended)
                    progress.append(appended)
                    syncEntry()
                }
                applyRepeat(queueMode, complete: installed.count == tracks.count)
                return
            }
            // Range replacement before the current item can clear iOS playback.
            // Select the active occurrence explicitly and preserve its position.
            let time = player.playbackTime
            let playing = requested || player.state.playbackStatus == .playing
            progress.request(playing)
            preparing = true
            defer { if generation == progress.generation { preparing = false; queueChanged?() } }
            install(items, current: selected.entry)
            queueChanged?()
            applyRepeat(queueMode, complete: items.count == tracks.count)
            do {
                try await player.prepareToPlay()
                try Task.checkCancellation()
                if time.isFinite && time > 0 { player.playbackTime = time }
                if requested { try await player.play() }
                try Task.checkCancellation()
                if !requested { player.pause() }
            } catch {
                if !Task.isCancelled { failure = error.localizedDescription; progress.request(false) }
            }
        }
    }

    private func stop() {
        lookup?.cancel()
        lookup = nil
        desired = []
        queueMode = ""
        trackID = ""
        lastStatus = nil
        installed = []
        lastEntryID = nil
        progress.reset()
        pending?.cancel()
        pending = nil
        preparing = false
        duration = 0
        failure = ""
        if active {
            player.stop()
            player.queue = []
            active = false
        }
    }

    func control(_ action: String, _ value: Double) {
        guard active else { return }
        switch action {
        case "stop": stop()
        case "pause", "manual-pause":
            NSLog("MusicKit pause preparing=%d", preparing)
            progress.request(false)
            player.pause()
        case "resume", "manual-resume":
            NSLog("MusicKit resume requested=%d preparing=%d duration=%.2f", requested, preparing, duration)
            guard !requested, preparing || duration > 0 else { return }
            progress.request(true)
            if preparing { return }
            let token = progress.generation
            preparing = true
            pending = Task {
                defer {
                    if progress.generation == token {
                        preparing = false
                        pending = nil
                    }
                }
                do {
                    try await player.play()
                    guard progress.generation == token else { return }
                    if !requested { player.pause() }
                } catch {
                    guard progress.generation == token else { return }
                    failure = error.localizedDescription
                    progress.request(false)
                }
            }
        case "seek":
            if value.isFinite && duration > 0 { player.playbackTime = min(duration, max(0, value / 1000)) }
        default: break
        }
    }

    func state() -> Object {
        guard active else {
            return [
                "playing": false, "requested": false, "buffering": false, "seekable": false,
                "ended": progress.ended, "position": 0, "duration": 0, "error": "", "audioVariant": "",
            ]
        }
        syncEntry()
        let status = player.state.playbackStatus
        let time = player.playbackTime
        let position = time.isFinite ? max(0, time) : 0
        if !preparing {
            if status != lastStatus {
                NSLog("MusicKit status=%@ requested=%d position=%.2f hasEntry=%d",
                      String(describing: status), requested, position, player.queue.currentEntry != nil)
                lastStatus = status
            }
            progress.sample(
                playing: status == .playing, stopped: status == .stopped, paused: status == .paused,
                position: position, duration: duration)
        }
        var result: Object = [
            "musicKitTrack": trackID, "requested": requested, "playing": status == .playing,
            "buffering": preparing || status == .interrupted,
            "seekable": !preparing && duration > 0, "ended": progress.ended,
            "position": Int(position * 1000),
            "duration": Int(duration * 1000), "error": failure, "recoverable": false,
        ]
        switch player.state.audioVariant {
        case .lossless: result["audioVariant"] = "无损"
        case .highResolutionLossless: result["audioVariant"] = "高解析度无损"
        case .dolbyAtmos: result["audioVariant"] = "杜比全景声"
        case .dolbyAudio: result["audioVariant"] = "杜比音频"
        case .lossyStereo: result["audioVariant"] = "立体声"
        case .spatialAudio: result["audioVariant"] = "空间音频"
        default: result["audioVariant"] = ""
        }
        return result
    }
}
