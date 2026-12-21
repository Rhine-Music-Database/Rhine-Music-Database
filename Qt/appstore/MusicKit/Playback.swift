import Foundation
import MusicKit

// Echo chooses the successor. MusicKit owns the overlap and advances the native
// queue. Keep only the current entry and one cancellable successor.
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
            player.queue = [song]
            player.state.repeatMode = MusicPlayer.RepeatMode.none
            player.state.shuffleMode = MusicPlayer.ShuffleMode.off
            do { try await player.prepareToPlay() }
            catch { throw PlaybackFailure(stage: .prepare, cause: error) }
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

    private func syncEntry() {
        guard let next = progress.advance(to: player.queue.currentEntry?.id) else { return }
        trackID = next.trackID
        duration = next.duration
        // Preserve the playing entry and its playback time, including the overlap.
        if player.queue.entries.count > 1, player.queue.entries.last?.id == next.entryID {
            player.queue.entries.removeFirst()
        }
    }

    func setUpcoming(_ id: String, libraryID: String) {
        lookup?.cancel()
        lookup = nil
        guard active else { return }
        syncEntry()
        if let staged = progress.upcoming {
            progress.stage(nil)
            player.queue.entries.removeAll { $0.id == staged.entryID }
        }
        guard !id.isEmpty, !preparing, id != trackID, player.transition != .none,
            let source = player.queue.currentEntry?.id else { return }
        let generation = progress.generation
        lookup = Task {
            do {
                let song = try await resolve(["id": id, "libraryId": libraryID])
                try Task.checkCancellation()
                guard generation == progress.generation, player.queue.currentEntry?.id == source,
                    song.playParameters != nil, MusicAuthorization.currentStatus == .authorized,
                    player.state.playbackStatus != .stopped else { return }
                let entry = MusicPlayer.Queue.Entry(song)
                progress.stage(.init(entryID: entry.id, trackID: id, duration: song.duration ?? 0))
                player.queue.entries.append(entry)
            } catch {
                // Leave the current song playing. Normal end handling retries the
                // successor as a foreground load and reports any playback error.
                if !Task.isCancelled { NSLog("MusicKit could not prepare the next song") }
            }
        }
    }

    private func stop() {
        lookup?.cancel()
        lookup = nil
        trackID = ""
        lastStatus = nil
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
