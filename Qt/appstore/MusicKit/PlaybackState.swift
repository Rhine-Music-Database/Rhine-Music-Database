// The player can report stopped while preparing, on an interruption, or after
// explicit stop. Only advance the Rhine queue once after observed playback.
struct PlaybackState {
    private(set) var generation = 0
    private(set) var ended = 0
    // 只在系统播放器进入另一条队列记录时递增，重设队尾和单曲重播均不算换行。
    private(set) var advances = 0
    private(set) var requested = false
    private(set) var lostQueue = false
    private var observedPlayback = false
    private var lastPosition = 0.0

    mutating func reset() {
        generation += 1
        lostQueue = false
        entries.removeAll()
        order.removeAll()
        queueRows.removeAll()
        currentEntry = nil
        currentIndex = nil
        observedPlayback = false
        requested = false
        lastPosition = 0
    }

    // Entry IDs identify a specific occurrence, even across repeat and queue edits.
    struct Upcoming {
        let entryID: String
        let trackID: String
        let duration: Double
        let songID: String

        init(entryID: String, trackID: String, duration: Double, songID: String = "") {
            self.entryID = entryID
            self.trackID = trackID
            self.duration = duration
            self.songID = songID
        }
    }
    private var entries: [String: Upcoming] = [:]
    private var order: [Upcoming] = []
    private var queueRows: [Int] = []
    private var currentEntry: String?
    private(set) var currentIndex: Int?

    // 系统队列可从中段起播、循环回绕或替换待播段，位置不等于客户端行号。
    var currentQueueRow: Int? {
        guard let index = currentIndex, queueRows.indices.contains(index), queueRows[index] >= 0 else {
            return nil
        }
        return queueRows[index]
    }

    mutating func mapQueueRows(_ desired: [QueueTrack]) {
        queueRows = desired.prefix(order.count).map { $0.row ?? -1 }
    }

    mutating func install(_ queue: [Upcoming], current: String) {
        queueRows.removeAll()
        order = queue
        entries = Dictionary(queue.map { ($0.entryID, $0) }, uniquingKeysWith: { first, _ in first })
        currentEntry = current
        currentIndex = queue.firstIndex(where: { $0.entryID == current })
    }

    mutating func append(_ tail: [Upcoming]) {
        order.append(contentsOf: tail)
        for entry in tail { entries[entry.entryID] = entry }
    }

    mutating func replaceUpcoming(current: Upcoming, entryID: String, tail: [Upcoming]) -> [Upcoming] {
        let selected = Upcoming(entryID: entryID, trackID: current.trackID, duration: current.duration,
                                songID: current.songID)
        let queue = [selected] + tail
        // 重设队列索引时保留当前歌曲已播出的记录，供自然结束判断使用。
        install(queue, current: entryID)
        return queue
    }

    func resolve(currentEntryID: String?, entryIDs: [String], currentSongID: String?) -> Upcoming? {
        guard let currentEntryID else { return nil }
        // Tier 1: direct entry ID match works even if MusicKit trimmed the queue array.
        if let direct = entries[currentEntryID] {
            return direct
        }
        // Tier 2: positional match preserves exact occurrence when entry IDs are regenerated.
        if entryIDs.count == order.count, let index = entryIDs.firstIndex(of: currentEntryID) {
            return order[index]
        }
        // Tier 3: song ID fallback when counts differ and entry IDs changed.
        if let currentSongID, !currentSongID.isEmpty {
            let matches = { (upcoming: Upcoming) -> Bool in
                upcoming.songID == currentSongID || upcoming.trackID == currentSongID ||
                    upcoming.trackID == "library-" + currentSongID
            }
            if let currentIndex, currentIndex >= 0, currentIndex < order.count {
                if let after = order[(currentIndex + 1)...].first(where: matches) {
                    return after
                }
                if let wrapped = order[...currentIndex].first(where: matches) {
                    return wrapped
                }
            } else if let first = order.first(where: matches) {
                return first
            }
        }
        return nil
    }

    mutating func advance(to entryID: String?) -> Upcoming? {
        guard let entryID, entryID != currentEntry, let next = entries[entryID] else { return nil }
        currentEntry = entryID
        currentIndex = order.firstIndex(where: { $0.entryID == entryID })
        advances += 1
        observedPlayback = false
        lastPosition = 0
        return next
    }

    mutating func request(_ play: Bool) {
        requested = play
        if !play { observedPlayback = false }
    }

    // 系统播放服务中断时队列会消失且位置归零，不能把刚起播的歌曲当成自然播完。
    mutating func sample(playing: Bool, stopped: Bool, paused: Bool, position: Double, duration: Double,
                         hasEntry: Bool = true) {
        // Qt 在后台每秒采样一次，曲尾要容许最后一个心跳与实际结束之间的偏差。
        let nearEnd = duration > 0 && max(lastPosition, position) >= duration - 1.5
        if playing {
            lostQueue = false
            observedPlayback = true
            requested = true
            lastPosition = position
        } else if observedPlayback && requested && stopped && !hasEntry && !nearEnd {
            lostQueue = true
            request(false)
        } else if observedPlayback && requested
            && (stopped || (paused && duration > 0 && max(lastPosition, position) >= duration - 0.25))
        {
            ended += 1
            request(false)
        } else if paused || stopped {
            // Only sampled after preparation. A completed play() can leave the
            // player stopped without ever reaching playing. Allow another play.
            request(false)
        }
    }
}
