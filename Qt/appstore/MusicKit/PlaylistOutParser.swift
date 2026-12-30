import Foundation

/// 从 PlaylistOut 规范 JSON 解析出的单首曲目元数据。
struct SourceTrack: Equatable, Sendable {
    let sourceId: String
    let title: String
    let aliases: [String]
    let artists: [String]
    let artistAliases: [String]
    let album: String
    let durationMs: Int
    let isrc: String

    init(
        sourceId: String = "",
        title: String,
        aliases: [String] = [],
        artists: [String] = [],
        artistAliases: [String] = [],
        album: String = "",
        durationMs: Int = 0,
        isrc: String = ""
    ) {
        self.sourceId = sourceId
        self.title = title
        self.aliases = aliases
        self.artists = artists
        self.artistAliases = artistAliases
        self.album = album
        self.durationMs = max(0, durationMs)
        self.isrc = isrc
    }
}

/// 从 PlaylistOut 解析出的跨平台歌单信息。
struct ParsedPlaylist: Equatable, Sendable {
    let playlistId: String
    let name: String
    let platform: String
    let declaredTrackCount: Int?
    let tracks: [SourceTrack]
    let isTruncated: Bool

    init(
        playlistId: String,
        name: String,
        platform: String = "",
        declaredTrackCount: Int?,
        tracks: [SourceTrack],
        isTruncated: Bool
    ) {
        self.playlistId = playlistId
        self.name = name
        self.platform = platform
        self.declaredTrackCount = declaredTrackCount
        self.tracks = tracks
        self.isTruncated = isTruncated
    }
}

enum ShareParseError: LocalizedError, Equatable {
    case emptyInput
    case inputTooLong
    case networkFailure(String)
    case rateLimited(Int?)
    case upstreamFailure(Int, String?)
    case apiError(String)
    case invalidResponse
    case emptyPlaylist

    var errorDescription: String? {
        switch self {
        case .emptyInput:
            return "请先粘贴歌单分享链接或文案。"
        case .inputTooLong:
            return "输入内容过长（超过 2048 字符），请只粘贴歌单分享链接。"
        case .networkFailure(let detail):
            return "无法连接外部 Playlist Out 解析服务：\(detail)"
        case .rateLimited(let seconds):
            if let seconds, seconds > 0 {
                return "外部 Playlist Out 解析服务触发限流（约每分钟 6 次），请等待 \(seconds) 秒后重试（非播放器故障）。"
            }
            return "外部 Playlist Out 解析服务触发限流（约每分钟 6 次），请稍后再试（非播放器故障）。"
        case .upstreamFailure(let code, let detail):
            if let detail, !detail.isEmpty {
                return "外部 Playlist Out 解析服务或源音乐平台异常（HTTP \(code)）：\(detail)"
            }
            return "外部 Playlist Out 解析服务或源音乐平台暂时不可用（HTTP \(code)），请稍后重试。"
        case .apiError(let detail):
            return "外部 Playlist Out 解析服务返回失败：\(detail)"
        case .invalidResponse:
            return "外部 Playlist Out 解析服务返回的数据格式异常，请稍后重试。"
        case .emptyPlaylist:
            return "未能从该链接解析出歌曲，请确认歌单已公开且包含曲目。"
        }
    }
}

/// 使用 PlaylistOut 公共 API 解析主流音乐平台公开歌单分享链接。
/// 请求严格遵循 ECOSYSTEM-INTEGRATION.md 第 5 节归因请求头规范，不携带任何 Apple 凭据或 Cookie。
enum PlaylistOutParser {
    static let defaultEndpoint = "https://playlistout-api.lengxiqwq.com/api/v1/resolve"
    static let endpointOverrideKey = "RhinePlaylistOutEndpoint"

    /// 解析服务地址。Info.plist 的 RhinePlaylistOutEndpoint 可覆盖默认值，
    /// 仅接受带主机名的 https 地址，其余情况回退默认地址，避免明文传输分享链接。
    static var endpoint: String {
        return resolveEndpoint(override: Bundle.main.infoDictionary?[endpointOverrideKey] as? String)
    }

