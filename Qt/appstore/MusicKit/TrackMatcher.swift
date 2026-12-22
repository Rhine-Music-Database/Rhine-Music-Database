import Foundation

/// Apple Music 目录搜索返回的候选曲目（与 MusicKit Song 解耦，便于离线单测）。
struct CatalogCandidate: @unchecked Sendable {
    let catalogId: String
    let title: String
    let artistName: String
    let albumTitle: String
    let durationMs: Int
    let isrc: String
    let isPlayable: Bool
    let fromArtistQuery: Bool
    let rawSong: Any?

    init(
        catalogId: String,
        title: String,
        artistName: String,
        albumTitle: String = "",
        durationMs: Int = 0,
        isrc: String = "",
        isPlayable: Bool = true,
        fromArtistQuery: Bool = false,
        rawSong: Any? = nil
    ) {
        self.catalogId = catalogId
        self.title = title
        self.artistName = artistName
        self.albumTitle = albumTitle
        self.durationMs = max(0, durationMs)
        self.isrc = isrc
        self.isPlayable = isPlayable
        self.fromArtistQuery = fromArtistQuery
        self.rawSong = rawSong
    }

    func withArtistQueryFlag(_ flag: Bool) -> CatalogCandidate {
        if fromArtistQuery == flag {
            return self
        }
        return CatalogCandidate(
            catalogId: catalogId,
            title: title,
            artistName: artistName,
            albumTitle: albumTitle,
            durationMs: durationMs,
            isrc: isrc,
            isPlayable: isPlayable,
            fromArtistQuery: flag,
            rawSong: rawSong
        )
    }
}

struct SearchQuery: Equatable, Sendable {
    let term: String
    let includesArtist: Bool
}

enum MatchConfidence: String, Equatable, Sendable {
    case high
    case medium
}

enum UnmatchReason: String, Equatable, Sendable {
    case noCandidates = "未找到候选"
    case versionMismatch = "版本不匹配"
    case durationMismatch = "时长差异过大"
    case lowConfidence = "歌手或歌名置信度不足"
    case unplayable = "当前地区不可播放"
}

enum MatchDecision: Sendable {
    case matched(CatalogCandidate, confidence: MatchConfidence, score: Double)
    case unmatched(reason: UnmatchReason)
}

/// 实质性版本标签，不匹配时直接硬拒绝，防止混入 Live / Remix / 翻唱 / 伴奏等。
enum VersionTag: String, Hashable, CaseIterable, Sendable {
    case live
    case remix
    case instrumental
    case acoustic
    case cover
    case demo
    case speedAlter
    case acapella
    case pianoOrOrchestral
    case editLength
}

enum TrackMatcher {
    static let highConfidenceThreshold = 0.85
    static let autoAcceptThreshold = 0.72

    private static let englishVersionPatterns: [(VersionTag, [String])] = [
        (.live, ["live", "unplugged", "mtv unplugged"]),
        (.remix, ["remix", "bootleg", "mashup", "rework", "vip mix"]),
        (.instrumental, ["instrumental", "karaoke", "off vocal", "no vocal", "backing track"]),
        (.acoustic, ["acoustic"]),
        (.cover, ["cover", "tribute"]),
        (.demo, ["demo", "rough mix"]),
        (.speedAlter, ["sped up", "speed up", "slowed", "nightcore", "8d"]),
        (.acapella, ["acapella", "a cappella"]),
        (.pianoOrOrchestral, ["piano ver", "piano version", "orchestral", "symphonic"]),
        (.editLength, ["tv size", "short ver", "short version", "game ver", "game version", "extended"]),
    ]

    private static let chineseVersionPatterns: [(VersionTag, [String])] = [
        (.live, ["现场", "演唱会", "音乐会"]),
        (.remix, ["混音", "改编版"]),
        (.instrumental, ["伴奏", "纯音乐", "无人声", "卡拉ok"]),
        (.acoustic, ["原声版", "不插电"]),
        (.cover, ["翻唱"]),
        (.demo, ["小样"]),
        (.speedAlter, ["降调", "升调", "变速"]),
        (.acapella, ["清唱"]),
        (.pianoOrOrchestral, ["钢琴版", "交响版"]),
        (.editLength, ["短版", "加长版"]),
    ]

