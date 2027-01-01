import Foundation

#if RHINE_NATIVE_IMPORT_CHECKS
// 离线编译 iOS 导入分支。系统新建已成功，原生查询仍查不到歌单，追加每次返回一个新版本。
struct Playlist {
    struct ID { let rawValue: String }
    let id = ID(rawValue: "p.delayed")
    let revision: Int
}

struct MusicLibrary {
    static let shared = MusicLibrary()
    static var appended: [Int] = []
    func createPlaylist(name: String, description: String) async throws -> Playlist {
        Playlist(revision: 0)
    }
    func add(_ song: String, to playlist: Playlist) async throws -> Playlist {
        Self.appended.append(playlist.revision)
        return Playlist(revision: playlist.revision + 1)
    }
}

enum LibraryWrites {
    static func recordCreation(_ playlist: Playlist) {}
    static func nativePlaylist(_ id: String) async throws -> Playlist? { nil }
    static func song(_ id: String) async throws -> String { id }
}

enum Catalog {
    static func countryCode() async throws -> String { throw MusicFailure.invalid }
    static func fetch(_ path: String, _ params: [String: String] = [:], post: Bool = false,
                      cacheSongs: Bool = true, body: Object? = nil) async throws -> Object {
        throw MusicFailure.invalid
    }
}

@main
struct NativeImportChecks {
    @MainActor static func scope(_ key: String, _ begin: Bool) {
        key.withCString { rhineMusicImportScope($0, begin) }
    }

    static func append(_ key: String, _ id: String, _ song: String) async throws {
        _ = try await AppleMusicImportBackend.perform("appendNative",
            ["importID": key, "playlistID": id, "ids": [song]])
    }

    static func rejected(_ key: String, _ id: String) async throws {
        do {
            try await append(key, id, "103")
        } catch MusicFailure.invalid {
            return
        }
        throw MusicFailure.invalid
    }

    static func main() async {
        do {
            scope("a", true)
            let created = try await AppleMusicImportBackend.perform("create", ["importID": "a", "name": "Fixture"])
            guard let id = created as? String, id == "library-p.delayed" else { throw MusicFailure.invalid }
            try await append("a", id, "101")
            scope("b", true)
            try await rejected("b", id)
            try await rejected("a", "library-p.other")
            scope("b", false)
            try await append("a", id, "102")
            scope("a", false)
            try await rejected("a", id)
            guard MusicLibrary.appended == [0, 1], AppleMusicImportBackend.scopes.isEmpty
            else { throw MusicFailure.invalid }
            print("iOS import retained the created playlist and its updates")
        } catch {
            print("Native append failed while the created playlist was still synchronizing")
            exit(1)
        }
    }
}
#else
@main
struct MusicKitChecks {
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
        precondition((detail[1] as! [Object]).map { $0.text("id") } == ["101", "101"])
        let playlists = try await service.perform("userPlaylists", []) as! Object
        let favorites = (playlists["items"] as! [Object]).first { $0["hasGlobalId"] as? Bool == true }!
        precondition(favorites.text("title") == "Favorite Songs")
        let empty = try await service.perform("detail", [favorites]) as! [Any]
        precondition((empty[1] as! [Object]).isEmpty)
        _ = try await service.perform("mutate", ["/like", ["id": "101", "like": true] as Object])
        let states = try await service.perform("likedState", [["101"]]) as! Object
        precondition(states.text("101") == "subscribed")
        let library = try await service.perform("likedSongs", [0]) as! Object
        let flags = library.object("favoriteStates")
        precondition(flags.text("101") == "subscribed" && flags.text("102") == "not-subscribed")
        let updated = try await service.perform("detail", [favorites]) as! [Any]
        precondition((updated[1] as! [Object]).map { $0.text("id") } == ["101"])
        // 取消喜爱只改变个人标记，不得从资料库删除歌曲。
        let removed = try await service.perform("mutate", ["/like", ["id": "101", "like": false] as Object]) as! Object
        precondition(removed.text("state") == "not-subscribed")
        let afterRemoval = try await service.perform("detail", [favorites]) as! [Any]
        precondition((afterRemoval[1] as! [Object]).isEmpty)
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