    static func resolveEndpoint(override: String?) -> String {
        guard let candidate = override?.trimmingCharacters(in: .whitespacesAndNewlines),
              let components = URLComponents(string: candidate),
              components.scheme?.lowercased() == "https",
              let host = components.host,
              !host.isEmpty else {
            return defaultEndpoint
        }
        return candidate
    }
    static let clientID = "rhine-music-database"
    static let fallbackClientVersion = "0.4.0"
    static let maxQueryLength = 2048
    static let maxResponseBytes = 10_000_000

    private static let session = URLSession(configuration: .ephemeral)
    private static let versionRegex = try? NSRegularExpression(pattern: #"^[0-9A-Za-z][0-9A-Za-z._+-]{0,31}$"#)

    struct FetchResult: Sendable {
        let statusCode: Int
        let data: Data
        let retryAfterSeconds: Int?

        init(statusCode: Int, data: Data, retryAfterSeconds: Int? = nil) {
            self.statusCode = statusCode
            self.data = data
            self.retryAfterSeconds = retryAfterSeconds
        }
    }

    typealias ResponseLoader = @Sendable (URLRequest) async throws -> FetchResult

    /**
     * 规范化客户端版本号，符合 PlaylistOut 归因头的正则约束。
     */
    static func normalizedClientVersion(_ raw: String? = nil) -> String {
        let candidate = (raw ?? (Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String) ?? "")
            .trimmingCharacters(in: .whitespacesAndNewlines)
        guard !candidate.isEmpty,
              let regex = versionRegex else {
            return fallbackClientVersion
        }
        let range = NSRange(candidate.startIndex..<candidate.endIndex, in: candidate)
        return regex.firstMatch(in: candidate, range: range) != nil ? candidate : fallbackClientVersion
    }

    /**
     * 构建符合 PlaylistOut 生态规范的解析请求（含标准化归因头）。
     */
    static func makeRequest(for rawText: String, clientVersion: String? = nil) throws -> URLRequest {
        let trimmed = rawText.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else {
            throw ShareParseError.emptyInput
        }
        guard trimmed.count <= maxQueryLength else {
            throw ShareParseError.inputTooLong
        }
        guard var components = URLComponents(string: endpoint) else {
            throw ShareParseError.invalidResponse
        }
        components.queryItems = [URLQueryItem(name: "q", value: trimmed)]
        components.percentEncodedQuery = components.percentEncodedQuery?.replacingOccurrences(of: "+", with: "%2B")
        guard let url = components.url else {
            throw ShareParseError.invalidResponse
        }

        let version = normalizedClientVersion(clientVersion)
        var request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 25)
        request.setValue("application/json, text/plain, */*", forHTTPHeaderField: "Accept")
        request.setValue("PlaylistOut-RhineMusicDatabase/\(version) (mobile; ios)", forHTTPHeaderField: "User-Agent")
        request.setValue("plugin", forHTTPHeaderField: "X-PlaylistOut-Client-Type")
        request.setValue(clientID, forHTTPHeaderField: "X-PlaylistOut-Client-Id")
        request.setValue(version, forHTTPHeaderField: "X-PlaylistOut-Client-Version")
        request.setValue("mobile", forHTTPHeaderField: "X-PlaylistOut-Device-Class")
        request.setValue("ios", forHTTPHeaderField: "X-PlaylistOut-Host")
        return request
    }

    /**
     * 将用户粘贴的分享文案或链接交给 PlaylistOut 解析为标准化歌单。
     */
    static func fetchPlaylist(
        from rawText: String,
        loader: ResponseLoader = defaultLoad
    ) async throws -> ParsedPlaylist {
        let request = try makeRequest(for: rawText)
        let response = try await loader(request)
        try Task.checkCancellation()
        if response.statusCode == 429 {
            throw ShareParseError.rateLimited(response.retryAfterSeconds)
        }
        if (500...599).contains(response.statusCode) {
            throw ShareParseError.upstreamFailure(
                response.statusCode,
                extractErrorMessage(from: response.data)
            )
        }
        if !(200...299).contains(response.statusCode) {
            if let apiMessage = extractErrorMessage(from: response.data) {
                throw ShareParseError.apiError(apiMessage)
            }
            throw ShareParseError.networkFailure("HTTP \(response.statusCode)")
        }
        return try parseResponse(response.data)
    }

