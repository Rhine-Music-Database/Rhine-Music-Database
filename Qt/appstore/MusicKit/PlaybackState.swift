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
        upcoming = nil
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
    private(set) var upcoming: Upcoming?

    mutating func stage(_ entry: Upcoming?) {
        upcoming = entry
    }

    mutating func advance(to entryID: String?) -> Upcoming? {
        guard let next = upcoming, next.entryID == entryID else { return nil }
        upcoming = nil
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
