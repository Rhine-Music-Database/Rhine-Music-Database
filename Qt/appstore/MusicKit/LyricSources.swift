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

    static func request(_ url: URL) -> URLRequest {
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

    static func fetch(_ request: URLRequest) async throws -> Data? {
        try Task.checkCancellation()
        let (stream, response) = try await session.bytes(for: request)
        guard let http = response as? HTTPURLResponse else { throw MusicFailure.invalid }
        if request.url?.host == "music.163.com", NeteaseSong.RateLimit.applies(http.statusCode) {
            throw NeteaseSong.RateLimit()
        }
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

    static func load(_ track: Object, source: String = "auto", netease: NeteaseSong? = nil,
                     refresh: Bool = false, get: @escaping NeteaseSong.Fetch = fetch) async throws -> Object {
        guard track.text("provider") == "apple", track.text("kind") == "song" else { throw MusicFailure.invalid }
        var unavailable = false
        if (source == "auto" || source == "amll"), let id = catalogID(track) {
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
        if (source == "auto" || source == "lrclib"), !title.isEmpty, !artist.isEmpty, title.count <= 300, artist.count <= 300 {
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
            if source == "auto" || source == "netease" {
                let service = netease ?? NeteaseSong(get: get)
                if let doc = try await service.lyrics(track, refresh: refresh) { return doc }
            }
        } catch is CancellationError {
            throw CancellationError()
        } catch let error as NeteaseSong.RateLimit {
            throw error
        } catch {
            unavailable = true
        }
        if unavailable { throw MusicFailure.invalid }
        return [:]
    }
}
