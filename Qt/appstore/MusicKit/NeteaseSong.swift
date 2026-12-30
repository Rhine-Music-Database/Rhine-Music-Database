import Foundation

/// Only public recording metadata participates in lookup. Never send a library ID or Apple token.
actor NeteaseSong {
    typealias Fetch = (URLRequest) async throws -> Data?
    private let get: Fetch
    private struct Match {
        let token = UUID()
        let ids: [String]
        let remainingQueries: [String]
    }
    private var matches = [Recording: Match]()
    private struct Search {
        let id: UUID
        let task: Task<Void, Never>
        var waiters: [UUID: CheckedContinuation<Match, Error>]
    }
    private var searches = [Recording: Search]()
    private let now: () -> TimeInterval
    private var blockedUntil: TimeInterval = 0

    struct RateLimit: LocalizedError {
        var errorDescription: String? { "网易云音乐请求受限，请稍后重试" }
        static func applies(_ code: Int?) -> Bool { code == 405 || code == 406 || code == 429 }
    }

    init(get: @escaping Fetch = LyricSources.fetch) {
        self.init(now: { ProcessInfo.processInfo.systemUptime }, get: get)
    }

    init(now: @escaping () -> TimeInterval, get: @escaping Fetch) {
        self.now = now
        self.get = get
    }

    private typealias Recording = TrackMatcher.Recording

    private static func rank(_ source: Recording, _ song: Object) -> TrackMatcher.Rank? {
        try? TrackMatcher.rank(source, Recording(song)).get()
    }

    static func sameRecording(_ track: Object, candidate: Object) -> Bool {
        rank(Recording(track), candidate) != nil
    }

    private static func number(_ value: Any?) -> String {
        let text = value as? String ?? (value as? NSNumber)?.stringValue ?? ""
        return !text.isEmpty && text.count <= 20 && text.allSatisfy { $0.isASCII && $0.isNumber } ? text : ""
    }

    private func api(_ path: String, _ params: [String: String]) async throws -> Object {
        try Task.checkCancellation()
        var url = URLComponents(string: "https://music.163.com/api/" + path)!
        url.queryItems = params.sorted { $0.key < $1.key }.map { URLQueryItem(name: $0.key, value: $0.value) }
        url.percentEncodedQuery = url.percentEncodedQuery?.replacingOccurrences(of: "+", with: "%2B")
        guard let target = url.url else { throw MusicFailure.invalid }
        guard now() >= blockedUntil else { throw RateLimit() }
        do {
            guard let data = try await get(LyricSources.request(target)),
                  let body = try JSONSerialization.jsonObject(with: data) as? Object else {
                throw MusicFailure.message("网易云音乐暂不可用，请重试")
            }
            try Task.checkCancellation()
            if RateLimit.applies(body["code"] as? Int) { throw RateLimit() }
            guard body["code"] == nil || body["code"] as? Int == 200 else {
                throw MusicFailure.message("网易云音乐暂不可用，请重试")
            }
            return body
        } catch let error as RateLimit {
            blockedUntil = now() + 60
            throw error
        }
    }

    private func search(_ track: Recording, queries: [String], excluding: [String] = []) async throws -> Match {
        var found = [String: TrackMatcher.Rank]()
        var ordered = [String]()
        var inferredTitles = Set<String>()
        var failure: Error?
        var remaining = queries[...]
        while let query = remaining.popFirst() {
            do {
                let body = try await api("search/get/web", ["s": query, "type": "1", "limit": "30", "offset": "0"])
                let result = body.object("result")
                guard let songs = result["songs"] as? [Object] else {
                    if result["songCount"] as? Int == 0 { continue }
                    throw MusicFailure.message("网易云搜索暂不可用")
                }
                for song in songs.prefix(30) {
                    let id = Self.number(song["id"])
                    guard !id.isEmpty, !excluding.contains(id), let score = Self.rank(track, song) else { continue }
                    if let old = found[id] {
                        if !score.precedes(old) { continue }
                    } else {
                        ordered.append(id)
                    }
                    found[id] = score
                }
                // Two different translations of one short name can describe different
                // recordings. Keep duplicate releases, but never choose a fragment by order.
                inferredTitles.formUnion(found.values.compactMap(\.inferredTitle))
                if inferredTitles.count > 1 {
                    ordered.removeAll { found[$0]?.inferredTitle != nil }
                    found = found.filter { $0.value.inferredTitle == nil }
                }
                if found.values.contains(where: { $0.tier >= 2 }) { break }
            } catch is CancellationError {
                throw CancellationError()
            } catch let error as RateLimit {
                throw error
            } catch {
                try Task.checkCancellation()
                failure = error
            }
        }
        if found.isEmpty, let failure { throw failure }
        // Preserve the service's relevance order when the metadata cannot break a tie.
        let ranked = ordered.sorted { found[$0]!.precedes(found[$1]!) }
        return Match(ids: Array(ranked.prefix(3)), remainingQueries: Array(remaining))
    }

    // The overview requests wiki and hot comments together. Share one search and cache only positive IDs.
    private func match(_ track: Object, refresh: Bool = false) async throws -> Match {
        guard track.text("provider") == "apple", track.text("kind") == "song" else { throw MusicFailure.invalid }
        try Task.checkCancellation()
        let key = Recording(track)
        if refresh { matches[key] = nil }
        if let cached = matches[key] { return cached }
        let waiter = UUID()
        let result: Match = try await withTaskCancellationHandler {
            try await withCheckedThrowingContinuation { continuation in
                if searches[key] != nil {
                    searches[key]?.waiters[waiter] = continuation
                    return
                }
                let id = UUID()
                let task = Task {
                    do {
                        let match = try await search(key, queries: key.queries)
                        finish(key, id, .success(match))
                    } catch {
                        finish(key, id, .failure(error))
                    }
                }
                searches[key] = Search(id: id, task: task, waiters: [waiter: continuation])
            }
        } onCancel: {
            Task { await self.cancel(key, waiter) }
        }
        try Task.checkCancellation()
        return result
    }

    private func cancel(_ key: Recording, _ waiter: UUID) {
        guard let continuation = searches[key]?.waiters.removeValue(forKey: waiter) else { return }
        if searches[key]?.waiters.isEmpty == true { searches.removeValue(forKey: key)?.task.cancel() }
        continuation.resume(throwing: CancellationError())
    }

    private func finish(_ key: Recording, _ id: UUID, _ result: Result<Match, Error>) {
        guard searches[key]?.id == id, let search = searches.removeValue(forKey: key) else { return }
        if case let .success(match) = result, !match.ids.isEmpty {
            if matches.count >= 128 { matches.removeAll() }
            matches[key] = match
        }
        for waiter in search.waiters.values { waiter.resume(with: result) }
    }

    func clearMatches() {
        matches.removeAll()
        for search in searches.values {
            search.task.cancel()
            for waiter in search.waiters.values { waiter.resume(throwing: CancellationError()) }
        }
        searches.removeAll()
    }

    func lyrics(_ track: Object, refresh: Bool = false) async throws -> Object? {
        let initial = try await match(track, refresh: refresh)
        let key = Recording(track)
        var resolved = false
        defer {
            if !resolved && !Task.isCancelled && matches[key]?.token == initial.token { matches[key] = nil }
        }
        var candidates = initial.ids[...]
        var failure: Error?
        // A single/compilation may have no timed lyrics. Only then broaden the search once.
        var broaden = !initial.remainingQueries.isEmpty
        while !candidates.isEmpty || broaden {
            if candidates.isEmpty {
                broaden = false
                let extra = try await search(key, queries: initial.remainingQueries, excluding: initial.ids)
                candidates = extra.ids[...]
            }
            guard let id = candidates.popFirst() else { break }
            do {
                let body = try await api("song/lyric", ["id": id, "lv": "-1", "kv": "-1", "tv": "-1"])
                guard body["nolyric"] as? Bool != true, body["uncollected"] as? Bool != true else { continue }
                let lrc = body.object("lrc").text("lyric")
                if var doc = LyricFormats.lrc(lrc, plain: "", translation: body.object("tlyric").text("lyric"), source: "netease") {
                    resolved = true
                    doc["sourceTrackId"] = id
                    return doc
                }
            } catch is CancellationError {
                throw CancellationError()
            } catch let error as RateLimit {
                throw error
            } catch {
                try Task.checkCancellation()
                failure = error
            }
        }
        if let failure { throw failure }
        return nil
    }

    func wiki(_ track: Object) async throws -> String {
        let empty = "暂无歌曲百科。基础歌曲信息仍可查看。"
        guard let id = try await match(track).ids.first else { return empty }
        let body = try await api("song/play/about/block/page", ["songId": id])
        guard let blocks = body.object("data")["blocks"] as? [Object] else {
            throw MusicFailure.message("网易云音乐百科暂不可用")
        }
        let basic = blocks.first { $0.text("code") == "SONG_PLAY_ABOUT_SONG_BASIC" }
        let fields = ["songTag", "songBizTag", "language", "bpm", "songAward", "entertainment", "songAuthor"]
        func title(_ row: Object) -> String {
            row.object("uiElement").object("mainTitle").text("title").trimmingCharacters(in: .whitespacesAndNewlines)
        }
        var lines = [String]()
        for field in basic?["creatives"] as? [Object] ?? [] where fields.contains(field.text("creativeType")) {
            var values = (field["resources"] as? [Object] ?? []).map(title).filter { !$0.isEmpty }
            if values.isEmpty {
                let links = field.object("uiElement")["textLinks"] as? [Object] ?? []
                values = links.map { $0.text("text") }.filter { !$0.isEmpty }
            }
            if !title(field).isEmpty && !values.isEmpty { lines.append(title(field) + "：" + values.joined(separator: " / ")) }
        }
        return lines.isEmpty ? empty : lines.joined(separator: "\n") + "\n来源：网易云音乐百科"
    }

    func comments(_ args: [Any], replies: Bool) async throws -> Object {
        guard args.count == 5, let track = args[0] as? Object else { throw MusicFailure.invalid }
        guard let id = try await match(track).ids.first else { return ["comments": [], "hasMore": false] }
        let thread = "R_SO_4_" + id
        let body: Object
        if replies {
            let parent = Self.number(args[2])
            let time = Self.number(args[3])
            guard !parent.isEmpty else { throw MusicFailure.invalid }
            body = try await api("resource/comment/floor/get", [
                "threadId": thread, "parentCommentId": parent, "limit": "20", "time": time.isEmpty ? "-1" : time
            ])
        } else {
            guard let page = args[3] as? Int, (0...100000).contains(page) else { throw MusicFailure.invalid }
            let hot = args[2] as? String == "hot"
            let cursor = args[4] as? String ?? ""
            body = try await api("v2/resource/comments", [
                "threadId": thread, "pageNo": String(page + 1), "pageSize": "20", "showInner": "true",
                "sortType": hot ? "2" : "3", "cursor": cursor.isEmpty ? (hot ? "normalHot#0" : "0") : cursor
            ])
        }
        let data = body.object("data")
        guard let rows = data["comments"] as? [Object] else { throw MusicFailure.message("网易云评论暂不可用") }
        let cursor = data.text("cursor").isEmpty ? Self.number(data["cursor"]) : data.text("cursor")
        let time = Self.number(data["time"])
        let next = replies ? time : cursor
        let previous = args[replies ? 3 : 4] as? String
        return ["comments": rows.map(Self.comment), "totalCount": data["totalCount"] as? Int ?? 0,
                "hasMore": data["hasMore"] as? Bool == true && !rows.isEmpty && !next.isEmpty && next != previous,
                "cursor": cursor, "time": time]
    }

    // Forward only fields used by CommentsController. Apple artwork hosts remain unchanged.
    private static func comment(_ row: Object) -> Object {
        func item(_ value: Object) -> Object {
            var content = value.text("content")
            if content.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty &&
               (!value.text("contentPicUrl").isEmpty || value["contentStickerExt"] is Object || value["contentStickerExt"] is [Any]) {
                content = "图片评论"
            }
            return ["id": number(value["commentId"]), "content": content,
             "nickname": value.object("user").text("nickname"), "time": value["time"] as? Int ?? 0]
        }
        var result = item(row)
        result["likedCount"] = row["likedCount"]
        result["replyCount"] = row["replyCount"]
        result["location"] = row.object("ipLocation").text("location")
        let quoted = row["beReplied"] as? [Object] ?? []
        result["inlineReplies"] = quoted.prefix(2).map(item)
        result["replyTo"] = quoted.first?.object("user").text("nickname")
        return result
    }
}