    // 与社区版加载同一个离线样本。输出原始结果，独立的测试驱动负责对照固定预期。
    static func captureBaseline(_ directory: URL) throws {
        let source = URL(fileURLWithPath: "Qt/tests/apple-music/MockLibrary.json")
        let fixture = try JSONSerialization.jsonObject(with: Data(contentsOf: source)) as! Object
        let rows = fixture.rows
        func save(_ name: String, _ object: Object) throws {
            let data = try JSONSerialization.data(withJSONObject: object, options: [.sortedKeys])
            try data.write(to: directory.appendingPathComponent("native." + name + ".json"))
        }
        try save("contract", [
            "items": rows.compactMap(Resources.item),
        ])
        func measure(_ name: String, _ batch: Int, _ operation: () -> Bool) throws {
            var samples = [UInt64]()
            for round in -1..<101 {
                let start = DispatchTime.now().uptimeNanoseconds
                for _ in 0..<batch { precondition(operation()) }
                let elapsed = DispatchTime.now().uptimeNanoseconds - start
                if round >= 0 { samples.append(elapsed) }
            }
            try save(name, ["batch": batch, "ns": samples])
        }
        try measure("normalize", 100) { Resources.item(rows[0])?.text("albumID") == "9002" }
        // 使用真实资料库分页转换。游标按原始行数推进，不能因为过滤占位歌曲而提前结束。
        for count in [0, 1, 49, 50, 51, 100, 101, 1000, 10000] {
            let input = (0..<count).map { rows[$0 % 2] }
            let page = try Resources.page(["data": input])
            precondition(page["rawCount"] as? Int == count)
            precondition((page["items"] as! [Object]).map { $0.text("id") } == input.map { $0.text("id") })
        }
        let filtered = try Resources.page(["data": [rows[6], rows[1]], "next": "/next"], offset: 50)
        precondition(filtered["rawCount"] as? Int == 2 && filtered["more"] as? Bool == true)
        precondition((filtered["items"] as! [Object]).count == 2)
        try save("filtered", filtered)
    }

#if RHINE_PLAYLIST_EDIT
    // 用真实的目录分页和字段投影，只替换网络读取，禁止访问用户资料库。
    static func checkCatalogRequests() async throws {
        let regular: Object = ["canEdit": true, "name": "Favorite Songs"]
        let favorite: Object = [
            "name": "喜爱的歌曲", "canEdit": false, "isPublic": false, "hasCatalog": true,
            "playParams": ["globalId": "pl.1"],
        ]
        let cases: [(String, String, Object, Bool, Bool)] = [
            ("album", "library-l.1", regular, false, false),
            ("playlist", "library-p.1", regular, false, false),
            ("playlist", "pl.1", favorite, false, false),
            ("playlist", "library-p.1", favorite, false, true),
            ("playlist", "library-p.1", [:], true, true),
        ]
        var failures = 0
        for (kind, id, attributes, confirmed, includeCatalog) in cases {
            let reference: Object = ["kind": kind, "id": id, "appleFavorites": confirmed]
            let path = try Resources.location(kind, id, catalog: "/v1/catalog/us")
            let type = (id.hasPrefix("library-") ? "library-" : "") + kind + "s"
            let raw = id.replacingOccurrences(of: "library-", with: "")
            let next = path + "/tracks?offset=1"
            var calls = [(String, [String: String])]()
            let result = try await Catalog.detail(reference, "/v1/catalog/us") { url, params in
                calls.append((url, params))
                if url == path {
                    return ["data": [["id": raw, "type": type, "attributes": attributes]]]
                }
                let row: Object = ["id": "101", "type": "songs", "attributes": ["name": "Mock"]]
                if url == path + "/tracks" {
                    return ["data": [row], "next": next]
                }
                guard url == next else { throw MusicFailure.invalid }
                return ["data": [row]]
            }
            let params = includeCatalog ? ["include": "catalog"] : [:]
            guard calls.count == 3, calls[0].1.isEmpty, calls[1].1 == params, calls[2].1.isEmpty,
                  (result[1] as? [Object])?.count == 2 else {
                print("Unexpected catalog relationship or paging", kind, id, calls)
                failures += 1
                continue
            }
        }
        // 某些响应只有总数，没有 next。分页依据未过滤的原始行数，保留重复歌曲和请求参数。
        for total in [0, 1, 49, 50, 51, 100, 101, 1000, 10000] {
            var offsets = [Int]()
            let result = try await Catalog.all("/v1/me/library/playlists/p.1/tracks", ["include": "catalog"]) {
                path, params in
                let offset = Int(params["offset"] ?? "0") ?? -1
                guard path == "/v1/me/library/playlists/p.1/tracks", params["include"] == "catalog",
                      offset == offsets.count * 50, offset <= total else { throw MusicFailure.invalid }
                offsets.append(offset)
                let rows = Array(repeating: ["id": "101", "type": "songs"], count: min(50, total - offset))
                // 首批之后服务可同时省略 total 和 next。
                return offset == 0 ? ["data": rows, "meta": ["total": total]] : ["data": rows]
            }
            if result.count != total || offsets.count != max(1, (total + 49) / 50) {
                print("Incomplete MusicKit pagination", total, result.count, offsets.count)
                failures += 1
            }
        }
        var calls = 0
        do {
            _ = try await Catalog.all("/v1/me/library/playlists") { path, _ in
                calls += 1
                guard calls <= 2 else { throw MusicFailure.invalid }
                return ["data": [["id": "101"]], "next": path]
            }
            failures += 1
        } catch {
            if calls != 1 {
                failures += 1
            }
        }
        // 不能让一个错误的总数触发空页循环，也不能缓存截断的曲目列表。
        var emptyReads = 0
        do {
            _ = try await Catalog.all("/v1/me/library/playlists") { _, _ in
                emptyReads += 1
                guard emptyReads == 1 else { throw MusicFailure.invalid }
                return ["data": [Object](), "meta": ["total": 100]]
            }
            failures += 1
        } catch {
            if emptyReads != 1 {
                failures += 1
            }
        }
        for status in [200, 201, 204] {
            try Catalog.validate(status)
        }
        for status in [400, 401, 403, 404, 422, 429, 500, 503] {
            do {
                try Catalog.validate(status)
                failures += 1
            } catch {
                if (error as? Catalog.HTTPFailure)?.status != status {
                    print("Lost MusicKit response status", status)
                    failures += 1
                }
            }
        }
        guard failures == 0 else { throw MusicFailure.invalid }
        print("MusicKit request fields, paging and error propagation passed")
    }
#endif

