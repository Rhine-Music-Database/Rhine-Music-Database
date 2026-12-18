import Foundation

@main
struct MusicKitChecks {
    static func main() throws {
        let track: Object = [
            "id": "i.pr1", "type": "library-songs",
            "attributes": [
                "name": "示例", "durationInMillis": 120000,
                "artwork": ["url": "https://example.org/{w}x{h}.jpg"],
                "playParams": ["catalogId": "123"],
            ] as Object,
        ]
        let song = Resources.item(track)!
        precondition(song.text("key") == "apple:song:123")
        precondition(song.text("libraryId") == "i.pr1")
        precondition(song.text("cover") == "https://example.org/1024x1024.jpg")
        precondition(song["duration"] as? Int == 120000)
        let local = Resources.item(["type": "library-songs", "id": "i.private", "attributes": ["name": "导入"]])!
        let path = try Resources.location("song", local.text("id"), catalog: "/v1/catalog/cn")
        precondition(path == "/v1/me/library/songs/i.private")
        let playlist = Resources.item([
            "type": "library-playlists", "id": "p.first",
            "attributes": ["canEdit": true, "playParams": ["catalogId": "pl.123"]] as Object,
        ])!
        precondition(playlist.text("id") == "library-p.first" && playlist.text("creatorID") == "apple")
        let page = try Resources.page(
            [
                "data": [track, ["type": "music-videos", "id": "7"]],
                "next": "/v1/me/library/songs?offset=2",
            ], offset: 12)
        precondition(page["more"] as? Bool == true && page["rawCount"] as? Int == 2)
        precondition((page["items"] as? [Object])?.count == 1 && page["total"] as? Int == 14)
        precondition(JSONSerialization.isValidJSONObject(page))
        for invalid in ["", ".", "..", "a/b", "1?ids=2", "%2F", "https://example.org"] {
            precondition((try? Resources.location("song", invalid, catalog: "/v1/catalog/cn")) == nil)
        }
        var state = PlaybackState()
        state.request(true)
        state.sample(playing: false, stopped: true, paused: false, position: 0, duration: 100)
        precondition(state.ended == 0)
        state.sample(playing: true, stopped: false, paused: false, position: 10, duration: 100)
        let old = state.generation
        state.reset()
        state.sample(playing: false, stopped: true, paused: false, position: 0, duration: 100)
        precondition(state.ended == 0 && state.generation != old && !state.requested)
        state.sample(playing: true, stopped: false, paused: false, position: 99.9, duration: 100)
        state.request(false)
        state.sample(playing: false, stopped: false, paused: true, position: 99.9, duration: 100)
        precondition(state.ended == 0)
        state.sample(playing: true, stopped: false, paused: false, position: 99.9, duration: 100)
        for _ in 0..<3 { state.sample(playing: false, stopped: true, paused: false, position: 0, duration: 100) }
        precondition(state.ended == 1 && !state.requested)
        // A native handoff is not a natural end. Never apply it twice, or
        // inherit the outgoing song's near-end position on an interruption.
        state.reset()
        state.sample(playing: true, stopped: false, paused: false, position: 99.9, duration: 100)
        let first = PlaybackState.Upcoming(entryID: "entry1", trackID: "123", duration: 80)
        let second = PlaybackState.Upcoming(entryID: "entry2", trackID: "456", duration: 60)
        state.stage(first)
        precondition(state.advance(to: nil) == nil)
        state.stage(second)
        precondition(state.advance(to: first.entryID) == nil)
        let adopted = state.advance(to: second.entryID)
        precondition(adopted?.trackID == "456" && adopted?.duration == 60)
        precondition(state.advance(to: second.entryID) == nil && state.requested)
        state.sample(playing: false, stopped: false, paused: true, position: 0, duration: 60)
        precondition(state.ended == 1)
        state.sample(playing: true, stopped: false, paused: false, position: 59.9, duration: 60)
        state.stage(first)
        state.stage(nil)
        precondition(state.advance(to: first.entryID) == nil)
        state.sample(playing: false, stopped: true, paused: false, position: 0, duration: 60)
        precondition(state.ended == 2)
        state.stage(second)
        state.reset()
        precondition(state.advance(to: second.entryID) == nil)
        print("MusicKit resource, queue handoff and playback state checks passed")
    }
}