    private static let remasterKeywords = ["remaster", "remastered", "re-master", "重制", "重新母带"]

    private static let harmlessDecorationPatterns = [
        #"\s*[\(\[（【]\s*(?:feat\.?|ft\.?|featuring|with)\s+[^\)\]）】]+[\)\]）】]"#,
        #"\s*[\(\[（【]\s*(?:explicit|clean|single|single version|album version|original|original mix|radio edit|deluxe(?:\s+edition)?|bonus track|std|standard(?:\s+edition)?|taylor['’]s version)\s*[\)\]）】]"#,
        #"\s*[\(\[（【]\s*(?:国语|粤语|日语版|中文版|原版|完整版|官方版|正式版)\s*[\)\]）】]"#,
        #"\s*[\(\[（【][^\]）】]*?(?:remaster(?:ed)?|重制)[^\]）】]*[\)\]）】]"#,
        #"\s*[\(\[（【]\s*(?:original\s+[^\]）】]*soundtrack|from\s+["“][^"”]+["”]|from\s+[^\]）】]+)\s*[\)\]）】]"#,
        #"\s*[\(\[（【][^\]）】]*(?:电影|电视剧|动画|动漫|游戏|综艺)[^\]）】]*(?:主题曲|插曲|片尾曲|片头曲|推广曲|宣传曲|原声|ost)[^\]）】]*[\)\]）】]"#,
        #"\s*[\(\[（【][^\]）】]*《[^》]+》[^\]）】]*(?:主题曲|插曲|片尾曲|片头曲|推广曲|宣传曲)[^\]）】]*[\)\]）】]"#,
        #"\s*[-–—]\s*(?:single|album version|single version|radio edit|explicit|clean|(?:\d{4}\s+)?remaster(?:ed)?(?:\s+\d{4})?)\s*$"#,
        #"\s+(?:feat\.?|ft\.?|featuring)\s+.+$"#,
    ]

    private static let bracketSectionPattern = #"[\(\[（【]([^\)\]）】]+)[\)\]）】]"#
    private static let trailingDashSectionPattern = #"[-–—]\s*([^-–—]+)$"#
    private static let bareStripBracketPattern = #"\s*[\(\[（【][^\)\]）】]*[\)\]）】]"#
    private static let bareStripDashPattern = #"\s+[-–—]\s+.+$"#
    private static let queryNoisePattern = #"[《》「」『』“”‘’\"'·•]+"#

    private static let featuredArtistPattern =
        #"[\(\[（【]\s*(?:feat\.?|ft\.?|featuring|with)\s+([^\)\]）】]+)[\)\]）】]"#
    private static let inlineFeaturedPattern = #"\s+(?:feat\.?|ft\.?|featuring)\s+(.+)$"#
    private static let artistSplitPattern =
        #"(?:\s*(?:&|,|，|、|/|／|×|\+|;)\s*|\s+(?:feat\.?|ft\.?|featuring|with|and|x)\s+)"#
    private static let parentheticalAliasPattern = #"^([^\(\[（【]+?)\s*[\(\[（【]([^\)\]）】]+)[\)\]）】]\s*$"#

    /**
     * 繁体转简体并执行大小写、变音符号和全角折叠，用于跨地区元数据对齐。
     */
    static func toSimplified(_ text: String) -> String {
        let simplified = text.applyingTransform(StringTransform("Hant-Hans"), reverse: false) ?? text
        return simplified.folding(
            options: [.caseInsensitive, .diacriticInsensitive, .widthInsensitive],
            locale: nil
        )
    }

    static func normalizeKey(_ text: String) -> String {
        return toSimplified(text).filter { $0.isLetter || $0.isNumber }
    }