    static func main() async throws {
        if CommandLine.arguments.count == 3 && CommandLine.arguments[1] == "--baseline" {
            try captureBaseline(URL(fileURLWithPath: CommandLine.arguments[2]))
            return
        }
#if USE_MUSICKIT_MOCK
        try await checkMock()
#endif
#if RHINE_PLAYLIST_EDIT
        try await checkCatalogRequests()
#endif
        checkQueueUpdates()
        try await checkPrepareError6Recovery()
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
        precondition(song.text("id") == "123" && song.text("kind") == "song")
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
#if RHINE_PLAYLIST_EDIT
        // 使用实际 Swift/C 交界向公共层传递 REST、资料库和原生条目标识。
        let native = [["i.keep"], ["i.linked"]]
        let remoteOrder: [Object] = [
            ["type": "library-songs", "id": "i.keep"],
            ["type": "library-songs", "id": "i.linked", "relationships": ["catalog": ["data": [counterpart]]]],
        ]
        let originalOrder = ["library-i.keep", "456"]
        func reorder(_ order: [String], _ rows: [Object], _ local: [[String]],
                     _ expected: [String]? = nil) -> [Int]? {
            try? Resources.editIndices("reorder", values: ["expected": expected ?? originalOrder, "ids": order],
                entries: local, serverTracks: rows)
        }
        let reversed = Array(originalOrder.reversed())
        precondition(reorder(reversed, remoteOrder, native) == [1, 0])
        precondition(reorder(["library-i.linked", "library-i.keep"], remoteOrder, native,
            ["library-i.keep", "library-i.linked"]) == [1, 0])
        precondition(reorder(reversed, Array(remoteOrder.reversed()), native) == nil)
        precondition(reorder(reversed, remoteOrder, Array(native.reversed())) == nil)
        precondition(reorder(reversed, [remoteOrder[0]], native) == nil)
        precondition(reorder(["456", "456"], remoteOrder, native) == nil)
        precondition(reorder(["456", "789"], remoteOrder, native) == nil)
        precondition(reorder(reversed, remoteOrder, [["i.keep", "456"], ["i.linked"]]) == nil)
        func remove(_ rows: [Object], _ local: [[String]], _ song: String, _ library: String = "") -> [Int]? {
            try? Resources.editIndices("remove", values: ["tracks": song, "libraryId": library],
                entries: local, serverTracks: rows)
        }
        precondition(remove(remoteOrder, native, linked.text("id"), linked.text("libraryId")) == [0])
        let server: [Object] = [["type":"library-songs", "id": "i.keep"], ["type":"library-songs",
            "id": "i.linked", "attributes": ["playParams": ["catalogId": "456"]]]]
        precondition(remove(server, [["i.keep"], ["456"]], "library-i.linked") == [0])
        precondition(remove(Array(server.reversed()), native, "456", "i.linked") == nil)
        precondition(remove([server[0]], native, "456", "i.linked") == nil)
        precondition(remove([server[1], server[1]], [["456"], ["i.linked"]], "456", "i.linked") == nil)
        precondition(remove([server[0], server[1], server[0]], [["i.keep"],["456"],["i.keep"]], "i.keep") == nil)
        precondition(remove([server[0], server[1]], [["i.keep"],[]], "i.keep") == nil)
        precondition(remove([server[0], server[1], server[0]], [["i.keep"],["456"],["i.keep"]], "456") == [0,2])
        precondition(remove([server[1]], [["456"]], "456") == [])
        print("MusicKit Swift and C++ playlist edit checks passed")
#endif
        precondition(linked.text("cover") == "https://is1-ssl.mzstatic.com/sample/1024x1024bb.jpg")
        let local = Resources.item(["type": "library-songs", "id": "i.private", "attributes": ["name": "导入"]])!
        let marker: Object = ["type": "library-songs", "id": "i.marker",
            "attributes": ["name": "标题", "durationInMillis": 1086] as Object]
        precondition(Resources.item(marker)?["emptyImport"] as? Bool == true)
        let playable: Object = ["type": "library-songs", "id": "i.real",
            "attributes": ["name": "标题", "durationInMillis": 1086, "playParams": ["id": "i.real"]] as Object]
        precondition(Resources.item(playable)?["emptyImport"] as? Bool == false)
        var emptyArtwork = marker
        emptyArtwork["attributes"] = ["name": "标题", "durationInMillis": 1086, "artwork": ["url": ""]] as Object
        precondition(Resources.item(emptyArtwork)?["emptyImport"] as? Bool == true)
        var imported = marker
        imported["attributes"] = ["name": "标题", "durationInMillis": 180000] as Object
        precondition(Resources.item(imported) != nil)
        let filtered = try Resources.page(["data": [marker, playable], "next": "more"])
        precondition(filtered["more"] as? Bool == true)
        precondition(filtered["rawCount"] as? Int == 2 && (filtered["items"] as? [Object])?.count == 2)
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
#endif
