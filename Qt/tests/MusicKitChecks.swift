import Foundation

@main
struct MusicKitChecks {
    static func checkLyrics() async throws {
        let track: Object = ["provider": "apple", "kind": "song", "id": "library-i.private",
                             "catalogId": "123", "title": "Example + Song", "artist": "Example Band",
                             "duration": 180000, "album": "Album"]
        let xml = Data("""
            <tt xmlns:amll="urn:a" xmlns:ttm="urn:t" xmlns:itunes="urn:i"><head><metadata>
            <amll:meta key="appleMusicId" value="123"/>
            <translations><translation xml:lang="zh-Hans"><text for="L2">示例</text></translation></translations>
            </metadata></head><body><div><p begin="0:01.250" end="3.2" itunes:key="L1"><span begin="1.25" end="2">Test</span> <span begin="2" end="3">line</span><span ttm:role="x-bg">Background</span><span ttm:role="x-translation" xml:lang="zh-CN">测试</span></p>
            <p begin="0:00:04.123" itunes:key="L2">Sample</p></div></body></tt>
            """.utf8)
        let appID = "tbscLXHBp1yhs6r_OBTKFeu1dsk8mHD9Hr4fHjv6tO4"
        let endpoints = [
            "https://amlldb.bikonoo.com/am-lyrics/123.ttml",
            "https://amll.mirror.dimeta.top/api/db/am-lyrics/123.ttml",
            "https://amll-ttml-db.gbclstudio.cn/am-lyrics/123.ttml",
            "https://raw.githubusercontent.com/amll-dev/amll-ttml-db/main/am-lyrics/123.ttml",
        ]
        var calls = [URLRequest]()
        let exact = try await LyricSources.load(track) { request in
            calls.append(request)
            return xml
        }
        precondition(calls.compactMap { $0.url?.absoluteString } == [endpoints[0]])
        precondition(calls[0].value(forHTTPHeaderField: "Lrclib-App-Id") == nil)
        let lines = exact["lines"] as! [Object]
        precondition(exact.text("source") == "amll" && exact.text("timing") == "word")
        precondition(lines.count == 2 && lines[0].text("text") == "Test line")
        precondition(lines[0].text("translation") == "测试" && lines[1].text("translation") == "示例")
        precondition(lines[1]["startMs"] as? Int == 4123)
        let words = lines[0]["words"] as! [Object]
        precondition(words.count == 2 && words[0]["startMs"] as? Int == 1250)
        precondition(LyricFormats.ttml(xml, catalogID: "999") == nil)
        precondition(LyricFormats.ttml(Data("<!DOCTYPE tt><tt/>".utf8), catalogID: "123") == nil)
        let hit: Object = ["trackName": "Example Song", "artistName": "Example Band", "duration": 181,
                           "syncedLyrics": "[offset:-80]\n[00:10.20][00:02.03]Demo", "albumName": "Album"]
        for (key, wrong) in [("duration", 192 as Any), ("artistName", "Other Band"),
                             ("trackName", "Example Song (Live)"), ("instrumental", true)] {
            var invalid = hit
            invalid[key] = wrong
            precondition(LyricSources.best([invalid], for: track) == nil)
        }
        var fuzzy = hit
        fuzzy["trackName"] = "Example Songs"
        precondition(LyricSources.best([fuzzy], for: track) != nil)
        for hitIndex in 1..<endpoints.count {
            calls = []
            let doc = try await LyricSources.load(track) { request in
                calls.append(request)
                let index = calls.count - 1
                await Task.yield()
                precondition(calls.count == index + 1)
                if index == hitIndex { return xml }
                if index == 0 { throw URLError(.timedOut) }
                if index == 1 { return nil }
                return Data("<html>Unavailable</html>".utf8)
            }
            precondition(doc.text("source") == "amll")
            precondition(calls.compactMap { $0.url?.absoluteString } == Array(endpoints.prefix(hitIndex + 1)))
        }
        calls = []
        do {
            _ = try await LyricSources.load(track) { request in
                calls.append(request)
                throw CancellationError()
            }
            preconditionFailure("Cancellation must end the lookup")
        } catch is CancellationError { precondition(calls.count == 1) }

        calls = []
        let fallback = try await LyricSources.load(track) { request in
            calls.append(request)
            if calls.count == 1 { throw URLError(.timedOut) }
            if calls.count == 2 { return nil }
            if calls.count == 3 { return Data("<html/>".utf8) }
            if calls.count == 4 {
                return Data(String(decoding: xml, as: UTF8.self).replacingOccurrences(of: "123", with: "999").utf8)
            }
            return try JSONSerialization.data(withJSONObject: [hit])
        }
        precondition(calls.count == 5 && calls.last?.url?.host == "lrclib.net")
        precondition(calls.dropLast().compactMap { $0.url?.absoluteString } == endpoints)
        precondition(calls.dropLast().allSatisfy { $0.value(forHTTPHeaderField: "Lrclib-App-Id") == nil })
        precondition(calls.last?.value(forHTTPHeaderField: "Lrclib-App-Id") == appID)
        let query = calls.last!.url!.absoluteString
        precondition(query.contains("%2B") && !query.contains("private") && !query.contains(appID))
        let synced = fallback["lines"] as! [Object]
        precondition(synced.count == 2 && synced[0]["startMs"] as? Int == 2030)
        precondition(fallback["offsetMs"] as? Int == -80)
        var privateTrack = track
        privateTrack["catalogId"] = ""
        calls = []
        let empty = try await LyricSources.load(privateTrack) { request in
            calls.append(request)
            return Data("[]".utf8)
        }
        precondition(empty.isEmpty && calls.count == 1 && calls[0].url?.host == "lrclib.net")
        precondition(calls[0].value(forHTTPHeaderField: "Lrclib-App-Id") == appID)
        precondition(LyricFormats.lrc("", plain: "Sample")?.text("timing") == "none")
        print("MusicKit lyric source isolation, TTML, fallback and version checks passed")
    }

#if USE_MUSICKIT_MOCK
    @MainActor static func checkMock() async throws {
        var now = 0.0
        let url = URL(fileURLWithPath: "Qt/appstore/MusicKit/MockLibrary.json")
        let ref = ["id": "101", "kind": "song", "provider": "apple"]
        for scenario in [MockMusicKitService.Scenario.normal, .denied, .restricted, .timeout,
                         .empty, .playbackError, .unsubscribed] {
            let service = MockMusicKitService(fixture: url, scenario: scenario, clock: { now })
            var events = 0
            service.changed = { events += 1 }
            do {
                _ = try await service.perform("loginBegin", [])
                precondition(scenario != .denied && scenario != .restricted && service.authorized)
            } catch {
                precondition((scenario == .denied || scenario == .restricted) && !service.authorized)
                continue
            }
            do {
                let page = try await service.perform("search", ["回声", "song"]) as! Object
                precondition(scenario != .timeout && (page["items"] as! [Object]).count == (scenario == .empty ? 0 : 1))
            } catch URLError.timedOut {
                precondition(scenario == .timeout)
                continue
            }
            for id in ["201", "301"] {
                let detail = try await service.perform("detail", [["id": id]]) as! [Any]
                precondition(!(detail[1] as! [Object]).isEmpty)
            }
            let lyrics = try await service.perform("lyrics", [ref]) as! Object
            let missing = try await service.perform("lyrics", [["id": "102"]]) as! Object
            precondition(!lyrics.isEmpty && missing.isEmpty)
            let vip = try await service.perform("vip", []) as! Object
            precondition((vip.text("vipLevel") == "none") == (scenario == .unsubscribed))
            precondition(vip["canBecomeSubscriber"] as? Bool == (scenario == .unsubscribed))
            do {
                _ = try await service.perform("playback", [ref, 0.0, false, false])
                precondition(scenario != .unsubscribed && scenario != .playbackError)
            } catch {
                precondition(scenario == .unsubscribed || scenario == .playbackError)
                continue
            }
            now += 1000
            service.control("pause", 0)
            now += 500
            precondition(service.state()["position"] as? Double == 1000)
            service.control("seek", 11900)
            service.setQueue([QueueTrack(id: "101", libraryId: nil), QueueTrack(id: "102", libraryId: nil)], mode: "off")
            service.control("resume", 0)
            now += 101
            precondition(service.state().text("musicKitTrack") == "102")
            now += 8100
            precondition(service.state()["ended"] as? Int == 1)
            precondition(service.state()["ended"] as? Int == 1 && events >= 4)
            service.control("stop", 0)
            precondition(service.state().text("musicKitTrack").isEmpty)
        }
        let service = MockMusicKitService(fixture: url)
        _ = try await service.perform("loginBegin", [])
        let link = try await service.perform("resolveLink", ["https://music.apple.com/us/album/example/201?i=101"]) as! Object
        precondition(link.text("id") == "101" && link.text("kind") == "song")
        precondition((try? Resources.resolveLink("https://example.org/us/song/101")) == nil)
        let result = try await service.perform("mutate", ["/playlist/create", ["name": "Test"]]) as! Object
        let list = result.object("item")
        precondition(list["owned"] as? Bool == true)
        let id = list.text("id")
        _ = try await service.perform("mutate", ["/playlist/name/update", ["id": id, "name": "Updated"]])
        for track in ["101", "102", "101"] {
            _ = try await service.perform("mutate", ["/playlist/tracks", ["pid": id, "op": "add", "tracks": track]])
        }
        do {
            _ = try await service.perform("mutate", ["/playlist/tracks", ["pid": id, "op": "del", "tracks": "101"]])
            preconditionFailure("ambiguous deletion")
        } catch MusicFailure.message { }
        _ = try await service.perform("mutate", ["/playlist/tracks", ["pid": id, "op": "del", "tracks": "102"]])
        let detail = try await service.perform("detail", [list]) as! [Any]
        precondition((detail[0] as! Object).text("title") == "Updated")
        precondition(detail[2] as! [String] == ["101", "101"])
        let playlists = try await service.perform("userPlaylists", []) as! Object
        let favorites = (playlists["items"] as! [Object]).first { $0["appleFavorites"] as? Bool == true }!
        precondition(favorites.text("title") == "喜爱歌曲")
        let empty = try await service.perform("detail", [favorites]) as! [Any]
        precondition((empty[2] as! [String]).isEmpty)
        _ = try await service.perform("mutate", ["/like", ["id": "101", "like": true] as Object])
        let states = try await service.perform("likedState", [["101"]]) as! Object
        precondition(states.text("101") == "subscribed")
        let library = try await service.perform("likedSongs", [0]) as! Object
        let flags = library.object("favoriteStates")
        precondition(flags.text("101") == "subscribed" && flags.text("102") == "not-subscribed")
        let updated = try await service.perform("detail", [favorites]) as! [Any]
        precondition(updated[2] as! [String] == ["101"])
        print("MusicKit Mock scenarios passed")
    }
#endif