    /**
     * 提取歌名括号中或行尾的客串歌手列表，并入歌手集合参与匹配。
     */
    static func extractFeaturedArtists(from title: String) -> [String] {
        var result = [String]()
        let patterns = [featuredArtistPattern, inlineFeaturedPattern]
        for pattern in patterns {
            guard let regex = try? NSRegularExpression(pattern: pattern, options: [.caseInsensitive]) else {
                continue
            }
            let range = NSRange(title.startIndex..<title.endIndex, in: title)
            for match in regex.matches(in: title, range: range) {
                guard match.numberOfRanges >= 2,
                      let group = Range(match.range(at: 1), in: title) else {
                    continue
                }
                result.append(String(title[group]))
            }
        }
        return result
    }

    /**
     * 去除无实质曲目差异的装饰性后缀（feat.、Explicit、Remastered、影视出处等）。
     * 保留 Live / Remix / Instrumental 等版本关键词供版本门控检查。
     */
    static func coreTitle(_ title: String) -> String {
        var cleaned = title.trimmingCharacters(in: .whitespacesAndNewlines)
        for pattern in harmlessDecorationPatterns {
            guard let regex = try? NSRegularExpression(pattern: pattern, options: [.caseInsensitive]) else {
                continue
            }
            let range = NSRange(cleaned.startIndex..<cleaned.endIndex, in: cleaned)
            cleaned = regex.stringByReplacingMatches(in: cleaned, range: range, withTemplate: "")
        }
        cleaned = cleaned.replacingOccurrences(of: #"\s{2,}"#, with: " ", options: .regularExpression)
            .trimmingCharacters(in: .whitespacesAndNewlines)
        return cleaned.isEmpty ? title.trimmingCharacters(in: .whitespacesAndNewlines) : cleaned
    }

    /**
     * 去除所有括号注释与破折号后缀，专用于提高 Apple Music 搜索召回率。
     * 版本门控仍读取原始 title，不受此函数影响。
     */
    static func bareTitle(_ title: String) -> String {
        var cleaned = title.trimmingCharacters(in: .whitespacesAndNewlines)
        for pattern in [bareStripBracketPattern, bareStripDashPattern] {
            guard let regex = try? NSRegularExpression(pattern: pattern) else {
                continue
            }
            let range = NSRange(cleaned.startIndex..<cleaned.endIndex, in: cleaned)
            cleaned = regex.stringByReplacingMatches(in: cleaned, range: range, withTemplate: "")
        }
        cleaned = sanitizeQueryText(cleaned)
        return cleaned.isEmpty ? sanitizeQueryText(title) : cleaned
    }

    /**
     * 提取曲目标题中的实质性版本标签。
     * 英文关键词仅在括号、破折号后缀或句尾生效，避免误判 "Live Forever" / "Cover Me" 等正常歌名。
     */
    static func extractVersionTags(from title: String) -> Set<VersionTag> {
        let lower = toSimplified(title)
        var tags = Set<VersionTag>()

        for (tag, keywords) in chineseVersionPatterns {
            if keywords.contains(where: { lower.contains($0) }) {
                tags.insert(tag)
            }
        }

        let annotatedSections = extractAnnotatedSections(from: lower)
        for (tag, keywords) in englishVersionPatterns {
            for keyword in keywords {
                if annotatedSections.contains(where: { containsEnglishWord(keyword, in: $0) }) {
                    tags.insert(tag)
                    break
                }
                let escaped = NSRegularExpression.escapedPattern(for: keyword)
                if lower.range(of: "\\s+" + escaped + "\\s*$", options: .regularExpression) != nil {
                    tags.insert(tag)
                    break
                }
            }
        }
        return tags
    }

    static func isRemastered(_ text: String) -> Bool {
        let lower = toSimplified(text)
        return remasterKeywords.contains { keyword in
            guard let first = keyword.first else {
                return false
            }
            return first.isASCII ? containsEnglishWord(keyword, in: lower) : lower.contains(keyword)
        }
    }

    /**
     * 将歌手字符串数组及标题中的 feat. 拆解为归一化后的歌手 token 集合。
     * 同时展开 "陈奕迅 (Eason Chan)" 这类括号别名。
     */
    static func artistTokens(from artists: [String], title: String = "") -> Set<String> {
        var rawPieces = artists
        if !title.isEmpty {
            rawPieces.append(contentsOf: extractFeaturedArtists(from: title))
        }
        var tokens = Set<String>()
        for piece in rawPieces {
            for part in splitArtists(piece) {
                let trimmed = part.trimmingCharacters(in: .whitespacesAndNewlines)
                guard !trimmed.isEmpty else {
                    continue
                }
                if let aliasPair = splitParentheticalAlias(trimmed) {
                    let firstKey = normalizeKey(aliasPair.0)
                    let secondKey = normalizeKey(aliasPair.1)
                    if !firstKey.isEmpty {
                        tokens.insert(firstKey)
                    }
                    if !secondKey.isEmpty {
                        tokens.insert(secondKey)
                    }
                } else {
                    let key = normalizeKey(trimmed)
                    if !key.isEmpty {
                        tokens.insert(key)
                    }
                }
            }
        }
        return tokens
    }

    static func sourceFingerprint(for track: SourceTrack) -> String {
        let titleKey = normalizeKey(coreTitle(track.title))
        let primaryArtist = track.artists.first.map { normalizeKey(stripParenthetical($0)) } ?? ""
        let versions = extractVersionTags(from: track.title).map(\.rawValue).sorted().joined(separator: ",")
        return "\(titleKey)|\(primaryArtist)|\(versions)"
    }

    static func candidateFingerprint(for candidate: CatalogCandidate) -> String {
        let titleKey = normalizeKey(coreTitle(candidate.title))
        let primaryArtist = splitArtists(candidate.artistName).first
            .map { normalizeKey(stripParenthetical($0)) } ?? ""
        let versions = extractVersionTags(from: candidate.title).map(\.rawValue).sorted().joined(separator: ",")
        return "\(titleKey)|\(primaryArtist)|\(versions)"
    }

    /**
     * 拆分中英双语拼接标题（如 "冰湖的凯旋礼 Triumph on the Ice" -> ["冰湖的凯旋礼", "Triumph on the Ice"]）。
     * 仅在同时包含 CJK 与 ASCII 拉丁字母时触发，帮助跨区 Apple Music 命中单语标题。
     */
    static func bilingualTitleParts(from title: String) -> [String] {
        let cleaned = bareTitle(title)
        let hasCJK = cleaned.unicodeScalars.contains { isCJKScalar($0) }
        let hasLatin = cleaned.unicodeScalars.contains { isASCIILatinScalar($0) }
        guard hasCJK && hasLatin else {
            return []
        }

        var parts = [String]()
        var seen = Set<String>()
        func appendPart(_ raw: String, minLength: Int) {
            let trimmed = sanitizeQueryText(raw)
            let key = normalizeKey(trimmed)
            guard key.count >= minLength, seen.insert(key).inserted else {
                return
            }
            parts.append(trimmed)
        }

        let cjkPattern = #"[\p{Han}\p{Hiragana}\p{Katakana}\p{Hangul}][\p{Han}\p{Hiragana}\p{Katakana}\p{Hangul}\s·・，,：:！!？?ー]*"#
        if let regex = try? NSRegularExpression(pattern: cjkPattern) {
            let range = NSRange(cleaned.startIndex..<cleaned.endIndex, in: cleaned)
            for match in regex.matches(in: cleaned, range: range) {
                if let swiftRange = Range(match.range, in: cleaned) {
                    appendPart(String(cleaned[swiftRange]), minLength: 2)
                }
            }
        }

        let latinPattern = #"[A-Za-z][A-Za-z0-9\s'’&+\-.,!?]*"#
        if let regex = try? NSRegularExpression(pattern: latinPattern) {
            let range = NSRange(cleaned.startIndex..<cleaned.endIndex, in: cleaned)
            for match in regex.matches(in: cleaned, range: range) {
                if let swiftRange = Range(match.range, in: cleaned) {
                    appendPart(String(cleaned[swiftRange]), minLength: 4)
                }
            }
        }

        return parts
    }

    /**
     * 为单首曲目生成按优先级排序、去重后的目录检索词列表。
     * 先用净化后的纯歌名+主歌手提高召回，再尝试双语拆分标题，最后回退纯歌名以覆盖跨语种歌手。
     */
    static func searchQueries(for track: SourceTrack) -> [SearchQuery] {
        let cleanBare = bareTitle(track.title)
        let cleanCore = sanitizeQueryText(coreTitle(track.title))
        let primaryArtist = track.artists.first.map {
            sanitizeQueryText(stripParenthetical($0))
        } ?? ""

        var queries = [SearchQuery]()
        var seen = Set<String>()
        func appendQuery(_ value: String, includesArtist: Bool) {
            let trimmed = sanitizeQueryText(value)
            guard !trimmed.isEmpty else {
                return
            }
            let key = toSimplified(trimmed)
            if seen.insert(key).inserted {
                queries.append(SearchQuery(term: trimmed, includesArtist: includesArtist))
            }
        }

        if !primaryArtist.isEmpty {
            appendQuery("\(cleanBare) \(primaryArtist)", includesArtist: true)
            if normalizeKey(cleanCore) != normalizeKey(cleanBare) {
                appendQuery("\(cleanCore) \(primaryArtist)", includesArtist: true)
            }
            for part in bilingualTitleParts(from: track.title) {
                appendQuery("\(part) \(primaryArtist)", includesArtist: true)
            }
        } else {
            for part in bilingualTitleParts(from: track.title) {
                appendQuery(part, includesArtist: false)
            }
        }
        if let alias = track.aliases.first {
            let cleanAlias = bareTitle(alias)
            if normalizeKey(cleanAlias) != normalizeKey(cleanBare) {
                appendQuery(
                    primaryArtist.isEmpty ? cleanAlias : "\(cleanAlias) \(primaryArtist)",
                    includesArtist: !primaryArtist.isEmpty
                )
            }
        }
        if normalizeKey(cleanBare).count >= 2 {
            appendQuery(cleanBare, includesArtist: false)
        }
        if queries.isEmpty {
            appendQuery(track.title, includesArtist: false)
        }
        return queries
    }

    /**
     * 对单个候选曲目执行硬门控过滤与动态权重评分。
     */
    static func evaluate(
        source: SourceTrack,
        candidate: CatalogCandidate
    ) -> (score: Double, rejectReason: UnmatchReason?) {
        // 1. 合法性与可播放检查。
        guard !candidate.catalogId.isEmpty,
              !candidate.catalogId.hasPrefix("library-"),
              candidate.isPlayable else {
            return (0, .unplayable)
        }

        // 2. 实质性版本标签硬校验。
        let sourceVersions = extractVersionTags(from: source.title)
        let candidateVersions = extractVersionTags(from: candidate.title)
        guard sourceVersions == candidateVersions else {
            return (0, .versionMismatch)
        }

        // 3. 歌名相似度（对比核心名、纯歌名、双语拆分标题、原名及别名）。
        let sourceRawKey = normalizeKey(source.title)
        let sourceCoreKey = normalizeKey(coreTitle(source.title))
        let sourceBareKey = normalizeKey(bareTitle(source.title))
        let candRawKey = normalizeKey(candidate.title)
        let candCoreKey = normalizeKey(coreTitle(candidate.title))
        let candBareKey = normalizeKey(bareTitle(candidate.title))
        guard !sourceCoreKey.isEmpty, !candCoreKey.isEmpty else {
            return (0, .lowConfidence)
        }

        var sourceKeys = Set<String>([sourceCoreKey])
        if !sourceBareKey.isEmpty {
            sourceKeys.insert(sourceBareKey)
        }
        for part in bilingualTitleParts(from: source.title) {
            let key = normalizeKey(part)
            if !key.isEmpty {
                sourceKeys.insert(key)
            }
        }
        for alias in source.aliases {
            let aliasKey = normalizeKey(coreTitle(alias))
            if !aliasKey.isEmpty {
                sourceKeys.insert(aliasKey)
            }
        }

        var candKeys = Set<String>([candCoreKey])
        if !candBareKey.isEmpty {
            candKeys.insert(candBareKey)
        }
        for part in bilingualTitleParts(from: candidate.title) {
            let key = normalizeKey(part)
            if !key.isEmpty {
                candKeys.insert(key)
            }
        }

        var titleScore = stringSimilarity(sourceRawKey, candRawKey)
        var bestPairMinLength = min(sourceRawKey.count, candRawKey.count)
        for srcKey in sourceKeys {
            for dstKey in candKeys {
                let similarity = stringSimilarity(srcKey, dstKey)
                if similarity > titleScore || (similarity == titleScore && min(srcKey.count, dstKey.count) > bestPairMinLength) {
                    titleScore = similarity
                    bestPairMinLength = min(srcKey.count, dstKey.count)
                }
            }
        }

        // 短标题防误伤：按最佳命中标题对的长度检查，3 字/字符以内必须精确一致。
        if bestPairMinLength <= 3 {
            guard titleScore == 1.0 else {
                return (0, .lowConfidence)
            }
        }
        guard titleScore >= 0.70 else {
            return (0, .lowConfidence)
        }

        // 4. 专辑仅作加分项，避免因 Single / 专辑 / 精选集不同而误扣分。
        let sourceAlbumKey = normalizeKey(coreTitle(source.album))
        let candAlbumKey = normalizeKey(coreTitle(candidate.albumTitle))
        let albumScore: Double
        if !sourceAlbumKey.isEmpty && !candAlbumKey.isEmpty {
            albumScore = stringSimilarity(sourceAlbumKey, candAlbumKey)
        } else {
            albumScore = 0.0
        }

        let hasDurations = source.durationMs > 0 && candidate.durationMs > 0
        let deltaSec = hasDurations
            ? abs(Double(source.durationMs - candidate.durationMs)) / 1000.0
            : 0.0
        if hasDurations {
            if deltaSec > 20.0 {
                return (0, .durationMismatch)
            }
            if deltaSec > 12.0 && albumScore < 0.70 {
                return (0, .durationMismatch)
            }
        }

        let durationScore: Double
        if !hasDurations {
            durationScore = 0.0
        } else if deltaSec <= 2.0 {
            durationScore = 1.0
        } else if deltaSec <= 5.0 {
            durationScore = 0.85
        } else if deltaSec <= 10.0 {
            durationScore = 0.60
        } else if deltaSec <= 15.0 {
            durationScore = 0.30
        } else {
            durationScore = 0.10
        }

        // 5. 歌手校验与跨语种信任（如 周杰伦 ↔ Jay Chou）。
        let sourceArtists = artistTokens(from: source.artists, title: source.title)
        let primarySourceArtist = source.artists.first.map {
            normalizeKey(stripParenthetical($0))
        } ?? ""
        let candArtists = artistTokens(from: [candidate.artistName], title: candidate.title)
        var artistScore: Double
        if sourceArtists.isEmpty {
            guard titleScore == 1.0 else {
                return (0, .lowConfidence)
            }
            artistScore = 0.5
        } else {
            artistScore = computeArtistScore(
                primarySource: primarySourceArtist,
                sourceTokens: sourceArtists,
                candidateTokens: candArtists
            )
            // 带歌手词检索出的跨语种结果在歌名高度一致且时长相近时，认可其歌手关联。
            if candidate.fromArtistQuery && titleScore >= 0.92 && (!hasDurations || deltaSec <= 5.0) {
                artistScore = max(artistScore, 0.78)
            }
            let crossScriptConsensus = titleScore >= 0.95
                && hasDurations
                && deltaSec <= 3.0
                && (albumScore >= 0.80 || sourceCoreKey.count >= 6)
            guard artistScore >= 0.45 || crossScriptConsensus else {
                return (0, .lowConfidence)
            }
        }

        // 6. 动态权重归一化评分（缺失时长时不拉低总分；专辑命中仅加分）。
        var weightedSum: Double
        var totalWeight: Double
        if artistScore < 0.45 {
            weightedSum = 0.60 * titleScore
            totalWeight = 0.60
        } else {
            weightedSum = 0.55 * titleScore + 0.35 * artistScore
            totalWeight = 0.90
        }
        if hasDurations {
            weightedSum += 0.15 * durationScore
            totalWeight += 0.15
        }
        var score = weightedSum / totalWeight
        if albumScore >= 0.60 {
            score += 0.08 * albumScore
        }
        if sourceRawKey == candRawKey {
            score += 0.02
        }
        if isRemastered(source.title) != isRemastered(candidate.title) {
            score -= 0.03
        }
        let clamped = min(1.0, max(0.0, score))
        if clamped < autoAcceptThreshold {
            return (clamped, .lowConfidence)
        }
        return (clamped, nil)
    }

    /**
     * 在候选列表中选出最优匹配；若最高分未过门槛则返回最具解释性的拒绝原因。
     */
    static func bestMatch(
        for source: SourceTrack,
        among candidates: [CatalogCandidate]
    ) -> MatchDecision {
        guard !candidates.isEmpty else {
            return .unmatched(reason: .noCandidates)
        }

        var bestCandidate: CatalogCandidate?
        var bestScore = -1.0
        var bestRejectReason: UnmatchReason?
        var rejectPriority = -1

        func recordRejection(_ reason: UnmatchReason) {
            let priority: Int
            switch reason {
            case .lowConfidence: priority = 4
            case .durationMismatch: priority = 3
            case .versionMismatch: priority = 2
            case .unplayable: priority = 1
            case .noCandidates: priority = 0
            }
            if priority > rejectPriority {
                rejectPriority = priority
                bestRejectReason = reason
            }
        }

        for candidate in candidates {
            let result = evaluate(source: source, candidate: candidate)
            if let reason = result.rejectReason {
                recordRejection(reason)
                continue
            }
            if result.score > bestScore {
                bestScore = result.score
                bestCandidate = candidate
            }
        }

        guard let winner = bestCandidate else {
            return .unmatched(reason: bestRejectReason ?? .lowConfidence)
        }
        let confidence: MatchConfidence = bestScore >= highConfidenceThreshold ? .high : .medium
        return .matched(winner, confidence: confidence, score: bestScore)
    }

    static func stringSimilarity(_ lhs: String, _ rhs: String) -> Double {
        guard !lhs.isEmpty && !rhs.isEmpty else {
            return 0
        }
        if lhs == rhs {
            return 1.0
        }
        let maxLength = max(lhs.count, rhs.count)
        guard maxLength <= 160 else {
            return 0
        }
        let lhsChars = Array(lhs)
        let rhsChars = Array(rhs)
        var previousRow = Array(0...rhsChars.count)
        for i in 0..<lhsChars.count {
            var currentRow = [i + 1]
            currentRow.reserveCapacity(rhsChars.count + 1)
            for j in 0..<rhsChars.count {
                let substitutionCost = lhsChars[i] == rhsChars[j] ? 0 : 1
                let value = min(
                    previousRow[j + 1] + 1,
                    currentRow[j] + 1,
                    previousRow[j] + substitutionCost
                )
                currentRow.append(value)
            }
            previousRow = currentRow
        }
        return 1.0 - Double(previousRow.last ?? maxLength) / Double(maxLength)
    }

    private static func computeArtistScore(
        primarySource: String,
        sourceTokens: Set<String>,
        candidateTokens: Set<String>
    ) -> Double {
        guard !sourceTokens.isEmpty && !candidateTokens.isEmpty else {
            return 0
        }
        if sourceTokens == candidateTokens || candidateTokens.isSubset(of: sourceTokens) {
            return 1.0
        }
        var sourceOverlap = 0.0
        for sourceToken in sourceTokens {
            sourceOverlap += bestTokenMatch(sourceToken, in: candidateTokens)
        }
        var candOverlap = 0.0
        for candToken in candidateTokens {
            candOverlap += bestTokenMatch(candToken, in: sourceTokens)
        }
        var score = max(
            sourceOverlap / Double(sourceTokens.count),
            candOverlap / Double(candidateTokens.count)
        )
        // 主唱/第一歌手命中时至少给 0.85，避免合作曲因署名人数量差异被误拒。
        if !primarySource.isEmpty && bestTokenMatch(primarySource, in: candidateTokens) >= 0.85 {
            score = max(score, 0.85)
        }
        return min(1.0, score)
    }

    private static func bestTokenMatch(_ target: String, in pool: Set<String>) -> Double {
        var best = 0.0
        for candidate in pool {
            if target == candidate {
                return 1.0
            }
            if min(target.count, candidate.count) >= 4 {
                let similarity = stringSimilarity(target, candidate)
                if similarity >= 0.85 {
                    best = max(best, similarity)
                }
            }
        }
        return best
    }

    private static func extractAnnotatedSections(from lowerTitle: String) -> [String] {
        var sections = [String]()
        if let regex = try? NSRegularExpression(pattern: bracketSectionPattern) {
            let range = NSRange(lowerTitle.startIndex..<lowerTitle.endIndex, in: lowerTitle)
            for match in regex.matches(in: lowerTitle, range: range) {
                if match.numberOfRanges >= 2, let group = Range(match.range(at: 1), in: lowerTitle) {
                    sections.append(String(lowerTitle[group]))
                }
            }
        }
        if let regex = try? NSRegularExpression(pattern: trailingDashSectionPattern) {
            let range = NSRange(lowerTitle.startIndex..<lowerTitle.endIndex, in: lowerTitle)
            if let match = regex.firstMatch(in: lowerTitle, range: range),
               match.numberOfRanges >= 2,
               let group = Range(match.range(at: 1), in: lowerTitle) {
                sections.append(String(lowerTitle[group]))
            }
        }
        return sections
    }

    private static func isCJKScalar(_ scalar: UnicodeScalar) -> Bool {
        switch scalar.value {
        case 0x3040...0x30FF, 0x3400...0x4DBF, 0x4E00...0x9FFF, 0xAC00...0xD7AF, 0xF900...0xFAFF:
            return true
        default:
            return false
        }
    }

    private static func isASCIILatinScalar(_ scalar: UnicodeScalar) -> Bool {
        return (0x41...0x5A).contains(scalar.value) || (0x61...0x7A).contains(scalar.value)
    }

    private static func sanitizeQueryText(_ value: String) -> String {
        let stripped = value.replacingOccurrences(of: queryNoisePattern, with: " ", options: .regularExpression)
        return stripped
            .replacingOccurrences(of: #"\s{2,}"#, with: " ", options: .regularExpression)
            .trimmingCharacters(in: .whitespacesAndNewlines)
    }

    private static func containsEnglishWord(_ keyword: String, in text: String) -> Bool {
        let escaped = NSRegularExpression.escapedPattern(for: keyword)
        return text.range(of: "\\b" + escaped + "\\b", options: .regularExpression) != nil
    }

    private static func splitArtists(_ value: String) -> [String] {
        guard let regex = try? NSRegularExpression(pattern: artistSplitPattern, options: [.caseInsensitive]) else {
            return [value]
        }
        let range = NSRange(value.startIndex..<value.endIndex, in: value)
        let sentinel = "\u{001F}"
        let replaced = regex.stringByReplacingMatches(in: value, range: range, withTemplate: sentinel)
        return replaced.components(separatedBy: sentinel)
    }

    private static func splitParentheticalAlias(_ value: String) -> (String, String)? {
        guard let regex = try? NSRegularExpression(pattern: parentheticalAliasPattern) else {
            return nil
        }
        let range = NSRange(value.startIndex..<value.endIndex, in: value)
        guard let match = regex.firstMatch(in: value, range: range),
              match.numberOfRanges >= 3,
              let firstRange = Range(match.range(at: 1), in: value),
              let secondRange = Range(match.range(at: 2), in: value) else {
            return nil
        }
        return (String(value[firstRange]), String(value[secondRange]))
    }

    private static func stripParenthetical(_ value: String) -> String {
        if let pair = splitParentheticalAlias(value) {
            return pair.0
        }
        return value
    }
}
