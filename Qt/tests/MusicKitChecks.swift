import Foundation

@main
struct MusicKitChecks {
    static func checkRecordingMatch() async throws {
        func track(_ title: String, _ artist: String = "Group", _ album: String = "Archive") -> Object {
            ["provider": "apple", "kind": "song", "title": title, "artist": artist, "album": album, "duration": 180000]
        }
        func song(_ name: String, _ artist: String = "Group", _ album: String = "Archive",
                  delta: Int = 0, id: Int = 1) -> Object {
            ["id": id, "name": name, "artists": [["name": artist]], "album": ["name": album], "duration": 180000 + delta]
        }
        let source = track("晚风")
        let translated = song("晚风 Evening Wind", delta: 1)
        precondition(NeteaseSong.sameRecording(source, candidate: translated))
        precondition(NeteaseSong.sameRecording(track("晚风 Evening Wind"), candidate: song("Evening Wind")))
        precondition(NeteaseSong.sameRecording(source, candidate: song("Evening Wind（晚风）", delta: 100)))
        precondition(NeteaseSong.sameRecording(source, candidate: song("晚风 Evening Wind (The Garden)")))
        precondition(NeteaseSong.sameRecording(track("晚风 (其二)"), candidate: song("晚风（其二） Evening Wind II")))
        precondition(NeteaseSong.sameRecording(track("⼥神 (游戏《星空》周年同人曲)"), candidate: song("女神 Goddess")))
        precondition(NeteaseSong.sameRecording(track("晨曦【手游《星空》印象曲】"), candidate: song("晨曦")))
        precondition(NeteaseSong.sameRecording(track("Dawn (黎明《星空》主题曲)"), candidate: song("Dawn（黎明）（《星空》主题曲）")))
        precondition(NeteaseSong.sameRecording(track("Flight, Pt. 2"), candidate: song("Flight Part.2")))
        for wrong in [song("晚风 Evening Wind", delta: 101), song("晚风 Evening Wind", "Else"),
                      song("晚风（其二） Evening Wind II"), song("晚风 Part 2"), song("晚风 Evening Wind (Live)"),
                      song("晚风（伴奏）"), song("晚风 Evening Wind", delta: -180000)] {
            precondition(!NeteaseSong.sameRecording(source, candidate: wrong))
        }
        precondition(!NeteaseSong.sameRecording(track("晚风 West"), candidate: translated))
        precondition(!NeteaseSong.sameRecording(track("晚风 (中文版)"), candidate: translated))
        precondition(!NeteaseSong.sameRecording(track("Feels", "Singer", "FEELS"),
                                                candidate: song("Feels", "其他歌手", "Feels", delta: 1502)))
        precondition(!NeteaseSong.sameRecording(track("Homecoming", "Singer & Producer"),
                                                candidate: song("Homecoming", "无关歌手")))
        precondition(!NeteaseSong.sameRecording(track("Homecoming", "Singer & 乐团"),
                                                candidate: song("Homecoming", "Alice & Bob")))
        precondition(NeteaseSong.sameRecording(track("Homecoming", "Role (CV: Singer)"),
                                               candidate: song("Homecoming", "歌手", delta: 60)))
        precondition(!NeteaseSong.sameRecording(track("Homecoming", "Singer"),
                                                candidate: song("Homecoming", "歌手", delta: 2001)))
        precondition(!NeteaseSong.sameRecording(track("Rain (feat. A)"), candidate: song("Rain (feat. B)")))
        precondition(!NeteaseSong.sameRecording(track("Rain (feat. Guest)", "First"),
                                                candidate: song("Rain (feat. Guest)", "Second")))
        var billedGuest = track("Rain (feat. Guest)", "First & Guest")
        billedGuest["artists"] = [["name": "First"], ["name": "Guest"]]
        var unrelated = song("Rain", "Second", "Other")
        unrelated["artists"] = [["name": "Second"], ["name": "Guest"]]
        precondition(!NeteaseSong.sameRecording(billedGuest, candidate: unrelated))
        unrelated["artists"] = [["name": "First"], ["name": "Guest"]]
        precondition(NeteaseSong.sameRecording(billedGuest, candidate: unrelated))
        for suffix in [" Live at Shanghai", " (Piano Solo)", " Another Remix by DJ", " (Piano)", " Acoustic Session"] {
            var variant = song("晚风" + suffix)
            precondition(!NeteaseSong.sameRecording(source, candidate: variant), suffix)
            variant["alias"] = ["晚风"]
            precondition(!NeteaseSong.sameRecording(source, candidate: variant), suffix)
            precondition(!NeteaseSong.sameRecording(track("晚风" + suffix), candidate: song("晚风")), suffix)
        }
        precondition(!NeteaseSong.sameRecording(track("City (Clean)"), candidate: song("City (Explicit)")))
        precondition(!NeteaseSong.sameRecording(track("City"), candidate: song("City [Clean]")))
        precondition(NeteaseSong.sameRecording(track("City (Clean)"), candidate: song("City [Clean]")))
        precondition(NeteaseSong.sameRecording(track("Live Forever"), candidate: song("Live Forever")))
        precondition(!NeteaseSong.sameRecording(track("Rain (feat. A)", "Group & Producer"),
                                                candidate: song("Rain", "Group & Other")))
        precondition(NeteaseSong.sameRecording(track("Song", "角色（CV：小夏）"), candidate: song("Song", "小夏")))
        precondition(NeteaseSong.sameRecording(track("Song", "Role (Vo.Summer)"), candidate: song("Song", "Summer")))
        precondition(NeteaseSong.sameRecording(track("Song", "Mitsukiyo"), candidate: song("Song", "ミツキヨ")))
        var alias = song("Song")
        alias["artists"] = [["name": "小夏", "alia": ["Summer"]]]
        precondition(NeteaseSong.sameRecording(track("Song", "Summer", "Other"), candidate: alias))

        func selected(_ rows: [Object]) async throws -> String {
            var result = ""
            let api = NeteaseSong { request in
                let url = request.url!
                if url.path == "/api/search/get/web" {
                    return try JSONSerialization.data(withJSONObject: ["result": ["songs": rows]])
                }
                precondition(url.path == "/api/song/play/about/block/page")
                result = URLComponents(url: url, resolvingAgainstBaseURL: false)!.queryItems!
                    .first { $0.name == "songId" }!.value!
                return Data(#"{"data":{"blocks":[]}}"#.utf8)
            }
            _ = try await api.wiki(source)
            return result
        }
        let ambiguous = try await selected([translated, song("晚风 Other Wind", id: 2)])
        precondition(ambiguous.isEmpty)
        let direct = try await selected([translated, song("晚风", delta: 20, id: 2)])
        precondition(direct == "2")
        let close = try await selected([song("晚风", delta: 3600), song("晚风", "Group", "Other", delta: 1, id: 3)])
        precondition(close == "3")
        var exact = song("晚风", id: 77)
        exact["artists"] = [["name": "Group", "alias": ["别名"]] as Object]
        let preferred = try await selected([song("晚风", "Group", "Other", delta: 3900, id: 78), exact])
        precondition(preferred == "77")
        print("NetEase bilingual titles, artist credits, ambiguity and ranking checks passed")
    }

    static func checkNeteaseLifecycle() async throws {
        let track: Object = ["provider": "apple", "kind": "song", "title": "Rain",
                             "artist": "Group", "album": "Archive", "duration": 180000]
        // Cancel the outer caller while the first query is in flight. This also catches
        // unstructured tasks that outlive their last subscriber and issue the next query.
        for reset in [false, true] {
            let (events, signal) = AsyncStream<String>.makeStream()
            var iterator = events.makeAsyncIterator()
            let client = NeteaseSong { _ in
                signal.yield("started")
                defer { signal.yield(Task.isCancelled ? "cancelled" : "finished") }
                try await Task.sleep(nanoseconds: 2_000_000_000)
                return Data(#"{"result":{"songCount":0}}"#.utf8)
            }
            let caller = Task { try await LyricSources.load(track, source: "netease", netease: client) }
            let first = await iterator.next()
            precondition(first == "started")
            if reset { await client.clearMatches() } else { caller.cancel() }
            do {
                _ = try await caller.value
                preconditionFailure("Cancelled search returned normally")
            } catch is CancellationError { }
            let next = await iterator.next()
            precondition(next == "cancelled")
            signal.finish()
        }

        // A cancelled lyric subscriber must not cancel an overview still using the same query.
        let (started, signal) = AsyncStream<Void>.makeStream()
        let (release, resume) = AsyncStream<Void>.makeStream()
        var start = started.makeAsyncIterator()
        var lookups = 0
        let shared = NeteaseSong { request in
            if request.url?.path == "/api/search/get/web" {
                lookups += 1
                signal.yield()
                for await _ in release { break }
                return Data(#"{"result":{"songs":[{"id":7,"name":"Rain","artists":[{"name":"Group"}],"duration":180000}]}}"#.utf8)
            }
            precondition(request.url?.path == "/api/song/play/about/block/page")
            return Data(#"{"data":{"blocks":[]}}"#.utf8)
        }
        let overview = Task { try await shared.wiki(track) }
        _ = await start.next()
        let subscriber = Task { try await shared.lyrics(track) }
        await Task.yield()
        subscriber.cancel()
        resume.finish()
        do {
            _ = try await subscriber.value
            preconditionFailure("Cancelled subscriber returned normally")
        } catch is CancellationError { }
        _ = try await overview.value
        signal.finish()
        precondition(lookups == 1)

        var searches = 0
        let retry = NeteaseSong { request in
            let url = request.url!
            if url.path == "/api/search/get/web" {
                searches += 1
                if searches == 1 { throw URLError(.timedOut) }
                let song: Object = ["id": searches + 75, "name": "Rain", "artists": [["name": "Group"]], "duration": 180000]
                return try JSONSerialization.data(withJSONObject: ["result": ["songs": [song]]])
            }
            precondition(url.path == "/api/song/lyric")
            if url.query!.contains("id=77") { return Data(#"{"uncollected":true}"#.utf8) }
            return Data(#"{"lrc":{"lyric":"[00:00.11]test"}}"#.utf8)
        }
        let empty = try await retry.lyrics(track)
        precondition(empty == nil && searches == 2)
        let recovered = try await retry.lyrics(track)
        let cached = try await retry.lyrics(track)
        precondition(recovered?.text("sourceTrackId") == "78" && cached?.text("sourceTrackId") == "78" && searches == 3)
        let refreshed = try await LyricSources.load(track, source: "netease", netease: retry, refresh: true)
        precondition(refreshed.text("sourceTrackId") == "79" && searches == 4)
        await retry.clearMatches()
        let cleared = try await retry.lyrics(track)
        precondition(cleared?.text("sourceTrackId") == "80" && searches == 5)

        for code in [405, 406, 429] {
            var time: TimeInterval = 100
            var attempts = 0
            let limited = NeteaseSong(now: { time }) { _ in
                attempts += 1
                if attempts == 1 { return try JSONSerialization.data(withJSONObject: ["code": code]) }
                return Data(#"{"result":{"songCount":0}}"#.utf8)
            }
            do {
                _ = try await LyricSources.load(track, source: "netease", netease: limited)
                preconditionFailure("Rate limit not propagated")
            } catch is NeteaseSong.RateLimit { }
            var other = track
            other["title"] = "Other"
            await limited.clearMatches()
            time += 59
            do {
                _ = try await limited.wiki(other)
                preconditionFailure("Cooldown missing on another song")
            } catch is NeteaseSong.RateLimit { }
            do {
                _ = try await limited.comments([track, "", "hot", 0, ""], replies: false)
                preconditionFailure("Cooldown missing on comments")
            } catch let error as NeteaseSong.RateLimit {
                precondition(error.localizedDescription == "网络来源请求频繁，请稍后重试")
            }
            precondition(attempts == 1)
            time += 2
            _ = try await limited.wiki(other)
            precondition(attempts > 1)
        }
        print("NetEase cancellation, cache invalidation, retry and cooldown checks passed")
    }

    static func checkNeteaseSong() async throws {
        let track: Object = ["provider": "apple", "kind": "song", "id": "library-i.private", "catalogId": "123",
                             "title": "飛鳥 (feat. 阿夏)", "artist": "北风", "artists": [["id": "private"]],
                             "album": "Archive", "duration": 220000]
        let song: Object = ["id": "77", "name": "飞鸟", "ar": [["name": "北风"]], "dt": 220100,
                            "al": ["name": "Archive"]]
        precondition(NeteaseSong.sameRecording(track, candidate: song))
        var source = track
        var candidate = song
        source["title"] = "Moon (From \"Film\")"
        candidate["name"] = "Moon"
        precondition(NeteaseSong.sameRecording(source, candidate: candidate))
        source["title"] = "光年之外 (電影《太空旅客》中文主題曲)"
        candidate["name"] = "光年之外"
        precondition(NeteaseSong.sameRecording(source, candidate: candidate))
        source["title"] = "Star"
        candidate["name"] = "星星"
        candidate["alias"] = ["Star"]
        precondition(NeteaseSong.sameRecording(source, candidate: candidate))
        candidate["name"] = "Star"
        candidate["ar"] = [["name": "另一位"]]
        precondition(!NeteaseSong.sameRecording(source, candidate: candidate))
        candidate["ar"] = song["ar"]
        for suffix in [" (Live)", " (Instrumental)", " (翻唱)", " (粤语)", " (Remix)", " (Sped Up)"] {
            candidate["name"] = "Star" + suffix
            precondition(!NeteaseSong.sameRecording(source, candidate: candidate))
        }
        candidate["name"] = "Star"
        candidate["al"] = ["name": "Live at the Hall"]
        precondition(!NeteaseSong.sameRecording(source, candidate: candidate))

        var searches = 0
        var pages = 0
        let api = NeteaseSong { request in
            let url = request.url!
            precondition(url.host == "music.163.com" && !url.absoluteString.contains("private"))
            precondition(request.value(forHTTPHeaderField: "Lrclib-App-Id") == nil)
            let query = Dictionary(uniqueKeysWithValues: URLComponents(url: url, resolvingAgainstBaseURL: false)!
                .queryItems!.map { ($0.name, $0.value ?? "") })
            switch url.path {
            case "/api/search/get/web":
                searches += 1
                if searches == 1 { throw URLError(.timedOut) }
                precondition(query["s"] == "飞鸟 北风")
                return try JSONSerialization.data(withJSONObject: ["result": ["songs": [song, song]]])
            case "/api/song/play/about/block/page":
                precondition(query["songId"] == "77")
                return Data(#"{"code":200,"data":{"blocks":[{"code":"SONG_PLAY_ABOUT_SONG_BASIC","creatives":[{"creativeType":"songTag","uiElement":{"mainTitle":{"title":"曲风"}},"resources":[{"uiElement":{"mainTitle":{"title":"流行"}}}]},{"creativeType":"bpm","uiElement":{"mainTitle":{"title":"BPM"},"textLinks":[{"text":"120"}]}}]}]}}"#.utf8)
            case "/api/v2/resource/comments":
                precondition(query["threadId"] == "R_SO_4_77")
                pages += 1
                if pages == 1 {
                    precondition(query["sortType"] == "2" && query["cursor"] == "normalHot#0")
                } else {
                    precondition(query["sortType"] == "3" && query["cursor"] == "next#2" && query["pageNo"] == "2")
                }
                return Data(#"{"code":200,"data":{"totalCount":30,"hasMore":true,"cursor":"next#2","comments":[{"commentId":9007199254740993,"user":{"nickname":"R"},"content":"test","replyCount":2},{"commentId":4,"content":" ","contentStickerExt":{}},{"commentId":5,"contentStickerExt":[]}]}}"#.utf8)
            case "/api/resource/comment/floor/get":
                precondition(query["threadId"] == "R_SO_4_77" && query["parentCommentId"] == "9007199254740993")
                return Data(#"{"data":{"comments":[{"commentId":2,"content":"reply"}],"hasMore":true,"time":1234}}"#.utf8)
            case "/api/song/lyric":
                precondition(query["id"] == "77")
                return Data(#"{"lrc":{"lyric":"[00:00.50]test"}}"#.utf8)
            default: preconditionFailure("Unexpected URL \(url)")
            }
        }
        async let overview = api.wiki(track)
        async let preview = api.comments([track, "private", "hot", 0, ""], replies: false)
        let (wiki, hot) = try await (overview, preview)
        precondition(wiki == "曲风：流行\nBPM：120\n资料来源：网络")
        let first = (hot["comments"] as! [Object])[0]
        precondition((hot["comments"] as! [Object]).map { $0.text("content") } == ["test", "图片评论", "图片评论"])
        precondition(first.text("id") == "9007199254740993" && first.text("nickname") == "R")
        precondition(hot["hasMore"] as? Bool == true && hot["totalCount"] as? Int == 30)
        let end = try await api.comments([track, "private", "new", 1, hot.text("cursor")], replies: false)
        precondition(end["hasMore"] as? Bool == false)
        let floor = try await api.comments([track, "private", first.text("id"), "-1", 20], replies: true)
        precondition(floor.text("time") == "1234" && floor["hasMore"] as? Bool == true)
        let doc = try await LyricSources.load(track, source: "netease", netease: api) { _ in
            preconditionFailure("Explicit NetEase selection must skip AMLL and LRCLIB")
        }
        precondition(doc.text("sourceTrackId") == "77" && searches == 2 && pages == 2)
        var tried = [String]()
        let alternate = try await LyricSources.load(track, source: "netease") { request in
            let url = request.url!
            if url.path == "/api/search/get/web" {
                var other = song
                other["id"] = 78
                let rows = tried.isEmpty ? [song] : [song, other]
                return try JSONSerialization.data(withJSONObject: ["result": ["songs": rows]])
            }
            let id = URLComponents(url: url, resolvingAgainstBaseURL: false)!.queryItems!.first { $0.name == "id" }!.value!
            tried.append(id)
            if id == "77" { return Data(#"{"uncollected":true}"#.utf8) }
            return Data(#"{"lrc":{"lyric":"[00:01.00]test"}}"#.utf8)
        }
        precondition(alternate.text("sourceTrackId") == "78" && tried == ["77", "78"])
        for choice in ["amll", "lrclib"] {
            var count = 0
            let empty = try await LyricSources.load(track, source: choice) { request in
                count += 1
                let host = request.url!.host
                precondition(choice == "lrclib" ? host == "lrclib.net" : host != "lrclib.net" && host != "music.163.com")
                return nil
            }
            precondition(empty.isEmpty && count == (choice == "amll" ? 4 : 1))
        }
        let missing = NeteaseSong { request in
            precondition(request.url?.path == "/api/search/get/web")
            return Data(#"{"code":200,"result":{"songCount":0}}"#.utf8)
        }
        let noComments = try await missing.comments([track, "private", "hot", 0, ""], replies: false)
        precondition((noComments["comments"] as? [Object])?.isEmpty == true)
        let unavailable = NeteaseSong { _ in Data(#"{"code":503}"#.utf8) }
        do {
            _ = try await unavailable.wiki(track)
            preconditionFailure("A service failure must not be cached as an empty wiki")
        } catch MusicFailure.message { }
        var attempts = 0
        do {
            _ = try await LyricSources.load(track, source: "netease") { _ in
                attempts += 1
                throw CancellationError()
            }
            preconditionFailure("Cancelled searches should not retry")
        } catch is CancellationError { precondition(attempts == 1) }
        print("NetEase matching, wiki, comment pagination, replies and manual source checks passed")
    }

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
        // 与桌面歌词字形测试保持相同的输入边界。标点可在计时片段之外，纯文本没有计时行。
        let punctuated = Data(#"<tt><body><p begin="1"><span begin="1" end="2">头</span><span begin="2" end="3">发</span>！</p></body></tt>"#.utf8)
        let row = (LyricFormats.ttml(punctuated, catalogID: "123")?["lines"] as! [Object])[0]
        precondition(row.text("text") == "头发！" && (row["words"] as! [Object]).map { $0.text("text") } == ["头", "发"])
        let plainDoc = LyricFormats.lrc("", plain: "繁體歌詞")!
        precondition((plainDoc["lines"] as! [Object]).isEmpty && plainDoc.text("plainText") == "繁體歌詞")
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
            if request.url?.host == "music.163.com" {
                return Data(#"{"result":{"songs":[]}}"#.utf8)
            }
            return Data("[]".utf8)
        }
        precondition(empty.isEmpty && calls.count == 3 && calls[0].url?.host == "lrclib.net")
        precondition(calls[0].value(forHTTPHeaderField: "Lrclib-App-Id") == appID)
        precondition(calls[1].url?.host == "music.163.com" && calls[2].url?.host == "music.163.com")
        precondition(calls[1].value(forHTTPHeaderField: "Lrclib-App-Id") == nil)
        precondition(calls[1].value(forHTTPHeaderField: "Referer") == "https://music.163.com/")

        // AMLL 与 LRCLIB 均未命中时，按录音匹配回退网易云歌词源并解析翻译。
        let neteaseTrack: Object = [
            "provider": "apple", "kind": "song", "id": "library-i.ne",
            "catalogId": "", "title": "Starlight", "artist": "Rhine Band",
            "duration": 180000, "album": "Archive"
        ]
        let wrongVersion: Object = [
            "id": 1001, "name": "Starlight (Live)", "duration": 180000,
            "artists": [["name": "Rhine Band"]], "album": ["name": "Archive"]
        ]
        let wrongDuration: Object = [
            "id": 1002, "name": "Starlight", "duration": 185000,
            "artists": [["name": "Rhine Band"]], "album": ["name": "Archive"]
        ]
        let matchedSong: Object = [
            "id": 1003, "name": "Starlight", "duration": 181500,
            "artists": [["name": "Rhine Band"]], "album": ["name": "Archive"]
        ]
        precondition(!NeteaseSong.sameRecording(neteaseTrack, candidate: wrongVersion))
        precondition(!NeteaseSong.sameRecording(neteaseTrack, candidate: wrongDuration))
        precondition(NeteaseSong.sameRecording(neteaseTrack, candidate: matchedSong))
        calls = []
        let neteaseDoc = try await LyricSources.load(neteaseTrack) { request in
            calls.append(request)
            if request.url?.host == "lrclib.net" {
                return Data("[]".utf8)
            }
            if request.url?.path == "/api/search/get/web" {
                return try JSONSerialization.data(withJSONObject: ["result": ["songs": [wrongVersion, wrongDuration, matchedSong]]])
            }
            if request.url?.path == "/api/song/lyric" {
                precondition(request.url?.query?.contains("id=1003") == true)
                return try JSONSerialization.data(withJSONObject: [
                    "lrc": ["lyric": "[00:01.00]Hello\n[00:04.50]World"],
                    "tlyric": ["lyric": "[00:01.00]你好\n[00:04.50]世界"],
                ])
            }
            return nil
        }
        precondition(neteaseDoc.text("source") == "netease")
        let neLines = neteaseDoc["lines"] as! [Object]
        precondition(neLines.count == 2 && neLines[0].text("text") == "Hello" && neLines[0].text("translation") == "你好")
        precondition(neLines[1]["startMs"] as? Int == 4500 && neLines[1].text("translation") == "世界")
        precondition(calls.filter { $0.url?.host == "music.163.com" }.allSatisfy { $0.value(forHTTPHeaderField: "Lrclib-App-Id") == nil })

        // 《铁花飞》回归：LRCLIB 超时后仍继续回退网易云；支持 & 分隔多歌手与跨语种艺名回退。
        let tieHuaSong: Object = [
            "id": 3342981041, "name": "铁花飞", "duration": 242613,
            "artists": [["name": "Mili"], ["name": "塞壬唱片-MSR"]],
            "album": ["name": "铁花飞"]
        ]
        let tieHuaCover: Object = [
            "id": 9999999, "name": "铁花飞 （赤凤版）", "duration": 244800,
            "artists": [["name": "d.m.kiana"]],
            "album": ["name": "司凤音乐"]
        ]
        let tieHuaMixedArtist: Object = [
            "provider": "apple", "kind": "song", "id": "library-i.tiehua",
            "catalogId": "", "title": "铁花飞", "artist": "Monster Siren Records & Mili",
            "duration": 242613, "album": "铁花飞"
        ]
        let tieHuaCrossLang: Object = [
            "provider": "apple", "kind": "song", "id": "library-i.tiehua2",
            "catalogId": "", "title": "铁花飞", "artist": "Monster Siren Records",
            "duration": 242613, "album": "铁花飞"
        ]
        precondition(!NeteaseSong.sameRecording(tieHuaMixedArtist, candidate: tieHuaCover))
        precondition(NeteaseSong.sameRecording(tieHuaMixedArtist, candidate: tieHuaSong))
        precondition(NeteaseSong.sameRecording(tieHuaCrossLang, candidate: tieHuaSong))
        for trackCase in [tieHuaMixedArtist, tieHuaCrossLang] {
            let doc = try await LyricSources.load(trackCase) { request in
                if request.url?.host == "lrclib.net" {
                    throw URLError(.timedOut)
                }
                if request.url?.path == "/api/search/get/web" {
                    return try JSONSerialization.data(withJSONObject: ["result": ["songs": [tieHuaCover, tieHuaSong]]])
                }
                if request.url?.path == "/api/song/lyric" {
                    precondition(request.url?.query?.contains("id=3342981041") == true)
                    return try JSONSerialization.data(withJSONObject: [
                        "lrc": ["lyric": "[00:02.67]A frozen breath\n[00:05.87]A calloused hand"],
                    ])
                }
                return nil
            }
            precondition(doc.text("source") == "netease")
            precondition((doc["lines"] as? [Object])?.count == 2)
        }
        // 校验 C++ LyricsController 放行 source == "netease"，防止两侧白名单脱节。
        let controllerSource = try String(contentsOfFile: "Qt/src/LyricsController.cpp", encoding: .utf8)
        precondition(controllerSource.contains("doc[\"source\"] == \"netease\""),
                     "LyricsController must allow netease lyric source returned by MusicKit")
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
            let genres = try await service.perform("categories", []) as! [[String: String]]
            precondition(genres.isEmpty == (scenario == .empty))
            if let genre = genres.first?["id"] {
                for (tab, kind) in [("charts", "song"), ("albums", "album"), ("playlists", "playlist")] {
                    let result = try await service.perform("discover", [tab, 0, "genre:" + genre]) as! Object
                    let items = result["items"] as! [Object]
                    precondition(!items.isEmpty && items.allSatisfy { $0.text("kind") == kind })
                }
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
            precondition(vip["cloudLibrary"] as? Bool == (scenario != .unsubscribed))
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
        // 两个连续的同曲条目要推进一次队列，真正的单曲循环则不推进。
        let copies = MockMusicKitService(fixture: url, clock: { now })
        _ = try await copies.perform("loginBegin", [])
        _ = try await copies.perform("playback", [ref, 0.0, false, false])
        let repeated = try JSONDecoder().decode([QueueTrack].self,
            from: Data(#"[{"id":"101","row":0},{"id":"101","current":true,"row":1},{"id":"102","row":2}]"#.utf8))
        let start = copies.state()["musicKitAdvance"] as! Int
        copies.setQueue(repeated, mode: "one")
        for _ in 0..<2 {
            now += 12001
            let looped = copies.state()
            precondition(looped.text("musicKitTrack") == "101" && looped["playing"] as? Bool == true)
            precondition(looped["musicKitAdvance"] as? Int == start && looped["ended"] as? Int == 0)
            precondition(looped["musicKitQueueIndex"] as? Int == 1)
        }
        copies.setQueue([repeated[0], repeated[0], repeated[2]], mode: "off")
        now += 12001
        let second = copies.state()
        precondition(second.text("musicKitTrack") == "101" && second["musicKitAdvance"] as? Int == start + 1,
                     "The second copy must advance the queue even though the song ID stayed the same")
        copies.setQueue(repeated, mode: "off")
        now += 12001
        precondition(copies.state().text("musicKitTrack") == "102", "Playback must leave the second copy")
        precondition(copies.state()["musicKitQueueIndex"] as? Int == 2)
        copies.control("stop", 0)
        let link = try await service.perform("resolveLink", ["https://music.apple.com/us/album/example/201?i=101"]) as! Object
        precondition(link.text("id") == "101" && link.text("kind") == "song")
        precondition((try? Resources.resolveLink("https://example.org/us/song/101")) == nil)
        let result = try await service.perform("mutate", ["/playlist/create", ["name": "Test"]]) as! Object
        precondition(result["applied"] as? Bool == true)
        let list = result.object("item")
        precondition(list["owned"] as? Bool == true)
        let id = list.text("id")
        let renamed = try await service.perform("mutate", ["/playlist/name/update", ["id": id, "name": "Updated"]]) as! Object
        precondition(renamed["applied"] as? Bool == true && renamed.text("name") == "Updated")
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
        // 取消喜爱只改变个人标记，不得从资料库删除歌曲。
        let removed = try await service.perform("mutate", ["/like", ["id": "101", "like": false] as Object]) as! Object
        precondition(removed.text("state") == "not-subscribed")
        let afterRemoval = try await service.perform("detail", [favorites]) as! [Any]
        precondition((afterRemoval[2] as! [String]).isEmpty)
        let retained = try await service.perform("likedSongs", [0]) as! Object
        precondition(retained.object("favoriteStates").text("101") == "not-subscribed")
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
        let copies = try! JSONDecoder().decode([QueueTrack].self,
            from: Data(#"[{"id":"A"},{"id":"A","current":true},{"id":"B"}]"#.utf8))
        precondition(QueueTrack.upcoming(copies, from: "A", wrap: false).map(\.id) == ["A", "B"],
                     "The current row, not the first matching ID, anchors the MusicKit queue")
        precondition(QueueTrack.upcoming(copies, from: "A", wrap: true).map(\.id) == ["A", "B", "A"])
        let installedCopies = QueueTrack.upcoming(copies, from: "A", wrap: false, currentIndex: 1)
        precondition(QueueTrack.appendableTail(installedCopies, installed: ["A", "A"], currentIndex: 1) ==
                     [copies[2]])
        precondition(QueueTrack.upcoming(copies, from: "B", wrap: true, currentIndex: 2).map(\.id) == ["B", "A", "A"])
        precondition(QueueTrack.upcoming(copies, from: "B", wrap: false, currentIndex: 2).isEmpty)
        var repeatedPlayback = PlaybackState()
        let firstA = PlaybackState.Upcoming(entryID: "a1", trackID: "A", duration: 60)
        let secondA = PlaybackState.Upcoming(entryID: "a2", trackID: "A", duration: 60)
        repeatedPlayback.install([firstA, secondA], current: firstA.entryID)
        precondition(repeatedPlayback.advance(to: secondA.entryID)?.trackID == "A")
        precondition(repeatedPlayback.currentIndex == 1 && repeatedPlayback.advances == 1)
        precondition(repeatedPlayback.advance(to: secondA.entryID) == nil && repeatedPlayback.advances == 1)
        _ = repeatedPlayback.replaceUpcoming(current: secondA, entryID: "updated", tail: [])
        precondition(repeatedPlayback.advances == 1)
        // 从队列中段起播，跨过 B 后只观察到第二个 A，系统索引与客户端行号不同。
        let rows = try! JSONDecoder().decode([QueueTrack].self,
            from: Data(#"[{"id":"A","row":0},{"id":"C","row":1},{"id":"A","current":true,"row":2},{"id":"B","row":3}]"#.utf8))
        let desired = QueueTrack.upcoming(rows, from: "A", wrap: true)
        let between = PlaybackState.Upcoming(entryID: "b", trackID: "B", duration: 60)
        repeatedPlayback.install([firstA, between], current: firstA.entryID)
        repeatedPlayback.mapQueueRows(desired)
        precondition(repeatedPlayback.currentQueueRow == 2)
        repeatedPlayback.append([secondA])
        repeatedPlayback.mapQueueRows(desired)
        precondition(repeatedPlayback.advance(to: secondA.entryID)?.trackID == "A")
        precondition(repeatedPlayback.currentIndex == 2 && repeatedPlayback.currentQueueRow == 0)
        _ = repeatedPlayback.replaceUpcoming(current: secondA, entryID: "retained", tail: [between])
        precondition(repeatedPlayback.currentQueueRow == nil)
        repeatedPlayback.mapQueueRows([rows[0], rows[3]])
        precondition(repeatedPlayback.advance(to: between.entryID)?.trackID == "B")
        precondition(repeatedPlayback.currentQueueRow == 3)
        repeatedPlayback.reset()
        precondition(repeatedPlayback.currentQueueRow == nil)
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

    static func checkPlaylistRename(_ row: Object, nativeID: String, other: Object) async throws {
        let restID = row.text("id")
        let id = "library-" + restID
        var reads = [String]()
        var writes = 0
        let name = try await Resources.renamePlaylist(row, id: id, lookup: { candidate in
            reads.append(candidate)
            return candidate == nativeID ? "native playlist" : nil
        }, edit: { playlist in
            precondition(playlist == "native playlist")
            writes += 1
            return "终末回响"
        })
        precondition(name == "终末回响" && reads == [restID, nativeID] && writes == 1)

        // 暂未同步时禁止把 REST 对象传给 edit，也不能按同名或 catalogId 改另一张歌单。
        reads.removeAll()
        do {
            _ = try await Resources.renamePlaylist(row, id: id, lookup: { candidate -> String? in
                reads.append(candidate)
                return nil
            }, edit: { _ in preconditionFailure("Edited a missing local playlist") })
            preconditionFailure("Missing playlist reported success")
        } catch MusicFailure.message(let message) {
            precondition(message.contains("同步") && reads == [restID, nativeID])
        }
        for (resource, target) in [(other, "library-" + other.text("id")), (row, "library-p.other")] {
            do {
                _ = try await Resources.renamePlaylist(resource, id: target, lookup: { _ -> String? in
                    preconditionFailure("Looked up an unowned or mismatched playlist")
                }, edit: { _ in preconditionFailure("Unexpected edit") })
                preconditionFailure("Unexpected rename success")
            } catch MusicFailure.message(let message) {
                precondition(message.contains("不可编辑"))
            }
        }

        // 首个标识已命中时，系统写入报错不能再尝试另一个标识。
        reads.removeAll()
        writes = 0
        do {
            _ = try await Resources.renamePlaylist(row, id: id, lookup: { candidate in
                reads.append(candidate)
                return candidate
            }, edit: { _ in
                writes += 1
                throw NSError(domain: "MPModelLibrarySDKPlaylistEditChangeRequestOperationErrorDomain", code: -10004)
            })
            preconditionFailure("MusicKit failure reported success")
        } catch MusicFailure.message(let message) {
            precondition(message.contains("核对") && reads == [restID] && writes == 1)
        }
        print("MusicKit native playlist rename, sync delay and single-write error checks passed")
    }

    static func main() async throws {
#if USE_MUSICKIT_MOCK
        try await checkMock()
#endif
        checkQueueUpdates()
        try await checkPrepareError6Recovery()
        try await checkLyrics()
        try await checkRecordingMatch()
        try await checkNeteaseSong()
        try await checkNeteaseLifecycle()
        try await checkNeteaseImport()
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
        // REST 暴露的是曲库 ID，原生歌单条目可以只返回资料库 ID。
        let native: [Set<String>] = [["i.keep"], ["i.linked"]]
        let remoteOrder: [Object] = [
            ["type": "library-songs", "id": "i.keep"],
            ["type": "library-songs", "id": "i.linked", "relationships": ["catalog": ["data": [counterpart]]]],
        ]
        let originalOrder = ["library-i.keep", "456"]
        func reorder(_ order: [String], _ rows: [Object], _ local: [Set<String>]) -> [Int]? {
            try? Resources.reorderIndices(entries: local, serverTracks: rows, expected: originalOrder, ids: order)
        }
        let reversed = Array(originalOrder.reversed())
        precondition(reorder(reversed, remoteOrder, native) == [1, 0])
        precondition((try? Resources.reorderIndices(entries: native, serverTracks: remoteOrder,
            expected: ["library-i.keep", "library-i.linked"], ids: ["library-i.linked", "library-i.keep"])) == [1, 0])
        precondition(reorder(reversed, Array(remoteOrder.reversed()), native) == nil)
        precondition(reorder(reversed, remoteOrder, Array(native.reversed())) == nil)
        precondition(reorder(reversed, [remoteOrder[0]], native) == nil)
        precondition(reorder(["456", "456"], remoteOrder, native) == nil)
        precondition(reorder(["456", "789"], remoteOrder, native) == nil)
        precondition(reorder(reversed, remoteOrder, [["i.keep", "456"], ["i.linked"]]) == nil)
        let removed = try? Resources.removalIndex(entries: native, song: linked.text("id"),
            libraryId: linked.text("libraryId"))
        precondition(removed == 1, "Catalog ID did not match the corresponding library entry")
        let server: [Object] = [["id": "i.keep"], ["id": "i.linked", "attributes": ["playParams": ["catalogId": "456"]]]]
        precondition((try? Resources.removalIndex(entries: [["i.keep"], ["456"]], song: "library-i.linked",
            libraryId: "", serverTracks: server)) == 1)
        precondition((try? Resources.removalIndex(entries: native, song: "456", libraryId: "i.linked",
            serverTracks: Array(server.reversed()))) == nil)
        precondition((try? Resources.removalIndex(entries: native, song: "456", libraryId: "i.linked",
            serverTracks: [server[0]])) == nil)
        precondition((try? Resources.removalIndex(entries: [["456"], ["i.linked"]], song: "456",
            libraryId: "i.linked")) == nil)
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
        let ordinary: Object = [
            "type": "library-playlists", "id": "p.first",
            "attributes": ["canEdit": true, "playParams": ["catalogId": "pl.123"]] as Object,
        ]
        let playlist = Resources.item(ordinary)!
        precondition(Resources.allowsPlaylistWrite(ordinary, id: "library-p.first", forRename: false))
        precondition(!Resources.allowsPlaylistWrite(ordinary, id: "library-p.first", forRename: true))
        precondition(!Resources.allowsPlaylistWrite(ordinary, id: "library-p.other", forRename: false))
        var readOnly = ordinary
        readOnly["attributes"] = ["canEdit": false]
        precondition(!Resources.allowsPlaylistWrite(readOnly, id: "library-p.first", forRename: false))
        precondition(playlist.text("id") == "library-p.first" && playlist.text("creatorID").isEmpty)
        precondition(playlist["canAddTracks"] as? Bool == true && playlist["owned"] as? Bool == false)
#if USE_MUSICKIT_MOCK
        let nativeID = "mock-created"
        let restID = "p.created"
#else
        let nativeID = "native-" + UUID().uuidString
        let restID = "p." + UUID().uuidString
        defer {
            for id in [nativeID, restID] {
                UserDefaults.standard.removeObject(forKey: "echo.createdPlaylist." + id)
            }
        }
        Resources.recordCreation("library-" + nativeID)
#endif
        let createdRow: Object = [
            "type": "library-playlists", "id": restID,
            "attributes": ["playParams": ["id": nativeID, "catalogId": "pl.123"]] as Object,
        ]
        let created = Resources.item(createdRow)!
        precondition(created["owned"] as? Bool == true && created.text("creatorID") == "apple")
        try await checkPlaylistRename(createdRow, nativeID: nativeID, other: ordinary)
#if !USE_MUSICKIT_MOCK
        let partial = Resources.item(["type": "library-playlists", "id": restID])!
        precondition(partial["owned"] as? Bool == true)
#endif
        let locked = Resources.item([
            "type": "library-playlists", "id": nativeID,
            "attributes": ["canEdit": false] as Object,
        ])!
        precondition(locked["owned"] as? Bool == false)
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

    static func checkNeteaseImport() async throws {
        // 1. PlaylistOut 请求构造与归因请求头规范校验。
        let shareCopy = "分享歌单「深夜单曲循环」https://music.163.com/#/playlist?id=123456789（复制打开）"
        let request = try PlaylistOutParser.makeRequest(for: shareCopy, clientVersion: "0.4.0")
        precondition(request.url?.host == "playlistout-api.lengxiqwq.com")
        precondition(request.url?.path == "/api/v1/resolve")
        precondition(request.value(forHTTPHeaderField: "Accept") == "application/json, text/plain, */*")
        precondition(request.value(forHTTPHeaderField: "User-Agent") == "PlaylistOut-RhineMusicDatabase/0.4.0 (mobile; ios)")
        precondition(request.value(forHTTPHeaderField: "X-PlaylistOut-Client-Type") == "plugin")
        precondition(request.value(forHTTPHeaderField: "X-PlaylistOut-Client-Id") == "rhine-music-database")
        precondition(request.value(forHTTPHeaderField: "X-PlaylistOut-Client-Version") == "0.4.0")
        precondition(request.value(forHTTPHeaderField: "X-PlaylistOut-Device-Class") == "mobile")
        precondition(request.value(forHTTPHeaderField: "X-PlaylistOut-Host") == "ios")
        precondition(PlaylistOutParser.normalizedClientVersion("bad version with spaces") == "0.4.0")
        let customEndpoint = "https://resolver.example.com/v2/resolve"
        precondition(PlaylistOutParser.resolveEndpoint(override: nil) == PlaylistOutParser.defaultEndpoint)
        precondition(PlaylistOutParser.resolveEndpoint(override: customEndpoint) == customEndpoint)
        precondition(PlaylistOutParser.resolveEndpoint(override: " \(customEndpoint) ") == customEndpoint)
        precondition(PlaylistOutParser.resolveEndpoint(override: "http://resolver.example.com/x") == PlaylistOutParser.defaultEndpoint)
        precondition(PlaylistOutParser.resolveEndpoint(override: "https://") == PlaylistOutParser.defaultEndpoint)
        precondition(PlaylistOutParser.resolveEndpoint(override: "") == PlaylistOutParser.defaultEndpoint)
        let prefixed = try Resources.rawPlaylistID("library-p.ABCDEFGH12")
        let unprefixed = try Resources.rawPlaylistID("p.ABCDEFGH12")
        precondition(prefixed == "p.ABCDEFGH12")
        precondition(unprefixed == "p.ABCDEFGH12")
        for bad in ["library-", "", "library-../x", "a/b"] {
            do {
                _ = try Resources.rawPlaylistID(bad)
                preconditionFailure("rawPlaylistID accepted \(bad)")
            } catch is MusicFailure {
                continue
            }
        }

        // 2. PlaylistOut Canonical JSON 解析、历史字段兼容与错误返回。
        let canonicalJSON = Data(#"""
            {
              "success": true,
              "data": {
                "generator": "PlaylistOut",
                "name": "我的最爱 & 精选",
                "platform": "netease",
                "id": "123",
                "trackCount": 12,
                "isPartial": true,
                "tracks": [
                  {
                    "index": 1,
                    "title": "晴天",
                    "artist": "周杰伦, 阿信",
                    "album": "叶惠美",
                    "id": "1001",
                    "isrc": "twk970300103",
                    "durationMs": 269000
                  }
                ]
              }
            }
            """#.utf8)
        let parsedCanonical = try PlaylistOutParser.parseResponse(canonicalJSON)
        precondition(parsedCanonical.name == "我的最爱 & 精选")
        precondition(parsedCanonical.platform == "netease")
        precondition(parsedCanonical.declaredTrackCount == 12)
        precondition(parsedCanonical.isTruncated)
        precondition(parsedCanonical.tracks.count == 1)
        precondition(parsedCanonical.tracks[0].sourceId == "1001")
        precondition(parsedCanonical.tracks[0].artists == ["周杰伦", "阿信"])
        precondition(parsedCanonical.tracks[0].durationMs == 269000)
        precondition(parsedCanonical.tracks[0].isrc == "TWK970300103")

        let legacyJSON = Data(#"""
            {
              "name": "Legacy List",
              "tracks": [
                {"id": 2002, "name": "稻香", "artists": ["周杰倫"], "albumObj": {"name": "魔杰座"}, "duration": 223000}
              ]
            }
            """#.utf8)
        let parsedLegacy = try PlaylistOutParser.parseResponse(legacyJSON)
        precondition(parsedLegacy.name == "Legacy List")
        precondition(parsedLegacy.tracks[0].title == "稻香")
        precondition(parsedLegacy.tracks[0].artists == ["周杰倫"])
        precondition(parsedLegacy.tracks[0].album == "魔杰座")
        precondition(parsedLegacy.tracks[0].durationMs == 223000)

        for error in [ShareParseError.apiError("网易云服务错误"),
                      .upstreamFailure(503, "网易云服务错误")] {
            precondition(!error.localizedDescription.contains("网易云"))
        }
        let errorJSON = Data(#"{"success":false,"error":{"message":"歌单不存在或未公开"}}"#.utf8)
        do {
            _ = try PlaylistOutParser.parseResponse(errorJSON)
            preconditionFailure("API error JSON should throw")
        } catch ShareParseError.apiError(let message) {
            precondition(message.contains("歌单不存在"))
        }

        // 真实 /api/v1/resolve 响应包裹层：data.kind + data.result.tracks。
        let liveEnvelopeJSON = Data(#"""
            {
              "success": true,
              "data": {
                "kind": "playlist",
                "platform": "netease",
                "result": {
                  "platform": "netease",
                  "id": "18758868877",
                  "name": "Applemusic",
                  "trackCount": 486,
                  "tracks": [
                    {
                      "index": 1,
                      "title": "冰湖的凯旋礼 Triumph on the Ice",
                      "artist": "HOYO-MiX",
                      "album": "原神-悯宥慈怜之垠 Where Mercy Endures",
                      "id": "3437733165",
                      "durationMs": 232272
                    }
                  ]
                }
              }
            }
            """#.utf8)
        let parsedLive = try PlaylistOutParser.parseResponse(liveEnvelopeJSON)
        precondition(parsedLive.playlistId == "18758868877")
        precondition(parsedLive.name == "Applemusic")
        precondition(parsedLive.platform == "netease")
        precondition(parsedLive.declaredTrackCount == 486)
        precondition(parsedLive.isTruncated)
        precondition(parsedLive.tracks.count == 1)
        precondition(parsedLive.tracks[0].title == "冰湖的凯旋礼 Triumph on the Ice")

        let nonPlaylistJSON = Data(#"{"success":true,"data":{"kind":"song","platform":"netease","result":{"id":"1"}}}"#.utf8)
        do {
            _ = try PlaylistOutParser.parseResponse(nonPlaylistJSON)
            preconditionFailure("Non-playlist kind should throw")
        } catch ShareParseError.apiError(let message) {
            precondition(message.contains("song"))
        }

        // 3. 搜索词净化与版本误判防护。
        let decoratedSource = SourceTrack(
            sourceId: "d1",
            title: "红玫瑰 (粤语版) (电影《红玫瑰》插曲)",
            artists: ["陈奕迅"]
        )
        let decoratedQueries = TrackMatcher.searchQueries(for: decoratedSource)
        precondition(decoratedQueries.first?.term == "红玫瑰 陈奕迅")
        precondition(decoratedQueries.first?.includesArtist == true)

        // 双语拼接标题（如 OST）：自动拆分中英文检索词并匹配单语标题候选。
        let bilingualSource = SourceTrack(
            sourceId: "ost1",
            title: "冰湖的凯旋礼 Triumph on the Ice",
            artists: ["HOYO-MiX"],
            album: "原神-悯宥慈怜之垠 Where Mercy Endures",
            durationMs: 232272
        )
        let bilingualQueries = TrackMatcher.searchQueries(for: bilingualSource).map(\.term)
        precondition(bilingualQueries.contains("冰湖的凯旋礼 HOYO-MiX"))
        precondition(bilingualQueries.contains("Triumph on the Ice HOYO-MiX"))
        let cnOnlyCand = CatalogCandidate(
            catalogId: "am-ost-cn",
            title: "冰湖的凯旋礼",
            artistName: "HOYO-MiX",
            albumTitle: "原神-悯宥慈怜之垠",
            durationMs: 232200
        )
        let enOnlyCand = CatalogCandidate(
            catalogId: "am-ost-en",
            title: "Triumph on the Ice",
            artistName: "HOYO-MiX",
            albumTitle: "Where Mercy Endures",
            durationMs: 232300
        )
        for cand in [cnOnlyCand, enOnlyCand] {
            if case .matched(let winner, let confidence, _) = TrackMatcher.bestMatch(
                for: bilingualSource,
                among: [cand]
            ) {
                precondition(winner.catalogId == cand.catalogId && confidence == .high)
            } else {
                preconditionFailure("Bilingual OST title should match monolingual candidate: \(cand.title)")
            }
        }

        // 普通歌名含 Live / Cover 不得被误判为现场或翻唱版。
        precondition(TrackMatcher.extractVersionTags(from: "Live Forever").isEmpty)
        precondition(TrackMatcher.extractVersionTags(from: "Cover Me").isEmpty)
        precondition(TrackMatcher.extractVersionTags(from: "晴天 (Live)") == [.live])
        precondition(TrackMatcher.extractVersionTags(from: "晴天 - Live") == [.live])

        // 4. 歌曲匹配门控与跨语种/多歌手改进。
        let studioSource = SourceTrack(
            sourceId: "s1",
            title: "晴天",
            artists: ["周杰伦"],
            album: "叶惠美",
            durationMs: 269000
        )
        let exactTrad = CatalogCandidate(
            catalogId: "am1",
            title: "晴天",
            artistName: "周傑倫",
            albumTitle: "葉惠美",
            durationMs: 269500,
            isrc: "TWK970300103"
        )
        let liveVersion = CatalogCandidate(
            catalogId: "am2",
            title: "晴天 (Live)",
            artistName: "周杰伦",
            albumTitle: "演唱会",
            durationMs: 269000
        )
        let remixVersion = CatalogCandidate(
            catalogId: "am3",
            title: "晴天 (Remix)",
            artistName: "周杰伦",
            albumTitle: "叶惠美",
            durationMs: 269000
        )
        let instrumentalVersion = CatalogCandidate(
            catalogId: "am4",
            title: "晴天 (伴奏)",
            artistName: "周杰伦",
            albumTitle: "叶惠美",
            durationMs: 269000
        )
        let unplayable = CatalogCandidate(
            catalogId: "am5",
            title: "晴天",
            artistName: "周杰伦",
            albumTitle: "叶惠美",
            durationMs: 269000,
            isPlayable: false
        )
        precondition(TrackMatcher.evaluate(source: studioSource, candidate: liveVersion).rejectReason == .versionMismatch)
        precondition(TrackMatcher.evaluate(source: studioSource, candidate: remixVersion).rejectReason == .versionMismatch)
        precondition(TrackMatcher.evaluate(source: studioSource, candidate: instrumentalVersion).rejectReason == .versionMismatch)
        precondition(TrackMatcher.evaluate(source: studioSource, candidate: unplayable).rejectReason == .unplayable)
        if case .matched(let winner, let confidence, _) = TrackMatcher.bestMatch(
            for: studioSource,
            among: [liveVersion, remixVersion, instrumentalVersion, unplayable, exactTrad]
        ) {
            precondition(winner.catalogId == "am1" && confidence == .high)
        } else {
            preconditionFailure("Should match traditional Chinese exact candidate")
        }

        // 多歌手源歌单（Apple Music 仅标主唱）仍应高分命中。
        let multiArtistSource = SourceTrack(
            sourceId: "sm1",
            title: "屋顶",
            artists: ["周杰伦", "温岚", "方文山"],
            durationMs: 318000
        )
        let leadOnlyCand = CatalogCandidate(
            catalogId: "am-lead",
            title: "屋顶",
            artistName: "周傑倫",
            albumTitle: "精选集",
            durationMs: 318200
        )
        if case .matched(let winner, _, _) = TrackMatcher.bestMatch(for: multiArtistSource, among: [leadOnlyCand]) {
            precondition(winner.catalogId == "am-lead")
        } else {
            preconditionFailure("Lead artist match should succeed for multi-artist source tracks")
        }

        // 带歌手检索出的跨语种结果（周杰伦 ↔ Jay Chou）即使专辑名为拼音也应命中。
        let crossScriptFromArtistQuery = CatalogCandidate(
            catalogId: "am-cross",
            title: "晴天",
            artistName: "Jay Chou",
            albumTitle: "Ye Hui Mei",
            durationMs: 269200,
            fromArtistQuery: true
        )
        if case .matched(let winner, _, _) = TrackMatcher.bestMatch(
            for: studioSource,
            among: [crossScriptFromArtistQuery]
        ) {
            precondition(winner.catalogId == "am-cross")
        } else {
            preconditionFailure("Cross-script candidate from artist query should match")
        }

        // 缺失时长且专辑不同时仍应匹配成功。
        let noDurationSource = SourceTrack(sourceId: "s-nd", title: "晴天", artists: ["周杰伦"], album: "单曲")
        let noDurationCand = CatalogCandidate(catalogId: "am-nd", title: "晴天", artistName: "周杰伦", albumTitle: "叶惠美")
        if case .matched(let winner, _, _) = TrackMatcher.bestMatch(for: noDurationSource, among: [noDurationCand]) {
            precondition(winner.catalogId == "am-nd")
        } else {
            preconditionFailure("Missing duration and different album should still match")
        }

        // 短标题必须精确一致。
        let shortSource = SourceTrack(sourceId: "s-short", title: "光", artists: ["陈粒"], durationMs: 140000)
        let shortWrong = CatalogCandidate(catalogId: "am-sw", title: "光年", artistName: "陈粒", durationMs: 140000)
        precondition(TrackMatcher.evaluate(source: shortSource, candidate: shortWrong).rejectReason == .lowConfidence)

        // Remastered 允许匹配但分数略低于原版。
        let remasterSource = SourceTrack(
            sourceId: "s-rm",
            title: "Bohemian Rhapsody",
            artists: ["Queen"],
            album: "A Night at the Opera",
            durationMs: 354000
        )
        let remasterCand = CatalogCandidate(
            catalogId: "am-rm",
            title: "Bohemian Rhapsody (2011 Remaster)",
            artistName: "Queen",
            albumTitle: "A Night at the Opera",
            durationMs: 354500
        )
        let plainCand = CatalogCandidate(
            catalogId: "am-plain",
            title: "Bohemian Rhapsody",
            artistName: "Queen",
            albumTitle: "A Night at the Opera",
            durationMs: 354200
        )
        let remasterScore = TrackMatcher.evaluate(source: remasterSource, candidate: remasterCand).score
        let plainScore = TrackMatcher.evaluate(source: remasterSource, candidate: plainCand).score
        precondition(remasterScore >= TrackMatcher.autoAcceptThreshold && plainScore > remasterScore)

        // 导入和歌词查找使用相同的录音边界。检索词中包含歌手不能证明候选由其演唱。
        func imported(_ title: String, _ artist: String = "Group", delta: Int = 0,
                      album: String = "Archive", id: String = "candidate") -> CatalogCandidate {
            CatalogCandidate(catalogId: id, title: title, artistName: artist, albumTitle: album,
                             durationMs: 180000 + delta, fromArtistQuery: true)
        }
        func source(_ title: String, _ artists: [String] = ["Group"]) -> SourceTrack {
            SourceTrack(title: title, artists: artists, album: "Archive", durationMs: 180000)
        }
        let wind = source("晚风")
        for wrong in [imported("晚风 Live at Shanghai"), imported("晚风 (Piano Solo)"),
                      imported("晚风 Another Remix by DJ"), imported("晚风", album: "Live at the Hall"),
                      imported("晚风", "Unrelated"), imported("晚风", delta: 4001),
                      imported("晚风 Evening Wind", delta: 101), imported("晚风 (其二)")] {
            precondition(TrackMatcher.evaluate(source: wind, candidate: wrong).rejectReason != nil, wrong.title)
        }
        let guest = source("Rain (feat. Guest)", ["First", "Guest"])
        precondition(TrackMatcher.evaluate(source: guest, candidate: imported("Rain", "Second & Guest")).rejectReason != nil)
        precondition(TrackMatcher.evaluate(source: guest, candidate: imported("Rain", "First & Guest")).rejectReason == nil)
        precondition(TrackMatcher.evaluate(source: source("City (Clean)"),
                                           candidate: imported("City (Explicit)")).rejectReason == .versionMismatch)
        precondition(TrackMatcher.evaluate(source: source("Flight, Pt. 2"),
                                           candidate: imported("Flight Part.2")).rejectReason == nil)
        precondition(TrackMatcher.evaluate(source: source("Song", ["小夏"]),
                                           candidate: imported("Song", "角色（CV：小夏）")).rejectReason == nil)
        precondition(TrackMatcher.evaluate(source: source("Song", ["ミツキヨ"]),
                                           candidate: imported("Song", "Mitsukiyo")).rejectReason == nil)
        let aliased = SourceTrack(title: "Night", aliases: ["夜曲"], artists: ["Group"], durationMs: 180000)
        precondition(TrackMatcher.evaluate(source: aliased, candidate: imported("夜曲")).rejectReason == nil)
        let artistAlias = try PlaylistOutParser.parseResponse(Data(#"""
            {"name":"Aliases","tracks":[{"name":"Song","artists":[{"name":"小夏","alias":["Summer"]}]}]}
            """#.utf8)).tracks[0]
        precondition(artistAlias.artists == ["小夏"])
        precondition(TrackMatcher.evaluate(source: artistAlias, candidate: imported("Song", "Summer")).rejectReason == nil)
        let translations = [imported("晚风 Evening Wind", id: "a"), imported("晚风 Other Wind", id: "b")]
        guard case .unmatched = TrackMatcher.bestMatch(for: wind, among: translations) else {
            preconditionFailure("Ambiguous translations should not be written to a playlist")
        }
        let ranked = translations + [imported("晚风", delta: 3900, album: "Other", id: "far"),
                                     imported("晚风", delta: 10, id: "exact")]
        guard case .matched(let best, _, _) = TrackMatcher.bestMatch(for: wind, among: ranked),
              best.catalogId == "exact" else { preconditionFailure("Prefer direct, close matches") }
        let editions = ["City (Clean)", "City (Explicit)"]
        precondition(PlaylistImporter.deduplicateSourceTracks(editions.map { source($0) }).unique.count == 2)
        precondition(PlaylistImporter.deduplicateMatchedCandidates(editions.map { imported($0, id: $0) }).unique.count == 2)

        // 5. ISRC 快速通道、单次查询容错、三层去重与空目标不建歌单。
        struct FakeImportBackend: PlaylistImportBackend {
            let isrcByCode: [String: [CatalogCandidate]]
            let catalogByQuery: [String: [CatalogCandidate]]
            let failQueries: Set<String>
            let existing: ExistingTrackIndex
            let recordFavorites: @Sendable ([String]) -> Void
            let recordCreate: @Sendable (String, [String]) -> Void
            let recordAppend: @Sendable (String, [String]) -> Void
            var failFavoriteWriteMessage: String? = nil
            var failAppendWriteMessage: String? = nil

            func lookupByISRC(_ isrc: String) async throws -> [CatalogCandidate] {
                return isrcByCode[isrc] ?? []
            }

            func searchCatalog(query: String, limit: Int) async throws -> [CatalogCandidate] {
                if failQueries.contains(query) {
                    throw URLError(.timedOut)
                }
                return catalogByQuery[query] ?? []
            }

            func existingFavoritesIndex(candidateCatalogIDs: [String]) async throws -> ExistingTrackIndex {
                return existing
            }

            func addToFavorites(
                candidates: [CatalogCandidate],
                onProgress: @Sendable (Int, String) -> Void
            ) async throws -> BatchWriteResult {
                if let failureMessage = failFavoriteWriteMessage {
                    return BatchWriteResult(
                        succeededCount: 0,
                        failed: candidates.map { FailedWriteEntry(candidate: $0, message: failureMessage) }
                    )
                }
                recordFavorites(candidates.map(\.catalogId))
                var processed = 0
                for candidate in candidates {
                    processed += 1
                    onProgress(processed, candidate.title)
                }
                return BatchWriteResult(succeededCount: candidates.count, failed: [])
            }

            func createPlaylistAndAdd(
                name: String,
                description: String,
                candidates: [CatalogCandidate],
                onProgress: @Sendable (Int, String) -> Void
            ) async throws -> PlaylistWriteResult {
                recordCreate(name, candidates.map(\.catalogId))
                var processed = 0
                for candidate in candidates {
                    processed += 1
                    onProgress(processed, candidate.title)
                }
                return PlaylistWriteResult(
                    playlistID: "library-p.created",
                    playlistName: name,
                    succeededCount: candidates.count,
                    failed: []
                )
            }

            func appendToPlaylist(
                playlistID: String,
                candidates: [CatalogCandidate],
                onProgress: @Sendable (Int, String) -> Void
            ) async throws -> BatchWriteResult {
                if let failureMessage = failAppendWriteMessage {
                    return BatchWriteResult(
                        succeededCount: 0,
                        failed: candidates.map { FailedWriteEntry(candidate: $0, message: failureMessage) }
                    )
                }
                recordAppend(playlistID, candidates.map(\.catalogId))
                var processed = 0
                for candidate in candidates {
                    processed += 1
                    onProgress(processed, candidate.title)
                }
                return BatchWriteResult(succeededCount: candidates.count, failed: [])
            }
        }

        let sourceA = SourceTrack(
            sourceId: "1",
            title: "晴天",
            artists: ["周杰伦"],
            album: "叶惠美",
            durationMs: 269000,
            isrc: "TWK970300103"
        )
        let sourceADup = SourceTrack(sourceId: "1", title: "晴天", artists: ["周杰伦"], album: "叶惠美", durationMs: 269000)
        let sourceB = SourceTrack(sourceId: "2", title: "稻香", artists: ["周杰伦"], album: "魔杰座", durationMs: 223000)
        let sourceBDupISRC = SourceTrack(sourceId: "3", title: "稻香 - 纪念版", artists: ["周杰伦"], album: "精选", durationMs: 223100)
        let sourceMiss = SourceTrack(sourceId: "4", title: "完全不存在的曲目xyz", artists: ["无名氏"], durationMs: 180000)

        let candA = CatalogCandidate(catalogId: "id-a", title: "晴天", artistName: "周杰伦", albumTitle: "叶惠美", durationMs: 269000, isrc: "TWK970300103")
        let candB1 = CatalogCandidate(catalogId: "id-b1", title: "稻香", artistName: "周杰伦", albumTitle: "魔杰座", durationMs: 223000, isrc: "ISRC-B")
        let candB2 = CatalogCandidate(catalogId: "id-b2", title: "稻香 - 纪念版", artistName: "周杰伦", albumTitle: "精选", durationMs: 223000, isrc: "isrc-b")

        final class OrderRecorder: @unchecked Sendable {
            var favoriteIDs = [String]()
            var createdIDs = [String]()
            var appendedPlaylistID = ""
            var appendedIDs = [String]()
            var createCallCount = 0
        }
        let recorder = OrderRecorder()

        let importBackend = FakeImportBackend(
            isrcByCode: ["TEST": [CatalogCandidate(catalogId: "wrong-isrc-version", title: "City (Clean)",
                                                   artistName: "Group", isrc: "TEST")]],
            catalogByQuery: ["City Group": [imported("City (Explicit)", id: "explicit")],
                             "晚风 Group": [imported("晚风", "Other", id: "unrelated")],
                             "晚风": [imported("晚风", id: "wind")],
                             "Rain First": [imported("Rain", "Second & Guest", id: "other-lead")]],
            failQueries: [], existing: ExistingTrackIndex(),
            recordFavorites: { _ in preconditionFailure() },
            recordCreate: { _, ids in recorder.createdIDs = ids },
            recordAppend: { _, _ in preconditionFailure() }
        )
        let city = SourceTrack(title: "City (Explicit)", artists: ["Group"], durationMs: 180000, isrc: "TEST")
        let checked = try await PlaylistImporter.run(
            playlist: ParsedPlaylist(playlistId: "versions", name: "录音", declaredTrackCount: 3,
                                     tracks: [city, wind, guest], isTruncated: false),
            target: .newPlaylist(name: "录音", description: ""), backend: importBackend)
        precondition(recorder.createdIDs == ["explicit", "wind"] && checked.unmatched.map(\.track) == [guest])
        recorder.createCallCount = 0
        recorder.createdIDs = []

        let fakeBackend = FakeImportBackend(
            isrcByCode: ["TWK970300103": [candA]],
            catalogByQuery: [
                "稻香": [candB1],
                "稻香 - 纪念版 周杰伦": [candB2],
            ],
            // 模拟带歌手检索词超时，验证自动回退到纯歌名检索仍可命中。
            failQueries: ["稻香 周杰伦"],
            existing: ExistingTrackIndex(isrcs: ["TWK970300103"]),
            recordFavorites: { ids in recorder.favoriteIDs = ids },
            recordCreate: { _, _ in preconditionFailure("Favorites import must not create a playlist") },
            recordAppend: { _, _ in preconditionFailure("Favorites import must not append to a playlist") }
        )
        let favPlaylist = ParsedPlaylist(
            playlistId: "1",
            name: "测试歌单",
            declaredTrackCount: 5,
            tracks: [sourceA, sourceADup, sourceB, sourceBDupISRC, sourceMiss],
            isTruncated: false
        )
        let favReport = try await PlaylistImporter.run(playlist: favPlaylist, target: .favorites, backend: fakeBackend)
        precondition(favReport.sourceDuplicatesCount == 1)
        precondition(favReport.matchDuplicatesCount == 1)
        precondition(favReport.alreadyInTargetCount == 1)
        precondition(favReport.writtenCount == 1)
        precondition(favReport.unmatched.count == 1)

        // 验证“喜爱歌曲”按倒序写入、新歌单按正序写入。
        let orderBackend = FakeImportBackend(
            isrcByCode: ["TWK970300103": [candA]],
            catalogByQuery: ["稻香": [candB1]],
            failQueries: ["稻香 周杰伦"],
            existing: ExistingTrackIndex(),
            recordFavorites: { ids in recorder.favoriteIDs = ids },
            recordCreate: { _, ids in
                recorder.createCallCount += 1
                recorder.createdIDs = ids
            },
            recordAppend: { pid, ids in
                recorder.appendedPlaylistID = pid
                recorder.appendedIDs = ids
            }
        )
        let orderPlaylist = ParsedPlaylist(
            playlistId: "order",
            name: "顺序验证",
            declaredTrackCount: 2,
            tracks: [sourceA, sourceB],
            isTruncated: false
        )
        _ = try await PlaylistImporter.run(playlist: orderPlaylist, target: .favorites, backend: orderBackend)
        precondition(recorder.favoriteIDs == ["id-b1", "id-a"])
        _ = try await PlaylistImporter.run(
            playlist: orderPlaylist,
            target: .newPlaylist(name: "顺序验证", description: ""),
            backend: orderBackend
        )
        precondition(recorder.createdIDs == ["id-a", "id-b1"])

        // 全未匹配时不创建空播放列表。
        let emptyReport = try await PlaylistImporter.run(
            playlist: ParsedPlaylist(playlistId: "2", name: "空", declaredTrackCount: 1, tracks: [sourceMiss], isTruncated: false),
            target: .newPlaylist(name: "不应创建", description: ""),
            backend: fakeBackend
        )
        precondition(emptyReport.createdPlaylistID == nil && emptyReport.writtenCount == 0)

        // 验证手动搜索补录单曲行为：与批量导入复用同一套写入后端。
        recorder.favoriteIDs = []
        let singleFav = try await PlaylistImporter.addSingleTrack(
            catalogId: "1440870596",
            title: "勇者",
            target: .favorites,
            existingPlaylistID: nil,
            backend: orderBackend
        )
        precondition(singleFav.createdPlaylistID == nil)
        precondition(recorder.favoriteIDs == ["1440870596"])

        recorder.createCallCount = 0
        recorder.appendedPlaylistID = ""
        recorder.appendedIDs = []
        let singleAppend = try await PlaylistImporter.addSingleTrack(
            catalogId: "1440870597",
            title: "群青",
            target: .newPlaylist(name: "补录歌单", description: ""),
            existingPlaylistID: "library-p.existing",
            backend: orderBackend
        )
        precondition(singleAppend.createdPlaylistID == "library-p.existing")
        precondition(recorder.createCallCount == 0)
        precondition(recorder.appendedPlaylistID == "library-p.existing")
        precondition(recorder.appendedIDs == ["1440870597"])

        recorder.createCallCount = 0
        recorder.createdIDs = []
        let singleCreate = try await PlaylistImporter.addSingleTrack(
            catalogId: "1440870598",
            title: "夜に駆ける",
            target: .newPlaylist(name: "新补录歌单", description: ""),
            existingPlaylistID: nil,
            backend: orderBackend
        )
        precondition(singleCreate.createdPlaylistID == "library-p.created")
        precondition(recorder.createCallCount == 1)
        precondition(recorder.createdIDs == ["1440870598"])

        let failingBackend = FakeImportBackend(
            isrcByCode: [:],
            catalogByQuery: [:],
            failQueries: [],
            existing: ExistingTrackIndex(),
            recordFavorites: { _ in },
            recordCreate: { _, _ in },
            recordAppend: { _, _ in },
            failFavoriteWriteMessage: "模拟喜爱写入失败",
            failAppendWriteMessage: "模拟歌单追加失败"
        )
        var didThrowFavorite = false
        do {
            _ = try await PlaylistImporter.addSingleTrack(
                catalogId: "1440870599",
                title: "失败用例",
                target: .favorites,
                backend: failingBackend
            )
        } catch {
            didThrowFavorite = error.localizedDescription.contains("模拟喜爱写入失败")
        }
        precondition(didThrowFavorite)

        // 验证 q > 2048 前置校验。
        let overlongInput = String(repeating: "a", count: PlaylistOutParser.maxQueryLength + 1)
        var didRejectTooLong = false
        do {
            _ = try PlaylistOutParser.makeRequest(for: overlongInput)
        } catch let error as ShareParseError {
            didRejectTooLong = (error == .inputTooLong)
        }
        precondition(didRejectTooLong)

        // 验证 HTTP 429 + Retry-After 与非播放器故障提示。
        var didCatchRateLimit = false
        do {
            _ = try await PlaylistOutParser.fetchPlaylist(from: "https://music.163.com/playlist?id=1") { _ in
                PlaylistOutParser.FetchResult(statusCode: 429, data: Data(), retryAfterSeconds: 45)
            }
        } catch let error as ShareParseError {
            let desc = error.localizedDescription
            didCatchRateLimit = (error == .rateLimited(45))
                && desc.contains("Playlist Out")
                && desc.contains("45")
                && desc.contains("非播放器故障")
        }
        precondition(didCatchRateLimit)

        // 验证 HTTP 502 上游异常区分。
        var didCatchUpstream = false
        do {
            _ = try await PlaylistOutParser.fetchPlaylist(from: "https://music.163.com/playlist?id=1") { _ in
                PlaylistOutParser.FetchResult(
                    statusCode: 502,
                    data: Data("{\"error\":{\"message\":\"upstream timeout\"}}".utf8)
                )
            }
        } catch let error as ShareParseError {
            let desc = error.localizedDescription
            didCatchUpstream = (error == .upstreamFailure(502, "upstream timeout"))
                && desc.contains("外部 Playlist Out 解析服务或源音乐平台")
        }
        precondition(didCatchUpstream)

        // 验证批量 ISRC 预查仅触发一次且命中后跳过关键词检索。
        final class BatchISRCTracker: @unchecked Sendable {
            var batchCalls = 0
            var searchCalls = 0
            var capturedISRCs = [String]()
        }
        struct BatchISRCBackend: PlaylistImportBackend {
            let tracker: BatchISRCTracker
            let items: [String: [CatalogCandidate]]

            func lookupByISRC(_ isrc: String) async throws -> [CatalogCandidate] {
                preconditionFailure("Expected batch lookupByISRCs to be used instead of per-track lookupByISRC")
            }

            func lookupByISRCs(_ isrcs: [String]) async throws -> [String: [CatalogCandidate]] {
                tracker.batchCalls += 1
                tracker.capturedISRCs = isrcs
                var out = [String: [CatalogCandidate]]()
                for code in isrcs {
                    if let hit = items[code] {
                        out[code] = hit
                    }
                }
                return out
            }

            func searchCatalog(query: String, limit: Int) async throws -> [CatalogCandidate] {
                tracker.searchCalls += 1
                return []
            }

            func existingFavoritesIndex(candidateCatalogIDs: [String]) async throws -> ExistingTrackIndex {
                ExistingTrackIndex()
            }

            func addToFavorites(
                candidates: [CatalogCandidate],
                onProgress: @Sendable (Int, String) -> Void
            ) async throws -> BatchWriteResult {
                BatchWriteResult(succeededCount: candidates.count, failed: [])
            }

            func createPlaylistAndAdd(
                name: String,
                description: String,
                candidates: [CatalogCandidate],
                onProgress: @Sendable (Int, String) -> Void
            ) async throws -> PlaylistWriteResult {
                PlaylistWriteResult(playlistID: "library-p.batch", playlistName: name, succeededCount: candidates.count, failed: [])
            }

            func appendToPlaylist(
                playlistID: String,
                candidates: [CatalogCandidate],
                onProgress: @Sendable (Int, String) -> Void
            ) async throws -> BatchWriteResult {
                BatchWriteResult(succeededCount: candidates.count, failed: [])
            }
        }
        let isrcTracker = BatchISRCTracker()
        let batchCand1 = CatalogCandidate(catalogId: "c1", title: "晴天", artistName: "周杰伦", isrc: "TWK970300103")
        let batchCand2 = CatalogCandidate(catalogId: "c2", title: "七里香", artistName: "周杰伦", isrc: "TWK970400201")
        let batchBackend = BatchISRCBackend(
            tracker: isrcTracker,
            items: ["TWK970300103": [batchCand1], "TWK970400201": [batchCand2]]
        )
        let batchPlaylist = ParsedPlaylist(
            playlistId: "batch",
            name: "批量ISRC",
            declaredTrackCount: 2,
            tracks: [
                SourceTrack(sourceId: "1", title: "晴天", artists: ["周杰伦"], isrc: "twk970300103"),
                SourceTrack(sourceId: "2", title: "七里香", artists: ["周杰伦"], isrc: "TWK970400201"),
            ],
            isTruncated: false
        )
        let batchReport = try await PlaylistImporter.run(playlist: batchPlaylist, target: .favorites, backend: batchBackend)
        precondition(batchReport.writtenCount == 2)
        precondition(isrcTracker.batchCalls == 1)
        precondition(isrcTracker.capturedISRCs == ["TWK970300103", "TWK970400201"])
        precondition(isrcTracker.searchCalls == 0)

        try checkManualImportAddContract()
        print("PlaylistOut parser, track matcher and playlist importer checks passed")
    }

    /// 回归契约检查：确保手动补录与批量导入共用统一写入后端，避免回退到不支持的 PUT 或 REST 反序列化 Playlist.add。
    private static func checkManualImportAddContract() throws {
        let root = URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
        func load(_ relativePath: String) throws -> String {
            let url = root.appendingPathComponent(relativePath)
            guard FileManager.default.fileExists(atPath: url.path) else {
                fputs("FAIL: missing file for contract check: \(relativePath)\n", stderr)
                exit(1)
            }
            return try String(contentsOf: url, encoding: .utf8)
        }

        let catalog = try load("Qt/appstore/MusicKit/Catalog.swift")
        let libraryWrites = try load("Qt/appstore/MusicKit/LibraryWrites.swift")
        let backend = try load("Qt/appstore/MusicKit/AppleMusicImportBackend.swift")
        let engine = try load("Qt/src/Engine.cpp")

        var violations = [String]()
        if catalog.contains("method: String? = nil") || catalog.contains("httpMethod = method") {
            violations.append("Catalog.swift exposes arbitrary HTTP method (e.g. PUT) through MusicDataRequest")
        }
        if libraryWrites.contains("method: \"PUT\"") || libraryWrites.contains("httpMethod = \"PUT\"") {
            violations.append("LibraryWrites.swift falls back to PUT /v1/me/ratings/songs/ which masks /v1/me/favorites errors")
        }
        if !libraryWrites.contains("Catalog.delete(\"/v1/me/ratings/songs/") {
            violations.append("LibraryWrites.swift must unfavorite songs via Catalog.delete(\"/v1/me/ratings/songs/...\")")
        }
        if backend.contains("/v1/me/ratings/songs/") || backend.contains("method: \"PUT\"") {
            violations.append("AppleMusicImportBackend.swift falls back to PUT /v1/me/ratings/songs/")
        }
        if !libraryWrites.contains("/v1/me/library/playlists/") {
            violations.append("LibraryWrites.swift /playlist/tracks add does not append via REST /v1/me/library/playlists/.../tracks before library.add")
        }
        if !libraryWrites.contains("values[\"addToLibrary\"] as? Bool == true") {
            violations.append("LibraryWrites.swift must gate POST /v1/me/library behind the addToLibrary preference")
        }
        if !backend.contains("addFavoriteSongsToLibrary") || !backend.contains("addPlaylistSongsToLibrary") {
            violations.append("AppleMusicImportBackend.swift must gate POST /v1/me/library behind explicit library settings")
        }
        if !libraryWrites.contains("MusicLibraryRequest<Playlist>") || !libraryWrites.contains("library.add(") {
            violations.append("LibraryWrites.swift must retain native MusicLibraryRequest<Playlist> and library.add fallback")
        }
        if !backend.contains("library.add(") || !backend.contains("/v1/me/library/playlists/") {
            violations.append("AppleMusicImportBackend.swift must prefer REST /v1/me/library/playlists/ and retain native library.add fallback")
        }
        if libraryWrites.contains("pid.dropFirst(8)") {
            violations.append("LibraryWrites.swift strips the library- prefix from pid by a fixed length instead of Resources.rawPlaylistID")
        }
        if !libraryWrites.contains("Resources.rawPlaylistID(pid)") {
            violations.append("LibraryWrites.swift /playlist/tracks add does not derive the REST playlist id with Resources.rawPlaylistID")
        }
        if !engine.contains("importAddTrack") {
            violations.append("Engine.cpp addImportSearchTrack does not route through unified importAddTrack backend")
        }
        if !catalog.contains("case \"importAddTrack\":") {
            violations.append("Catalog.swift does not handle importAddTrack")
        }
        if !violations.isEmpty {
            fputs("FAIL: manual import add regression detected:\n- " + violations.joined(separator: "\n- ") + "\n", stderr)
            exit(1)
        }
    }

    /// 验证 prepareToPlay 错误码 6 的切歌竞态与分层恢复契约。
    private static func checkPrepareError6Recovery() async throws {
        let root = URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
        let playbackURL = root.appendingPathComponent("Qt/appstore/MusicKit/Playback.swift")
        let playbackSource = try String(contentsOf: playbackURL, encoding: .utf8)

        var violations = [String]()
        if let loadRange = playbackSource.range(of: "func load(") {
            let afterLoad = playbackSource[loadRange.upperBound...]
            let snippet = String(afterLoad.prefix(240))
            if snippet.contains("stop()") && !snippet.contains("resetSession(stopPlayer: false)") {
                violations.append("Playback.load() clears queue via stop() before replacing queue on track switch")
            }
            if !snippet.contains("resetSession(stopPlayer: false)") {
                violations.append("Playback.load() must call resetSession(stopPlayer: false)")
            }
            if !playbackSource.contains("PlaybackFailure.prepareWithRetry(") {
                violations.append("Playback.load() does not use PlaybackFailure.prepareWithRetry for transient code 6 recovery")
            }
        } else {
            violations.append("Playback.swift missing func load(")
        }
        if !violations.isEmpty {
            fputs("FAIL: prepare error 6 contract violation:\n- " + violations.joined(separator: "\n- ") + "\n", stderr)
            exit(1)
        }

        let directError6 = NSError(domain: "MPMusicPlayerControllerErrorDomain", code: 6)
        let wrappedError6 = NSError(
            domain: "MusicKitErrorDomain",
            code: 99,
            userInfo: [NSUnderlyingErrorKey: directError6]
        )
        let otherError = NSError(domain: "Other", code: 6)
        let catalogOnlyTrack: Object = ["id": "123"]
        let linkedTrack: Object = ["id": "123", "libraryId": "i.pr1"]
        let libraryOnlyTrack: Object = ["id": "library-i.private"]

        precondition(PlaybackFailure.isPrepareError6(directError6))
        precondition(PlaybackFailure.isPrepareError6(wrappedError6))
        precondition(!PlaybackFailure.isPrepareError6(otherError))
        precondition(PlaybackFailure.canRetryCatalog(wrappedError6, track: linkedTrack))

        precondition(
            PlaybackFailure.prepareRetrySteps(for: directError6, track: catalogOnlyTrack)
                == [.reinstallCurrent(delayMs: 150), .refreshCatalog(delayMs: 350, preferNativeCatalog: true)]
        )
        precondition(
            PlaybackFailure.prepareRetrySteps(for: directError6, track: linkedTrack)
                == [.refreshCatalog(delayMs: 150, preferNativeCatalog: false),
                    .refreshCatalog(delayMs: 350, preferNativeCatalog: true)]
        )
        precondition(
            PlaybackFailure.prepareRetrySteps(for: directError6, track: libraryOnlyTrack)
                == [.reinstallCurrent(delayMs: 150), .refreshLibrary(delayMs: 350)]
        )
        precondition(PlaybackFailure.prepareRetrySteps(for: otherError, track: catalogOnlyTrack).isEmpty)

        // 场景 1：纯目录歌曲瞬态 code=6，首次 reinstallCurrent 后恢复。
        var calls = 0
        var recordedSteps = [PlaybackFailure.PrepareRetryAction]()
        var sleeps = [Int]()
        try await PlaybackFailure.prepareWithRetry(
            track: catalogOnlyTrack,
            sleep: { sleeps.append($0) },
            prepare: {
                calls += 1
                if calls == 1 {
                    throw directError6
                }
            },
            applyStep: { recordedSteps.append($0) }
        )
        precondition(calls == 2 && sleeps == [150] && recordedSteps == [.reinstallCurrent(delayMs: 150)])

        // 场景 2：纯目录歌曲缓存失效连续两次 code=6，第二次 refreshCatalog(preferNativeCatalog: true) 恢复。
        calls = 0
        recordedSteps = []
        sleeps = []
        try await PlaybackFailure.prepareWithRetry(
            track: catalogOnlyTrack,
            sleep: { sleeps.append($0) },
            prepare: {
                calls += 1
                if calls <= 2 {
                    throw directError6
                }
            },
            applyStep: { recordedSteps.append($0) }
        )
        precondition(
            calls == 3
                && sleeps == [150, 350]
                && recordedSteps == [.reinstallCurrent(delayMs: 150),
                                     .refreshCatalog(delayMs: 350, preferNativeCatalog: true)]
        )

        // 场景 3：带 libraryId 歌曲嵌套 code=6，切换目录源后恢复。
        calls = 0
        recordedSteps = []
        try await PlaybackFailure.prepareWithRetry(
            track: linkedTrack,
            sleep: { _ in },
            prepare: {
                calls += 1
                if calls == 1 {
                    throw wrappedError6
                }
            },
            applyStep: { recordedSteps.append($0) }
        )
        precondition(calls == 2 && recordedSteps == [.refreshCatalog(delayMs: 150, preferNativeCatalog: false)])

        // 场景 4：非 code=6 错误不重试，直接抛出 PlaybackFailure(stage: .prepare)。
        calls = 0
        recordedSteps = []
        do {
            try await PlaybackFailure.prepareWithRetry(
                track: catalogOnlyTrack,
                sleep: { _ in },
                prepare: {
                    calls += 1
                    throw otherError
                },
                applyStep: { recordedSteps.append($0) }
            )
            preconditionFailure("Expected non-code-6 error to throw")
        } catch let failure as PlaybackFailure {
            precondition(failure.stage == .prepare && failure.code == 6 && calls == 1 && recordedSteps.isEmpty)
        }

        // 场景 5：重试途中取消，必须立即抛出 CancellationError。
        do {
            try await PlaybackFailure.prepareWithRetry(
                track: catalogOnlyTrack,
                sleep: { _ in throw CancellationError() },
                prepare: { throw directError6 },
                applyStep: { _ in preconditionFailure("Cancelled retry must not apply step") }
            )
            preconditionFailure("Expected CancellationError")
        } catch is CancellationError {
        }

        // 场景 6：所有重试耗尽仍为 code=6，抛出 PlaybackFailure(stage: .prepare, code: 6)。
        calls = 0
        recordedSteps = []
        do {
            try await PlaybackFailure.prepareWithRetry(
                track: catalogOnlyTrack,
                sleep: { _ in },
                prepare: {
                    calls += 1
                    throw directError6
                },
                applyStep: { recordedSteps.append($0) }
            )
            preconditionFailure("Expected exhausted retries to throw")
        } catch let failure as PlaybackFailure {
            precondition(failure.stage == .prepare && failure.code == 6 && calls == 3 && recordedSteps.count == 2)
        }

        print("MusicKit prepare error 6 recovery checks passed")
    }
}
