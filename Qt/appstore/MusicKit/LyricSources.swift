import Foundation

// Keep these requests independent of MusicDataRequest, Apple credentials and cookies.
private final class LyricSession: NSObject, URLSessionTaskDelegate {
    func urlSession(_ session: URLSession, task: URLSessionTask,
                    willPerformHTTPRedirection response: HTTPURLResponse, newRequest request: URLRequest,
                    completionHandler: @escaping @Sendable (URLRequest?) -> Void) {
        completionHandler(nil)
    }
}

enum LyricSources {
    private static let session = URLSession(configuration: .ephemeral, delegate: LyricSession(), delegateQueue: nil)

    // Community mirrors in the order listed in the AMLL wiki, then upstream.
    private static let amllRoots = [
        "https://amlldb.bikonoo.com",
        "https://amll.mirror.dimeta.top/api/db",
        "https://amll-ttml-db.gbclstudio.cn",
        "https://raw.githubusercontent.com/amll-dev/amll-ttml-db/main",
    ]

    static func catalogID(_ track: Object) -> String? {
        let id = track.text("catalogId").isEmpty ? track.text("id") : track.text("catalogId")
        return !id.isEmpty && id.count <= 20 && id.allSatisfy { $0.isASCII && $0.isNumber } ? id : nil
    }