    /**
     * 解析 PlaylistOut JSON 响应，遵循“单写宽容读”兼容规范字段与历史字段。
     */
    static func parseResponse(_ data: Data) throws -> ParsedPlaylist {
        guard let root = try? JSONSerialization.jsonObject(with: data) as? Object else {
            throw ShareParseError.invalidResponse
        }
        if let success = root["success"] as? Bool, !success {
            let detail = extractErrorMessage(from: root) ?? "服务返回失败"
            throw ShareParseError.apiError(detail)
        }

        let dataEnvelope = root["data"] as? Object
        let payload: Object
        if let result = dataEnvelope?["result"] as? Object {
            payload = result
        } else if let wrapped = dataEnvelope {
            payload = wrapped
        } else {
            payload = root
        }

        let kind = dataEnvelope?.text("kind") ?? ""
        if !kind.isEmpty && kind != "playlist" && payload["tracks"] == nil {
            throw ShareParseError.apiError("暂仅支持解析歌单链接（当前链接类型为 \(kind)）。")
        }

        guard let trackRows = payload["tracks"] as? [Object] else {
            throw ShareParseError.invalidResponse
        }
        let tracks = trackRows.compactMap(parseTrack)
        guard !tracks.isEmpty else {
            throw ShareParseError.emptyPlaylist
        }

        let playlistID = stringValue(payload["id"])
        let rawName = payload.text("name").isEmpty ? payload.text("title") : payload.text("name")
        let name = rawName.trimmingCharacters(in: .whitespacesAndNewlines)
        let platformRaw = payload.text("platform").isEmpty
            ? (dataEnvelope?.text("platform") ?? "")
            : payload.text("platform")
        let platform = platformRaw.trimmingCharacters(in: .whitespacesAndNewlines)
        let declaredCount = (payload["trackCount"] as? NSNumber)?.intValue
        let isPartial = (payload["isPartial"] as? Bool) ?? false
        let isTruncated = isPartial || ((declaredCount ?? 0) > tracks.count)

        return ParsedPlaylist(
            playlistId: playlistID,
            name: name.isEmpty ? "导入歌单" : name,
            platform: platform,
            declaredTrackCount: declaredCount,
            tracks: tracks,
            isTruncated: isTruncated
        )
    }

    @Sendable static func defaultLoad(_ request: URLRequest) async throws -> FetchResult {
        try Task.checkCancellation()
        let (stream, response): (URLSession.AsyncBytes, URLResponse)
        do {
            (stream, response) = try await session.bytes(for: request)
        } catch is CancellationError {
            throw CancellationError()
        } catch {
            throw ShareParseError.networkFailure(error.localizedDescription)
        }
        guard let http = response as? HTTPURLResponse else {
            throw ShareParseError.invalidResponse
        }
        if response.expectedContentLength > maxResponseBytes {
            throw ShareParseError.networkFailure("响应体积超过限制")
        }
        var data = Data()
        for try await byte in stream {
            try Task.checkCancellation()
            guard data.count < maxResponseBytes else {
                throw ShareParseError.networkFailure("响应体积超过限制")
            }
            data.append(byte)
        }
        let retryAfterSeconds: Int?
        if let rawRetryAfter = http.value(forHTTPHeaderField: "Retry-After"),
           let parsed = Int(rawRetryAfter.trimmingCharacters(in: .whitespacesAndNewlines)),
           parsed > 0 {
            retryAfterSeconds = parsed
        } else {
            retryAfterSeconds = nil
        }
        return FetchResult(statusCode: http.statusCode, data: data, retryAfterSeconds: retryAfterSeconds)
    }