// Translate provider JSON at the network boundary. Playlist import uses typed metadata directly.
private extension TrackMatcher.Recording {
    init(_ song: Object) {
        let rows = song["artists"] as? [Object] ?? song["ar"] as? [Object] ?? []
        let names = rows.map { $0.text("name") }.filter { !$0.isEmpty }
        let display = song.text("artist").trimmingCharacters(in: .whitespacesAndNewlines)
        let album = song.object("album")["name"] as? String ?? song.object("al")["name"] as? String ?? song.text("album")
        self.init(title: song.text("title").isEmpty ? song.text("name") : song.text("title"),
                  artists: names, album: album,
                  duration: ((song["duration"] ?? song["dt"]) as? NSNumber)?.doubleValue ?? 0,
                  aliases: ["alias", "transNames", "tns"].flatMap { song[$0] as? [String] ?? [] },
                  display: display, artistAliases: Resources.artistAliases(in: rows))
    }

    var queries: [String] {
        let name = title.original
        guard !name.isEmpty, name.count <= 300, artist.count <= 300 else { return [] }
        let primary = (artists.first(where: { !$0.isEmpty }) ?? artist)
            .components(separatedBy: " & ").first ?? artist
        var result = [String]()
        for query in ["\(name) \(artist)", "\(title.cleaned) \(primary)", title.cleaned] + title.translations + [name] {
            let q = query.trimmingCharacters(in: .whitespacesAndNewlines)
            if !q.isEmpty && q.count <= 601 && !result.contains(q) { result.append(q) }
            if result.count == 4 { break }
        }
        return result
    }
}