    private static func request(_ url: URL) -> URLRequest {
        var request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 4)
        request.setValue("RhineMusicDatabase/1.0", forHTTPHeaderField: "User-Agent")
        if url.scheme == "https", url.host == "lrclib.net" {
            request.timeoutInterval = 9
            request.setValue("tbscLXHBp1yhs6r_OBTKFeu1dsk8mHD9Hr4fHjv6tO4", forHTTPHeaderField: "Lrclib-App-Id")
        } else if url.scheme == "https", url.host == "music.163.com" {
            request.timeoutInterval = 8
            request.setValue("https://music.163.com/", forHTTPHeaderField: "Referer")
        }
        return request
    }

    private static func fetch(_ request: URLRequest) async throws -> Data? {
        try Task.checkCancellation()
        let (stream, response) = try await session.bytes(for: request)
        guard let http = response as? HTTPURLResponse else { throw MusicFailure.invalid }
        if http.statusCode == 404 { return nil }
        guard http.statusCode == 200, response.expectedContentLength <= 2_000_000 else { throw MusicFailure.invalid }
        var data = Data()
        for try await byte in stream {
            guard data.count < 2_000_000 else { throw MusicFailure.invalid }
            data.append(byte)
        }
        return data
    }

    private static func normalized(_ value: String) -> String {
        value.folding(options: [.caseInsensitive, .diacriticInsensitive, .widthInsensitive], locale: nil)
            .filter { $0.isLetter || $0.isNumber }
    }

    // Allow small spelling differences on longer names. Never fuzzy-match short titles.
    private static func similarity(_ a: String, _ b: String) -> Double {
        guard !a.isEmpty && !b.isEmpty else { return 0 }
        if a == b { return 1 }
        guard min(a.count, b.count) >= 6, max(a.count, b.count) <= 160 else { return 0 }
        var costs = Array(0...b.count)
        for (i, x) in a.enumerated() {
            var row = [i + 1]
            for (j, y) in b.enumerated() {
                row.append(min(costs[j+1] + 1, row[j] + 1, costs[j] + (x == y ? 0 : 1)))
            }
            costs = row
        }
        return 1 - Double(costs.last ?? 0) / Double(max(a.count, b.count))
    }

    private static func versions(_ value: String) -> Set<String> {
        let tags = ["live", "remix", "instrumental", "karaoke", "acoustic", "demo", "cover",
                    "sped up", "slowed", "现场", "伴奏", "翻唱", "重录"]
        let title = value.lowercased()
        return Set(tags.filter { tag in
            if !tag.first!.isASCII { return title.contains(tag) }
            return title.range(of: "\\b" + tag + "\\b", options: .regularExpression) != nil
        })
    }

    static func best(_ rows: [Object], for track: Object) -> Object? {
        let title = normalized(track.text("title"))
        let artist = normalized(track.text("artist"))
        let album = normalized(track.text("album"))
        let duration = (track["duration"] as? NSNumber)?.doubleValue ?? 0
        let version = versions(track.text("title") + " " + track.text("album"))
        var candidates = [(Double, Object)]()
        for row in rows.prefix(20) {
            let name = row.text("trackName")
            guard row["instrumental"] as? Bool != true,
                versions(name + " " + row.text("albumName")) == version else { continue }
            let t = similarity(title, normalized(name))
            let a = similarity(artist, normalized(row.text("artistName")))
            let length = (row["duration"] as? NSNumber)?.doubleValue ?? 0
            let delta = abs(length - duration / 1000)
            let sameAlbum = !album.isEmpty && album == normalized(row.text("albumName"))
            guard t >= 0.85, a >= 0.85,
                duration > 0 && length > 0 ? delta <= 4 : t == 1 && a == 1 && sameAlbum else { continue }
            let score = t + a + (sameAlbum ? 0.1 : 0) + (row.text("syncedLyrics").isEmpty ? 0 : 0.15)
            candidates.append((score - (duration > 0 && length > 0 ? delta * 0.03 : 0), row))
        }
        for (_, row) in candidates.sorted(by: { $0.0 > $1.0 }) {
            if let doc = LyricFormats.lrc(row.text("syncedLyrics"), plain: row.text("plainLyrics")) { return doc }
        }
        return nil
    }

    private static func comparable(_ value: String) -> String {
        let folded = value.precomposedStringWithCompatibilityMapping.lowercased()
        return folded.unicodeScalars.filter { scalar in
            !CharacterSet.whitespacesAndNewlines.contains(scalar) &&
            !CharacterSet.punctuationCharacters.contains(scalar) &&
            !CharacterSet.symbols.contains(scalar)
        }.map(String.init).joined()
    }

    private static func neteaseArtists(_ track: Object) -> [String] {
        var names = [String]()
        if let list = track["artists"] as? [Object], !list.isEmpty {
            names = list.map { $0.text("name") }
        } else {
            let raw = track.text("artist")
            if !raw.isEmpty {
                let pattern = "\\s*(?:/|,|、|&|\\bfeat\\.?|\\bft\\.?|\\bwith)\\s*"
                if let regex = try? NSRegularExpression(pattern: pattern, options: .caseInsensitive) {
                    let ns = raw as NSString
                    var last = 0
                    for match in regex.matches(in: raw, range: NSRange(location: 0, length: ns.length)) {
                        names.append(ns.substring(with: NSRange(location: last, length: match.range.location - last)))
                        last = match.range.location + match.range.length
                    }
                    names.append(ns.substring(from: last))
                } else {
                    names = raw.components(separatedBy: "/")
                }
            }
        }
        return Array(Set(names.map { comparable($0) }.filter { !$0.isEmpty })).sorted()
    }

    private static func neteaseVersion(_ title: String, album: String) -> String {
        let tags = ["live", "remix", "demo", "acoustic", "instrumental", "伴奏", "翻唱", "现场", "重录"]
        let text = (title + " " + album).lowercased()
        return tags.filter { text.contains($0) }.sorted().joined(separator: "/")
    }

    /**
     * 计算网易云候选曲目的匹配等级（3=歌手完全一致，2=部分歌手重叠，1=跨语种艺名回退，nil=不匹配）。
     * 必须满足规范化标题相等且录音版本一致，避免命中翻唱/现场/伴奏版。
     */
    static func neteaseMatchTier(_ track: Object, candidate: Object) -> Int? {
        let sourceArtists = neteaseArtists(track)
        let candidateArtists = neteaseArtists(candidate)
        let candidateTitle = candidate.text("name").isEmpty ? candidate.text("title") : candidate.text("name")
        let candidateAlbum = (candidate["album"] as? Object)?.text("name") ?? candidate.text("album")
        let sourceDuration = (track["duration"] as? NSNumber)?.doubleValue ?? 0
        let candidateDuration = (candidate["duration"] as? NSNumber)?.doubleValue ?? 0
        let sameTitle = comparable(track.text("title")) == comparable(candidateTitle)
        let sameVersion = neteaseVersion(track.text("title"), album: track.text("album")) ==
            neteaseVersion(candidateTitle, album: candidateAlbum)
        guard sameTitle, sameVersion else { return nil }
        let hasDuration = sourceDuration > 0 && candidateDuration > 0
        let delta = hasDuration ? abs(sourceDuration - candidateDuration) : 0
        if hasDuration && delta > 4000 {
            return nil
        }
        if !sourceArtists.isEmpty && sourceArtists == candidateArtists {
            return hasDuration ? 3 : 2
        }
        if !sourceArtists.isEmpty && !Set(sourceArtists).isDisjoint(with: candidateArtists) {
            return 2
        }
        return hasDuration ? 1 : nil
    }

    /** 与本地音乐 / 塞壬唱片的网易云歌词匹配规则保持一致，并兼容多歌手与跨语种艺名。 */
    static func sameRecording(_ track: Object, candidate: Object) -> Bool {
        return neteaseMatchTier(track, candidate: candidate) != nil
    }

    private static func loadFromNetease(_ track: Object, get: (URLRequest) async throws -> Data?) async throws -> Object? {
        let title = track.text("title").trimmingCharacters(in: .whitespacesAndNewlines)
        let artist = track.text("artist").trimmingCharacters(in: .whitespacesAndNewlines)
        guard !title.isEmpty, title.count <= 300, artist.count <= 300 else { return nil }
        let trackAlbum = comparable(track.text("album"))
        let trackDuration = (track["duration"] as? NSNumber)?.doubleValue ?? 0
        var queries = [String]()
        let combined = artist.isEmpty ? title : "\(title) \(artist)"
        for q in [combined, title] where !q.isEmpty && !queries.contains(q) {
            queries.append(q)
        }
        for query in queries {
            try Task.checkCancellation()
            var parts = URLComponents(string: "https://music.163.com/api/search/get/web")!
            parts.queryItems = [
                URLQueryItem(name: "s", value: query),
                URLQueryItem(name: "type", value: "1"),
                URLQueryItem(name: "limit", value: "10"),
                URLQueryItem(name: "offset", value: "0"),
            ]
            parts.percentEncodedQuery = parts.percentEncodedQuery?.replacingOccurrences(of: "+", with: "%2B")
            guard let searchURL = parts.url, let searchData = try await get(request(searchURL)) else { continue }
            guard let payload = try JSONSerialization.jsonObject(with: searchData) as? Object,
                  let result = payload["result"] as? Object,
                  let songs = result["songs"] as? [Object] else { continue }
            var scored = [(tier: Int, sameAlbum: Bool, delta: Double, song: Object)]()
            for song in songs {
                guard let tier = neteaseMatchTier(track, candidate: song) else { continue }
                let candidateAlbum = (song["album"] as? Object)?.text("name") ?? song.text("album")
                let candidateDuration = (song["duration"] as? NSNumber)?.doubleValue ?? 0
                let sameAlbum = !trackAlbum.isEmpty && trackAlbum == comparable(candidateAlbum)
                scored.append((tier, sameAlbum, abs(trackDuration - candidateDuration), song))
            }
            let candidates = scored.sorted { lhs, rhs in
                if lhs.tier != rhs.tier { return lhs.tier > rhs.tier }
                if lhs.sameAlbum != rhs.sameAlbum { return lhs.sameAlbum && !rhs.sameAlbum }
                return lhs.delta < rhs.delta
            }.prefix(2).map(\.song)
            for candidate in candidates {
                try Task.checkCancellation()
                guard let idNum = candidate["id"] as? NSNumber else { continue }
                let id = idNum.stringValue
                guard let lyricURL = URL(string: "https://music.163.com/api/song/lyric?id=\(id)&lv=-1&kv=-1&tv=-1"),
                      let lyricData = try await get(request(lyricURL)),
                      let lyricJSON = try JSONSerialization.jsonObject(with: lyricData) as? Object else { continue }
                let lrc = (lyricJSON["lrc"] as? Object)?.text("lyric") ?? ""
                let tlyric = (lyricJSON["tlyric"] as? Object)?.text("lyric") ?? ""
                if let doc = LyricFormats.lrc(lrc, plain: "", translation: tlyric, source: "netease"),
                   let lines = doc["lines"] as? [Object], !lines.isEmpty {
                    return doc
                }
            }
        }
        return nil
    }

    static func load(_ track: Object, get: (URLRequest) async throws -> Data? = fetch) async throws -> Object {
        guard track.text("provider") == "apple", track.text("kind") == "song" else { throw MusicFailure.invalid }
        var unavailable = false
        if let id = catalogID(track) {
            for root in amllRoots {
                try Task.checkCancellation()
                guard let url = URL(string: "\(root)/am-lyrics/\(id).ttml") else { continue }
                do {
                    // A 404 at a mirror may just mean that it has not synced yet.
                    guard let data = try await get(request(url)) else {
                        if root == amllRoots.last { unavailable = false }
                        continue
                    }
                    try Task.checkCancellation()
                    if let doc = LyricFormats.ttml(data, catalogID: id) { return doc }
                    unavailable = true
                } catch is CancellationError {
                    throw CancellationError()
                } catch {
                    unavailable = true
                }
            }
        }
        try Task.checkCancellation()
        let title = track.text("title").trimmingCharacters(in: .whitespacesAndNewlines)
        let artist = track.text("artist").trimmingCharacters(in: .whitespacesAndNewlines)
        if !title.isEmpty, !artist.isEmpty, title.count <= 300, artist.count <= 300 {
            var parts = URLComponents(string: "https://lrclib.net/api/search")!
            parts.queryItems = [URLQueryItem(name: "track_name", value: title),
                                URLQueryItem(name: "artist_name", value: artist)]
            parts.percentEncodedQuery = parts.percentEncodedQuery?.replacingOccurrences(of: "+", with: "%2B")
            guard let url = parts.url else { throw MusicFailure.invalid }
            do {
                if let data = try await get(request(url)) {
                    guard let rows = try JSONSerialization.jsonObject(with: data) as? [Object] else {
                        throw MusicFailure.invalid
                    }
                    if let doc = best(rows, for: track) { return doc }
                }
            } catch is CancellationError {
                throw CancellationError()
            } catch {
                // LRCLIB 失败或超时时不阻断后续网易云歌词回退。
                unavailable = true
            }
        }
        try Task.checkCancellation()
        do {
            if let doc = try await loadFromNetease(track, get: get) { return doc }
        } catch is CancellationError {
            throw CancellationError()
        } catch {
            unavailable = true
        }
        if unavailable { throw MusicFailure.invalid }
        return [:]
    }
}