    static func checkQueueUpdates() {
        var interrupted = PlaybackState()
        interrupted.request(true)
        interrupted.sample(playing: true, stopped: false, paused: false, position: 0.08, duration: 180)
        interrupted.sample(playing: false, stopped: true, paused: false, position: 0,
                           duration: 180, hasEntry: false)
        precondition(interrupted.ended == 0 && !interrupted.requested && interrupted.lostQueue)
        interrupted.reset()
        precondition(!interrupted.lostQueue)
        interrupted.request(true)
        interrupted.sample(playing: true, stopped: false, paused: false, position: 179, duration: 180)
        interrupted.sample(playing: false, stopped: true, paused: false, position: 0,
                           duration: 180, hasEntry: false)
        precondition(interrupted.ended == 1)

        // iPad 上复现的歌单共 231 首。首次只追加一批，同一首的重复通知不能继续灌入。
        let queueTracks = (0..<231).map { QueueTrack(id: String($0), libraryId: nil) }
        var installed = ["0"]
        for index in queueTracks.indices {
            let tail = QueueTrack.appendableTail(queueTracks, installed: installed, currentIndex: index)
            precondition(tail?.count == (index == 0 ? 3 : min(1, queueTracks.count - installed.count)))
            installed.append(contentsOf: tail!.map(\.id))
            precondition(QueueTrack.appendableTail(queueTracks, installed: installed, currentIndex: index) == [])
        }
        precondition(installed == queueTracks.map(\.id))
        let wrapped = QueueTrack.upcoming(queueTracks, from: "230", wrap: true)
        precondition(QueueTrack.appendableTail(wrapped, installed: ["230"], currentIndex: 0) ==
                     Array(queueTracks.prefix(3)))
        let small = Array(queueTracks.prefix(4))
        precondition(QueueTrack.upcoming(small, from: "2", wrap: false).map(\.id) == ["2", "3"])
        precondition(QueueTrack.upcoming(small, from: "2", wrap: true).map(\.id) == ["2", "3", "0", "1"])
        precondition(QueueTrack.upcoming(small, from: "missing", wrap: true).isEmpty)
        precondition(QueueTrack.appendableTail(small, installed: ["1", "0"], currentIndex: 0) == nil)
        precondition(QueueTrack.appendableTail(small, installed: [], currentIndex: 0) == nil)

        var reordered = PlaybackState()
        let old = ["a", "b", "c"].map { PlaybackState.Upcoming(entryID: $0, trackID: $0, duration: 180) }
        reordered.install(old, current: "b")
        reordered.sample(playing: true, stopped: false, paused: false, position: 179, duration: 180)
        let next = PlaybackState.Upcoming(entryID: "d", trackID: "d", duration: 180)
        let replaced = reordered.replaceUpcoming(current: old[1], entryID: "live-b", tail: [next])
        precondition(replaced.map(\.trackID) == ["b", "d"] && reordered.currentIndex == 0)
        precondition(reordered.requested && reordered.advance(to: "live-b") == nil)
        precondition(reordered.advance(to: "c") == nil)
        reordered.sample(playing: false, stopped: true, paused: false, position: 0, duration: 180, hasEntry: false)
        precondition(reordered.ended == 1 && !reordered.lostQueue)
        precondition(reordered.advance(to: "d")?.trackID == "d")
        reordered.request(false)
        for tail in [[old[2]], [old[0]], [old[2]], []] {
            let updated = reordered.replaceUpcoming(current: next, entryID: "d", tail: tail)
            precondition(updated.map(\.trackID) == ["d"] + tail.map(\.trackID))
            precondition(!reordered.requested && reordered.ended == 1 && reordered.currentIndex == 0)
            precondition(reordered.advance(to: "d") == nil)
        }
        precondition(reordered.advance(to: "c") == nil)
    }

