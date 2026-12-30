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
    private var variantLookup: Task<Void, Never>?
    private var trackID = ""
    private var fallbackAudioVariant = ""
    var onStateChanged: (() -> Void)?

    private static func label(for variant: MusicKit.AudioVariant?) -> String {
        switch variant {
        case .highResolutionLossless: return "高解析度无损"
        case .lossless: return "无损"
        case .dolbyAtmos: return "杜比全景声"
        case .dolbyAudio: return "杜比音频"
        case .spatialAudio: return "空间音频"
        case .lossyStereo: return "立体声"
        default: return ""
        }
    }

    private static func highestVariant(from variants: [MusicKit.AudioVariant]?) -> String {
        guard let variants, !variants.isEmpty else { return "" }
        let priority: [MusicKit.AudioVariant] = [
            .highResolutionLossless,
            .lossless,
            .dolbyAtmos,
            .dolbyAudio,
            .spatialAudio,
            .lossyStereo,
        ]
        for candidate in priority where variants.contains(candidate) {
            return label(for: candidate)
        }
        return ""
    }

    private static func highestVariant(fromRaw raw: [String]?) -> String {
        guard let raw, !raw.isEmpty else { return "" }
        let priority: [(String, String)] = [
            ("hi-res-lossless", "高解析度无损"),
            ("lossless", "无损"),
            ("dolby-atmos", "杜比全景声"),
            ("dolby-audio", "杜比音频"),
            ("spatial-audio", "空间音频"),
            ("lossy-stereo", "立体声"),
        ]
        for (key, name) in priority where raw.contains(key) {
            return name
        }
        return ""
    }

    private func refreshFallbackAudioVariant(for track: Object?, song: Song?) {
        variantLookup?.cancel()
        variantLookup = nil
        let songVariant = Self.highestVariant(from: song?.audioVariants)
        let rawVariant = Self.highestVariant(fromRaw: track?["audioVariants"] as? [String])
        fallbackAudioVariant = songVariant.isEmpty ? rawVariant : songVariant
#if os(macOS) && !USE_MUSICKIT_LOCAL
        guard fallbackAudioVariant.isEmpty else { return }
        let candidates = [
            track?.text("catalogId") ?? "",
            track?.text("id") ?? "",
            song?.id.rawValue ?? "",
            trackID,
        ]
        // 仅接受纯数字目录 ID，避免将纯资料库曲目的 i.xxx 误作目录 ID 请求导致 404。
        guard let catalogID = candidates.first(where: {
            !$0.isEmpty && $0.count <= 20 && $0.allSatisfy { $0.isASCII && $0.isNumber }
        }) else {
            return
        }
        let generation = progress.generation
        let activeTrack = trackID
        variantLookup = Task {
            let variants = await Catalog.fetchAudioVariants(catalogID)
            guard !Task.isCancelled, generation == progress.generation, trackID == activeTrack else {
                return
            }
            let resolved = Self.highestVariant(fromRaw: variants)
            if !resolved.isEmpty && fallbackAudioVariant != resolved {
                fallbackAudioVariant = resolved
                onStateChanged?()
            }
        }
#endif
    }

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
                guard try await Catalog.canPlayCatalog() else {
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
        // 切歌时不先清空系统队列，避免触发 mediaplaybackd 拆队/重建竞态导致 code=6。
        resetSession(stopPlayer: false)
        active = true
        let token = progress.generation
        progress.request(!paused)
        preparing = true
        let job = Task {
            guard MusicAuthorization.currentStatus == .authorized else { throw MusicFailure.authorization }
            var activeSong = try await resolve(track)
            try Task.checkCancellation()
            guard activeSong.playParameters != nil else {
                throw PlaybackFailure(stage: .parameters, cause: MusicFailure.message("此歌曲没有可用的播放参数。"))
            }
            duration = activeSong.duration ?? (track["duration"] as? Double ?? 0) / 1000
            trackID = track.text("id")
#if os(iOS)
            // iOS 必须在设置队列之前指定过渡方式。
            player.transition = crossfade ? .crossfade : .none
#endif
            let mode = track.text("queueMode")
            let isSingle = (track["queueSize"] as? Int ?? 1) <= 1
            @MainActor func installActive(_ song: Song) {
                refreshFallbackAudioVariant(for: track, song: song)
                let entry = Entry(song)
                let selected: MappedEntry = (
                    entry,
                    PlaybackState.Upcoming(
                        entryID: entry.id,
                        trackID: trackID,
                        duration: duration,
                        songID: song.id.rawValue
                    )
                )
                install([selected], current: entry)
                applyRepeat(mode, complete: isSingle)
                player.state.shuffleMode = MusicPlayer.ShuffleMode.off
            }
            try Task.checkCancellation()
            installActive(activeSong)
            try await PlaybackFailure.prepareWithRetry(
                track: track,
                sleep: { delayMs in
                    try await Task.sleep(nanoseconds: UInt64(delayMs) * 1_000_000)
                },
                prepare: {
                    try await player.prepareToPlay()
                },
                applyStep: { step in
                    switch step {
                    case .reinstallCurrent:
                        installActive(activeSong)
                    case .refreshCatalog(_, let preferNativeCatalog):
#if !USE_MUSICKIT_LOCAL
                        Catalog.evictSongs(for: track)
                        let refreshed = preferNativeCatalog
                            ? try await Catalog.fetchNativeSong(trackID)
                            : try await Catalog.fetchSong(trackID)
                        try Task.checkCancellation()
                        activeSong = refreshed
                        duration = refreshed.duration ?? duration
                        installActive(activeSong)
#else
                        installActive(activeSong)
#endif
                    case .refreshLibrary:
#if !USE_MUSICKIT_LOCAL
                        Catalog.evictSongs(for: track)
#endif
                        let refreshed = try await resolve(track)
                        try Task.checkCancellation()
                        activeSong = refreshed
                        duration = refreshed.duration ?? duration
                        installActive(activeSong)
                    }
                }
            )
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

    private var queuedUpdate: (tracks: [QueueTrack], mode: String)?
    private typealias Entry = MusicPlayer.Queue.Entry

    private var installed: [PlaybackState.Upcoming] = []
    private var lastEntryID: String?
    private var hasRetainedHistory = false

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
        refreshFallbackAudioVariant(for: nil, song: song)
    }

    private typealias MappedEntry = (entry: Entry, track: PlaybackState.Upcoming)

    private func makeTailEntries(_ tracks: [QueueTrack]) async -> [MappedEntry] {
        var result = [MappedEntry]()
        guard !Task.isCancelled else { return result }
#if !USE_MUSICKIT_LOCAL
        let songs = await Catalog.queueSongs(tracks)
#endif
        for track in tracks {
            guard !Task.isCancelled else { return [] }
#if USE_MUSICKIT_LOCAL
            guard let song = try? await LocalLibrary.song(track.resourceID),
                song.playParameters != nil else { break }
#else
            // 解析失败时只使用连续前缀，让 Qt 在队尾按原顺序重试，避免跳歌。
            guard let song = songs[track.id] else { break }
#endif
            let entry = Entry(song)
            result.append((entry, .init(entryID: entry.id, trackID: track.id,
                                        duration: song.duration ?? 0, songID: song.id.rawValue)))
        }
        return result
    }

    private func install(_ items: [MappedEntry], current: Entry) {
        installed = items.map { $0.track }
        hasRetainedHistory = false
        lastEntryID = nil
        progress.install(installed, current: current.id)
        player.queue = ApplicationMusicPlayer.Queue(items.map { $0.entry }, startingAt: current)
    }

    private func applyRepeat(_ mode: String, complete: Bool) {
        player.state.repeatMode = mode == "one" ? .one :
            (mode == "off" || !complete || hasRetainedHistory ? MusicPlayer.RepeatMode.none : .all)
    }

    func setQueue(_ tracks: [QueueTrack], mode: String) {
        guard active else { return }
        queuedUpdate = (tracks, mode)
        syncQueueIfReady()
    }

    private var stableEntry: Entry? {
        guard !preparing, let current = player.queue.currentEntry, !current.isTransient,
            player.queue.entries.last?.isTransient == false else { return nil }
        return current
    }

    // insert 返回时系统可能仍在解析上一批。此时继续写入会被 MusicKit 改成头插。
    // 等待下一次状态通知或 Qt 心跳再检查，期间只保留最新的队列意图。
    private func syncQueueIfReady() {
        guard let update = queuedUpdate, lookup == nil, stableEntry != nil else { return }
        syncEntry()
        queuedUpdate = nil
        guard let index = progress.currentIndex, update.tracks.contains(where: { $0.id == trackID }) else {
            return
        }
        let generation = progress.generation
        let originalID = trackID
        let mode = update.mode
        let wrap = mode == "all" || mode == "shuffle"
        let ordered = QueueTrack.upcoming(update.tracks, from: installed.first?.trackID ?? originalID,
                                          wrap: wrap, currentIndex: index)
        let tail = QueueTrack.appendableTail(ordered, installed: installed.map { $0.trackID }, currentIndex: index)
        let replacement = tail == nil
        let target = replacement ? QueueTrack.upcoming(update.tracks, from: originalID, wrap: wrap) : ordered
        guard !target.isEmpty else { return }
        let batch = tail ?? Array(target.dropFirst().prefix(QueueTrack.lookahead))
        if !replacement {
            // 补页或移除历史歌曲也可能改变行号，即便无需写入新条目。
            progress.mapQueueRows(target)
        }
        applyRepeat(mode, complete: !replacement && installed.count == target.count)
        if !replacement && batch.isEmpty { return }
        lookup = Task {
            defer {
                if generation == progress.generation {
                    lookup = nil
                }
            }
            let entries = await makeTailEntries(batch)
            guard !Task.isCancelled, generation == progress.generation, queuedUpdate == nil else { return }
            syncEntry()
            guard trackID == originalID, progress.currentIndex == index else { return }
            guard let activeEntry = stableEntry else {
                queuedUpdate = update
                return
            }
            if !replacement {
                guard !entries.isEmpty else { return }
                do {
                    try await player.queue.insert(entries.map { $0.entry }, position: .tail)
                } catch {
                    if !Task.isCancelled { NSLog("MusicKit queue append failed (%ld)", (error as NSError).code) }
                    return
                }
                guard !Task.isCancelled, generation == progress.generation else { return }
                let appended = entries.map { $0.track }
                installed.append(contentsOf: appended)
                progress.append(appended)
                progress.mapQueueRows(target)
                syncEntry()
                applyRepeat(mode, complete: installed.count == target.count)
                return
            }
            if !replaceUpcoming(after: activeEntry, entries: entries, current: installed[index]) {
                queuedUpdate = update
                return
            }
            progress.mapQueueRows(target)
            applyRepeat(mode, complete: installed.count == target.count)
        }
    }

    private func replaceUpcoming(after activeEntry: Entry, entries: [MappedEntry],
                                 current: PlaybackState.Upcoming) -> Bool {
        let queue = player.queue
        let nativeEntries = queue.entries
        guard let index = nativeEntries.firstIndex(where: { $0.id == activeEntry.id }) else { return false }
        let upcoming = nativeEntries.index(after: index)..<nativeEntries.endIndex
        // 保留已播放和正在播放的系统条目，仅修改待播部分。系统循环不能回到保留的旧顺序。
        hasRetainedHistory = index != nativeEntries.startIndex
        installed = progress.replaceUpcoming(current: current, entryID: activeEntry.id, tail: entries.map { $0.track })
        lastEntryID = activeEntry.id
        if !upcoming.isEmpty || !entries.isEmpty {
            queue.entries.replaceSubrange(upcoming, with: entries.map { $0.entry })
        }
        return true
    }

    private func resetSession(stopPlayer: Bool) {
        lookup?.cancel()
        lookup = nil
        variantLookup?.cancel()
        variantLookup = nil
        queuedUpdate = nil
        trackID = ""
        fallbackAudioVariant = ""
        lastStatus = nil
        installed = []
        lastEntryID = nil
        progress.reset()
        pending?.cancel()
        pending = nil
        preparing = false
        duration = 0
        failure = ""
        if stopPlayer && active {
            player.stop()
            player.queue = []
            active = false
        }
    }

    private func stop() {
        resetSession(stopPlayer: true)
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
                position: position, duration: duration, hasEntry: status != .stopped || player.queue.currentEntry != nil)
            if status == .playing || status == .paused {
                syncQueueIfReady()
            }
        }
        var result: Object = [
            "musicKitTrack": trackID, "musicKitAdvance": progress.advances,
            "musicKitQueueIndex": progress.currentQueueRow ?? -1,
            "requested": requested, "playing": status == .playing,
            "buffering": preparing || status == .interrupted,
            "seekable": !preparing && duration > 0, "ended": progress.ended,
            "position": Int(position * 1000),
            "duration": Int(duration * 1000),
            "error": progress.lostQueue ? "Apple Music 播放服务中断，请重新播放。" : failure,
            "recoverable": false,
        ]
        let liveVariant = Self.label(for: player.state.audioVariant)
        // macOS 的 MusicPlayer.State.audioVariant 恒为 nil，回退显示曲目目录支持的最高音质档位。
        result["audioVariant"] = liveVariant.isEmpty ? fallbackAudioVariant : liveVariant
        return result
    }
}
