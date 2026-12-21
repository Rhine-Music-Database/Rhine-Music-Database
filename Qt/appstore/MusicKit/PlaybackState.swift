// The player can report stopped while preparing, on an interruption, or after
// explicit stop. Only advance the Rhine queue once after observed playback.
struct PlaybackState {
    private(set) var generation = 0
    private(set) var ended = 0
    private(set) var requested = false
    private var observedPlayback = false
    private var lastPosition = 0.0

    mutating func reset() {
        generation += 1
        entries.removeAll()
        currentEntry = nil
        observedPlayback = false
        requested = false
        lastPosition = 0
    }

    // Entry IDs identify a specific occurrence, even across repeat and queue edits.
    struct Upcoming {
        let entryID: String
        let trackID: String
        let duration: Double
    }
    private var entries: [String: Upcoming] = [:]
    private var currentEntry: String?

    mutating func install(_ queue: [Upcoming], current: String) {
        entries = Dictionary(queue.map { ($0.entryID, $0) }, uniquingKeysWith: { first, _ in first })
        currentEntry = current
    }

    mutating func append(_ tail: [Upcoming]) {
        for entry in tail { entries[entry.entryID] = entry }
    }

    mutating func advance(to entryID: String?) -> Upcoming? {
        guard let entryID, entryID != currentEntry, let next = entries[entryID] else { return nil }
        currentEntry = entryID
        observedPlayback = false
        lastPosition = 0
        return next
    }

    mutating func request(_ play: Bool) {
        requested = play
        if !play { observedPlayback = false }
    }

    mutating func sample(playing: Bool, stopped: Bool, paused: Bool, position: Double, duration: Double) {
        if playing {
            observedPlayback = true
            requested = true
            lastPosition = position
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