    private static func parseTrack(_ row: Object) -> SourceTrack? {
        let titleRaw = row.text("title").isEmpty ? row.text("name") : row.text("title")
        let title = titleRaw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !title.isEmpty else {
            return nil
        }

        let sourceId = stringValue(row["id"])
        let artists = parseArtists(from: row)
        let albumRaw = row.text("album").isEmpty ? row.object("albumObj").text("name") : row.text("album")
        let album = albumRaw.trimmingCharacters(in: .whitespacesAndNewlines)
        let durationMs = (row["durationMs"] as? NSNumber)?.intValue
            ?? (row["duration"] as? NSNumber)?.intValue
            ?? 0
        let isrcRaw = row.text("isrc").isEmpty ? row.object("rawIds").text("isrc") : row.text("isrc")
        let isrc = isrcRaw.trimmingCharacters(in: .whitespacesAndNewlines).uppercased()

        var aliases = [String]()
        var seen = Set<String>()
        for key in ["alias", "alia", "transNames", "tns"] {
            for alias in row[key] as? [String] ?? [] {
                let clean = alias.trimmingCharacters(in: .whitespacesAndNewlines)
                if !clean.isEmpty, clean != title, seen.insert(clean).inserted {
                    aliases.append(clean)
                }
            }
        }

        return SourceTrack(
            sourceId: sourceId,
            title: title,
            aliases: aliases,
            artists: artists,
            artistAliases: Resources.artistAliases(in: row["artists"] as? [Object] ?? []),
            album: album,
            durationMs: max(0, durationMs),
            isrc: isrc
        )
    }

    private static func parseArtists(from row: Object) -> [String] {
        // 新规范使用单一字符串 artist，多歌手以 ", " 连接。
        let artistString = row.text("artist").trimmingCharacters(in: .whitespacesAndNewlines)
        if !artistString.isEmpty {
            return splitArtistList(artistString)
        }
        // 向下兼容旧版数组字段 artists: [String] 或 [Object]。
        if let names = row["artists"] as? [String] {
            return names.flatMap(splitArtistList)
        }
        if let objects = row["artists"] as? [Object] {
            return objects
                .map { $0.text("name").trimmingCharacters(in: .whitespacesAndNewlines) }
                .filter { !$0.isEmpty }
        }
        if let single = row["artists"] as? String {
            return splitArtistList(single)
        }
        return []
    }

    private static func splitArtistList(_ value: String) -> [String] {
        let pattern = #"\s*(?:,|，|、|/|／|&|×|;)\s*"#
        guard let regex = try? NSRegularExpression(pattern: pattern) else {
            return [value.trimmingCharacters(in: .whitespacesAndNewlines)].filter { !$0.isEmpty }
        }
        let range = NSRange(value.startIndex..<value.endIndex, in: value)
        let sentinel = "\u{001F}"
        let replaced = regex.stringByReplacingMatches(in: value, range: range, withTemplate: sentinel)
        return replaced
            .components(separatedBy: sentinel)
            .map { $0.trimmingCharacters(in: .whitespacesAndNewlines) }
            .filter { !$0.isEmpty }
    }

    private static func stringValue(_ value: Any?) -> String {
        if let text = value as? String {
            return text.trimmingCharacters(in: .whitespacesAndNewlines)
        }
        if let number = value as? NSNumber {
            return number.stringValue
        }
        return ""
    }

    private static func extractErrorMessage(from data: Data) -> String? {
        guard let root = try? JSONSerialization.jsonObject(with: data) as? Object else {
            return nil
        }
        return extractErrorMessage(from: root)
    }

    private static func extractErrorMessage(from root: Object) -> String? {
        let nested = root.object("error").text("message")
        if !nested.isEmpty {
            return nested
        }
        let direct = root.text("message")
        if !direct.isEmpty {
            return direct
        }
        let fallback = root.text("error")
        return fallback.isEmpty ? nil : fallback
    }
}