    static func main() async throws {
#if USE_MUSICKIT_MOCK
        try await checkMock()
#endif
        checkQueueUpdates()
        try await checkLyrics()
        let recommendations = try await Resources.recommendations { path in
            switch path {
            case "/v1/me/recommendations":
                let contents: Object = ["data": [["id": "first"]], "next": "/v1/nested"]
                return ["data": [["relationships": ["contents": contents]]], "next": "/v1/outer"]
            case "/v1/nested": return ["data": [["id": "second"]]]
            case "/v1/outer": return ["data": [["relationships": ["contents": ["data": [["id": "third"]]]]]]]
            default: throw MusicFailure.invalid
            }
        }
        precondition(recommendations.map { $0.text("id") } == ["first", "second", "third"])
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
        let dualIDs = try Resources.playbackIDs(song)
        precondition(dualIDs == ["library-i.pr1", "123"])
        let stagedIDs = try Resources.playbackIDs(["id": "123", "libraryId": "i.pr1"])
        precondition(stagedIDs == dualIDs)
        let directoryIDs = try Resources.playbackIDs(["id": "123"])
        precondition(directoryIDs == ["123"])
        let catalogArt: Object = ["url": "https://is1-ssl.mzstatic.com/sample/{w}x{h}bb.jpg"]
        let counterpart: Object = ["id": "456", "attributes": ["artwork": catalogArt]]
        let linked = Resources.item(["type": "library-songs", "id": "i.linked",
            "relationships": ["catalog": ["data": [counterpart]]]])!
        precondition(linked.text("cover") == "https://is1-ssl.mzstatic.com/sample/1024x1024bb.jpg")
        let local = Resources.item(["type": "library-songs", "id": "i.private", "attributes": ["name": "导入"]])!
        for (editable, visible, expected) in [(false, false, true), (true, false, false), (false, true, false)] {
            let attrs: Object = ["name": "喜爱歌曲", "canEdit": editable, "isPublic": visible,
                "hasCatalog": true, "playParams": ["globalId": "pl.test"]]
            precondition(Resources.isFavoritePlaylist(["type": "library-playlists", "attributes": attrs]) == expected)
        }
        let marker: Object = ["type": "library-songs", "id": "i.marker",
            "attributes": ["name": "标题", "durationInMillis": 1086] as Object]
        precondition(Resources.item(marker) == nil)
        let playable: Object = ["type": "library-songs", "id": "i.real",
            "attributes": ["name": "标题", "durationInMillis": 1086, "playParams": ["id": "i.real"]] as Object]
        precondition(Resources.item(playable) != nil)
        var emptyArtwork = marker
        emptyArtwork["attributes"] = ["name": "标题", "durationInMillis": 1086, "artwork": ["url": ""]] as Object
        precondition(Resources.item(emptyArtwork) == nil)
        var imported = marker
        imported["attributes"] = ["name": "标题", "durationInMillis": 180000] as Object
        precondition(Resources.item(imported) != nil)
        let filtered = try Resources.page(["data": [marker, playable], "next": "more"])
        precondition(filtered["more"] as? Bool == true)
        precondition(filtered["rawCount"] as? Int == 2 && (filtered["items"] as? [Object])?.count == 1)
        let localIDs = try Resources.playbackIDs(local)
        precondition(localIDs == ["library-i.private"])
        let path = try Resources.location("song", local.text("id"), catalog: "/v1/catalog/cn")
        precondition(path == "/v1/me/library/songs/i.private")
        let playlist = Resources.item([
            "type": "library-playlists", "id": "p.first",
            "attributes": ["canEdit": true, "playParams": ["catalogId": "pl.123"]] as Object,
        ])!
        precondition(playlist.text("id") == "library-p.first" && playlist.text("creatorID").isEmpty)
        precondition(playlist["canAddTracks"] as? Bool == true && playlist["owned"] as? Bool == false)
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
        precondition((try? Resources.removalIndex(["A", "B", "A"], song: "A")) == nil)
        precondition((try? Resources.removalIndex(["A", nil], song: "A")) == nil)
        precondition((try? Resources.removalIndex(["A", "B", "A"], song: "B")) == 1)
        for start in [0, 50, 100] {
            precondition(Resources.offset("discover", ["charts", start, "pop"]) == start)
            precondition(Resources.offset("search", ["song", "song", start]) == start)
            precondition(Resources.offset("likedSongs", [start]) == start)
        }
        var resumed = PlaybackState()
        resumed.request(true)
        resumed.sample(playing: true, stopped: false, paused: false, position: 10, duration: 207)
        resumed.request(false)
        resumed.sample(playing: false, stopped: false, paused: true, position: 10, duration: 207)
        precondition(!resumed.requested && resumed.ended == 0)
        resumed.request(true)
        resumed.sample(playing: true, stopped: false, paused: false, position: 12, duration: 207)
        precondition(resumed.requested && resumed.ended == 0)
        var state = PlaybackState()
        state.request(true)
        state.sample(playing: false, stopped: true, paused: false, position: 0, duration: 100)
        // Once preparation has finished, a stopped player must allow a retry.
        precondition(state.ended == 0 && !state.requested)
        state.request(true)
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
        let prepareError = NSError(domain: "MPMusicPlayerControllerErrorDomain", code: 6)
        precondition(PlaybackFailure.canRetryCatalog(prepareError, track: linked))
        precondition(!PlaybackFailure.canRetryCatalog(NSError(domain: "Other", code: 6), track: linked))
        precondition(!PlaybackFailure.canRetryCatalog(prepareError, track: ["id": "123"]))
        precondition(!PlaybackFailure.canRetryCatalog(prepareError, track: ["id": "library-i.test", "libraryId": "i.test"]))
        let first = PlaybackState.Upcoming(entryID: "entry1", trackID: "123", duration: 80)
        let second = PlaybackState.Upcoming(entryID: "entry2", trackID: "456", duration: 60)
        let third = PlaybackState.Upcoming(entryID: "entry3", trackID: "789", duration: 50)
        state.install([first, second], current: first.entryID)
        state.append([third])
        precondition(state.requested && state.ended == 1)
        precondition(state.advance(to: nil) == nil)
        precondition(state.advance(to: first.entryID) == nil)
        precondition(state.advance(to: third.entryID)?.trackID == "789")
        let adopted = state.advance(to: second.entryID)
        precondition(adopted?.trackID == "456" && adopted?.duration == 60)
        precondition(state.advance(to: second.entryID) == nil && state.requested)
        // Resolve tier 1: direct entry ID match even when MusicKit trims queue entries.
        let trimmed = state.resolve(currentEntryID: third.entryID, entryIDs: [third.entryID], currentSongID: nil)
        precondition(trimmed?.trackID == "789")
        // Resolve tier 2: positional match when MusicKit regenerates entry IDs and counts match.
        let regenerated = state.resolve(
            currentEntryID: "regen-2",
            entryIDs: ["regen-0", "regen-1", "regen-2"],
            currentSongID: nil)
        precondition(regenerated?.entryID == third.entryID && regenerated?.trackID == "789")
        // Resolve tier 3: song ID fallback when counts differ (including library-prefixed IDs and duplicates).
        let libFirst = PlaybackState.Upcoming(entryID: "lib-a", trackID: "library-i.a", duration: 90, songID: "i.a")
        let dup1 = PlaybackState.Upcoming(entryID: "dup-1", trackID: "cat-b", duration: 100, songID: "cat-b")
        let mid = PlaybackState.Upcoming(entryID: "mid", trackID: "cat-c", duration: 110, songID: "cat-c")
        let dup2 = PlaybackState.Upcoming(entryID: "dup-2", trackID: "cat-b", duration: 120, songID: "cat-b")
        state.install([libFirst, dup1, mid, dup2], current: libFirst.entryID)
        // Direct match for library-prefixed trackID via songID fallback without prefix.
        let matchedLib = state.resolve(currentEntryID: "other", entryIDs: ["other"], currentSongID: "i.a")
        precondition(matchedLib?.entryID == libFirst.entryID)
        // Duplicate song prefers the occurrence after currentIndex.
        _ = state.advance(to: dup1.entryID)
        let matchedDupAfter = state.resolve(currentEntryID: "new-x", entryIDs: ["new-x"], currentSongID: "cat-b")
        precondition(matchedDupAfter?.entryID == dup2.entryID && matchedDupAfter?.duration == 120)
        // Unresolvable entry returns nil without advancing state.
        let unresolved = state.resolve(currentEntryID: "unknown", entryIDs: ["unknown"], currentSongID: "missing")
        precondition(unresolved == nil)
        state.install([first, second], current: first.entryID)
        state.append([third])
        _ = state.advance(to: second.entryID)
        state.sample(playing: false, stopped: false, paused: true, position: 0, duration: 60)
        precondition(state.ended == 1)
        state.sample(playing: true, stopped: false, paused: false, position: 59.9, duration: 60)
        state.install([second], current: second.entryID)
        precondition(state.advance(to: first.entryID) == nil)
        state.sample(playing: false, stopped: true, paused: false, position: 0, duration: 60)
        precondition(state.ended == 2)
        state.reset()
        precondition(state.advance(to: second.entryID) == nil)
        print("MusicKit resource, queue handoff and playback state checks passed")
    }
}
