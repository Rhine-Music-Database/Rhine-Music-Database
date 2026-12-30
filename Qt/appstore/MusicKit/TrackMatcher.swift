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

    var canImport: Bool {
        isPlayable && !catalogId.isEmpty && !catalogId.hasPrefix("library-")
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

enum UnmatchReason: String, Error, Sendable {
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

    private static func fingerprint(_ recording: Recording, primary: String) -> String {
        let versions = recording.versions.map(\.rawValue).sorted().joined(separator: ",")
        let edition = recording.edition.sorted().joined(separator: ",")
        let guests = recording.guests.sorted().joined(separator: ",")
        return "\(recording.title.key)|\(normalizeKey(stripParenthetical(primary)))|\(versions)|\(edition)|\(guests)"
    }

    static func sourceFingerprint(for track: SourceTrack) -> String {
        fingerprint(Recording(track), primary: track.artists.first ?? "")
    }

    static func candidateFingerprint(for candidate: CatalogCandidate) -> String {
        fingerprint(Recording(candidate), primary: splitArtists(candidate.artistName).first ?? "")
    }

    /**
     * 为单首曲目生成按优先级排序、去重后的目录检索词列表。
     * 先用净化后的纯歌名+主歌手提高召回，再尝试双语拆分标题，最后回退纯歌名以覆盖跨语种歌手。
     */
    static func searchQueries(for track: SourceTrack) -> [SearchQuery] {
        let cleanBare = bareTitle(track.title)
        let title = Title(track.title)
        let cleanCore = sanitizeQueryText(title.cleaned)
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
            for part in title.translations {
                appendQuery("\(part) \(primaryArtist)", includesArtist: true)
            }
        } else {
            for part in title.translations {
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

    private static func evaluate(_ source: Recording, _ candidate: CatalogCandidate) -> Result<Rank, UnmatchReason> {
        guard candidate.canImport else { return .failure(.unplayable) }
        return rank(source, Recording(candidate), fromArtistQuery: candidate.fromArtistQuery)
    }

    static func evaluate(source: SourceTrack, candidate: CatalogCandidate) -> (score: Double, rejectReason: UnmatchReason?) {
        switch evaluate(Recording(source), candidate) {
        case .success(let rank): return (rank.importScore, nil)
        case .failure(let reason): return (0, reason)
        }
    }

    static func bestMatch(for source: SourceTrack, among candidates: [CatalogCandidate]) -> MatchDecision {
        let recording = Recording(source)
        var accepted = [(CatalogCandidate, Rank)]()
        var rejected = Set<UnmatchReason>()
        for candidate in candidates {
            switch evaluate(recording, candidate) {
            case .success(let rank): accepted.append((candidate, rank))
            case .failure(let reason): rejected.insert(reason)
            }
        }
        if Set(accepted.compactMap { $0.1.inferredTitle }).count > 1 {
            accepted.removeAll { $0.1.inferredTitle != nil }
            rejected.insert(.lowConfidence)
        }
        guard let (winner, rank) = accepted.min(by: { $0.1.precedes($1.1) }) else {
            let reasons: [UnmatchReason] = [.lowConfidence, .durationMismatch, .versionMismatch, .unplayable]
            return .unmatched(reason: reasons.first(where: rejected.contains) ?? .noCandidates)
        }
        let confidence: MatchConfidence = rank.importScore >= highConfidenceThreshold ? .high : .medium
        return .matched(winner, confidence: confidence, score: rank.importScore)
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

// Both lookup directions compare complete recording metadata. Provider-specific
// query generation and access to the network stay outside the comparison.
extension TrackMatcher {
    struct Title: Hashable {
        let original: String
        let cleaned: String
        let key: String
        let translations: [String]

        init(_ name: String) {
            original = name.precomposedStringWithCompatibilityMapping
            let simplified = original.applyingTransform(StringTransform("Hant-Hans"), reverse: false) ?? original
            let stripped = simplified.replacingOccurrences(
                of: #"(?i)\s*[(\[【](?:[^)\]】]*(?:同人曲|印象曲|original soundtrack)|original ver\.?|monster siren records)\s*[)\]】]"#,
                with: "", options: .regularExpression)
            cleaned = TrackMatcher.coreTitle(stripped.isEmpty ? simplified : stripped)
                .replacingOccurrences(of: #"(?i)\bpt\.?\s*(?=\d)"#, with: "Part ", options: .regularExpression)
                .replacingOccurrences(of: #"(?i)\bver\.?(?=\s*[\])】])"#, with: "Version", options: .regularExpression)
            key = Self.normalize(cleaned)
            if stripped != simplified, simplified.localizedCaseInsensitiveContains("original soundtrack"),
               let separator = cleaned.firstIndex(of: ":") {
                let track = cleaned[cleaned.index(after: separator)...].trimmingCharacters(in: .whitespaces)
                translations = track.count >= 3 ? [track] : []
            } else {
                translations = Self.pairedNames(cleaned)
            }
        }

        static func normalize(_ name: String) -> String {
            let normalized = TrackMatcher.normalizeKey(name)
            return normalized.isEmpty ? name : normalized
        }

        // Preserve numbered movements and parenthetical qualifiers in the original.
        // Only search queries may drop qualifiers with bareTitle.
        private static func pairedNames(_ name: String) -> [String] {
            guard name.range(of: #"\p{Han}.*\p{Han}"#, options: .regularExpression) != nil,
                  name.range(of: #"[a-zA-Z]"#, options: .regularExpression) != nil else { return [] }
            let patterns = [
                #"^(.*?\p{Han}.*?\p{Han}.*?)\s+(?:[-–—]\s+)?([a-zA-Z].*)$"#,
                #"^(.+?)\s*\(([^()]+)\)$"#,
                #"^(.+?)\s+[-–—]\s+(\p{Han}.*)$"#
            ]
            for pattern in patterns {
                guard let match = try? NSRegularExpression(pattern: pattern)
                    .firstMatch(in: name, range: NSRange(name.startIndex..., in: name)),
                      let first = Range(match.range(at: 1), in: name),
                      let second = Range(match.range(at: 2), in: name) else { continue }
                let a = String(name[first]), b = String(name[second])
                let (east, west) = a.range(of: #"\p{Han}"#, options: .regularExpression) == nil ? (b, a) : (a, b)
                guard east.range(of: #"\p{Han}.*\p{Han}"#, options: .regularExpression) != nil,
                      !east.hasSuffix("版"), east.range(of: #"\p{Han}.*[a-zA-Z]"#, options: .regularExpression) == nil,
                      west.range(of: #"\p{Han}"#, options: .regularExpression) == nil,
                      west.range(of: #"(?i)\b(?:ver|version|edit|edition|mix|part|vol|feat|live|remix|piano|instrumental|acoustic|cover|demo|karaoke|unplugged|remaster(?:ed)?)\b"#,
                                 options: .regularExpression) == nil,
                      TrackMatcher.normalizeKey(west).count >= 3 else { continue }
                return [east, west]
            }
            return []
        }
    }

    struct Recording: Hashable {
        let title: Title
        let artist: String
        let billing: [String]
        let artists: [String]
        let album: String
        let duration: Double
        let aliases: [String]

        init(_ source: SourceTrack) {
            self.init(title: source.title, artists: source.artists, album: source.album,
                      duration: Double(source.durationMs), aliases: source.aliases, artistAliases: source.artistAliases)
        }

        init(_ candidate: CatalogCandidate) {
            self.init(title: candidate.title, artists: [candidate.artistName], album: candidate.albumTitle,
                      duration: Double(candidate.durationMs))
        }

        init(title: String, artists: [String], album: String, duration: Double,
             aliases: [String] = [], display: String = "", artistAliases: [String] = []) {
            self.title = Title(title.trimmingCharacters(in: .whitespacesAndNewlines))
            self.aliases = aliases
            self.artist = display.isEmpty ? artists.first ?? "" : display
            self.billing = artists.isEmpty ? [display] : artists
            self.artists = artists + [display] + artistAliases
            self.album = album
            self.duration = duration
        }

        func sameVersion(as other: Recording) -> Bool {
            versions == other.versions && edition == other.edition
        }

        var artistKeys: Set<String> {
            // Treat a cast credit as a singer alias, without changing the displayed name.
            let credits = artists.map {
                $0.precomposedStringWithCompatibilityMapping
                    .replacingOccurrences(of: #"(?i)([(\[【])\s*(?:c\.?v|vo|vocal)[.:\s]+"#,
                                          with: "$1", options: .regularExpression)
                    .replacingOccurrences(of: #"^(\p{Han}{2,})_([a-zA-Z]{3,})$"#,
                                          with: "$1 ($2)", options: .regularExpression)
            }
            var keys = TrackMatcher.artistTokens(from: credits)
            if keys.contains("monstersirenrecords") { keys.insert("塞壬唱片msr") }
            for key in keys where key.range(of: #"^[\p{Katakana}\p{Hiragana}ー]{3,}$"#, options: .regularExpression) != nil {
                if let latin = key.applyingTransform(.toLatin, reverse: false) {
                    let token = TrackMatcher.normalizeKey(latin)
                    if !token.isEmpty { keys.insert(token) }
                }
            }
            return keys.union(guests)
        }

        // Use the actual billing, not aliases, guests or both names of a character/CV
        // pair, when deciding whether two disjoint artist lists could be translations.
        var creditedArtists: Set<String> {
            TrackMatcher.artistTokens(from: billing.map {
                $0.precomposedStringWithCompatibilityMapping.replacingOccurrences(
                    of: #"[(\[【][^)\]】]*[)\]】]"#, with: "", options: .regularExpression)
            })
        }

        var albumKey: String {
            let name = album.precomposedStringWithCompatibilityMapping
                .replacingOccurrences(of: #"(?i)\s*(?:-\s*EP$|(?:【通常盤】)?\s+歌[:：].+$)"#, with: "", options: .regularExpression)
                .replacingOccurrences(of: #"(?i)(\d+)(?:st|nd|rd|th)\s+season"#, with: "第$1期", options: .regularExpression)
            return Title.normalize(TrackMatcher.coreTitle(name))
        }

        // Many releases omit guests entirely. A different explicit guest list is
        // stronger evidence than a shared label or producer.
        var guests: Set<String> {
            TrackMatcher.artistTokens(from: TrackMatcher.extractFeaturedArtists(from: title.original))
        }

        var versions: Set<VersionTag> {
            var tags = TrackMatcher.extractVersionTags(from: title.original).union(TrackMatcher.extractVersionTags(from: album))
            if album.range(of: #"(?i)^live(?:\s+(?:at|in|from)\b|$)"#, options: .regularExpression) != nil {
                tags.insert(.live)
            }
            let name = title.original
            for (pattern, tag) in [(#"\blive\s+(?:at|in|from)\b"#, VersionTag.live),
                                   (#"\bremix\s+by\b"#, .remix),
                                   (#"\bpiano\s+solo\b|[(\[]piano[)\]]"#, .pianoOrOrchestral),
                                   (#"\bacoustic\s+session\b"#, .acoustic)] {
                if name.range(of: pattern, options: [.regularExpression, .caseInsensitive]) != nil {
                    tags.insert(tag)
                }
            }
            return tags
        }

        var edition: Set<String> {
            let text = TrackMatcher.toSimplified(title.original).replacingOccurrences(of: "’", with: "'")
            var markers = Set(["国语", "粤语", "日语版", "中文版", "英文版", "重录", "taylor's version", "radio edit",
                        "chinese ver", "japanese ver", "english ver", "rerecord", "re-record"]
                .filter { text.contains($0) })
            for label in ["explicit", "clean"] {
                if text.range(of: #"[(\[【]\s*"# + label + #"\s*[)\]】]|[-–—]\s*"# + label + #"$"#,
                              options: .regularExpression) != nil {
                    markers.insert(label)
                }
            }
            return markers
        }
    }

    struct Rank {
        // 5/4 = full title and all/some artists, 3 = declared alias,
        // 2 = inferred translation, 1 = cross-script album fallback.
        let tier: Int
        let album: Bool
        let delta: Double
        let inferredTitle: String?
        let remasterMismatch: Bool

        // Lower-confidence cross-script matches wait for the remaining search queries.
        var importScore: Double {
            let score: Double
            switch tier {
            case 5: score = 1
            case 4: score = 0.95
            case 3: score = 0.90
            case 2: score = highConfidenceThreshold
            default: score = autoAcceptThreshold
            }
            return remasterMismatch ? max(autoAcceptThreshold, score - 0.03) : score
        }

        func precedes(_ other: Rank) -> Bool {
            if tier != other.tier { return tier > other.tier }
            if (delta <= 100) != (other.delta <= 100) { return delta <= 100 }
            if remasterMismatch != other.remasterMismatch { return !remasterMismatch }
            if album != other.album { return album }
            return delta < other.delta
        }
    }

    static func rank(_ source: Recording, _ candidate: Recording,
                     fromArtistQuery: Bool = false) -> Result<Rank, UnmatchReason> {
        let duration = candidate.duration
        let timed = source.duration > 0 && duration > 0
        let delta = timed ? abs(source.duration - duration) : Double.infinity
        guard !timed || delta <= 4000 else { return .failure(.durationMismatch) }

        let a = source.title, b = candidate.title
        guard !a.key.isEmpty, !b.key.isEmpty else { return .failure(.lowConfidence) }
        let direct = a.key == b.key || Title.normalize(a.original) == Title.normalize(b.original)
        let declared = !direct && (candidate.aliases.contains { Title($0).key == a.key } ||
                                   source.aliases.contains { Title($0).key == b.key })
        let inferred = !direct && !declared
        if inferred {
            let translated = delta <= 100 && (
                b.translations.contains { Title.normalize($0) == a.key } ||
                a.translations.contains { Title.normalize($0) == b.key }
            )
            if !translated {
                // Diagnose an appended version tag without scanning the title and
                // album of every unrelated search result for version keywords.
                if (a.key.hasPrefix(b.key) || b.key.hasPrefix(a.key)) && !source.sameVersion(as: candidate) {
                    return .failure(.versionMismatch)
                }
                return .failure(.lowConfidence)
            }
        }
        guard source.sameVersion(as: candidate) else { return .failure(.versionMismatch) }

        func accepted(_ tier: Int, album: Bool) -> Result<Rank, UnmatchReason> {
            .success(Rank(tier: tier, album: album, delta: delta, inferredTitle: inferred ? b.key : nil,
                          remasterMismatch: isRemastered(a.original) != isRemastered(b.original)))
        }

        let lhs = source.artistKeys, rhs = candidate.artistKeys
        let album = source.albumKey
        // A self-titled single adds no independent evidence for a common title.
        let otherAlbum = candidate.albumKey
        let sameAlbum = !album.isEmpty && album == otherAlbum
        let distinctAlbum = sameAlbum && album != a.key && album != b.key
        let guests = source.guests, otherGuests = candidate.guests
        if !guests.isEmpty && !otherGuests.isEmpty && guests.isDisjoint(with: otherGuests) { return .failure(.lowConfidence) }
        if !lhs.isDisjoint(with: rhs) {
            if !guests.isEmpty || !otherGuests.isEmpty {
                // A guest on one title can also be listed as a regular artist on either side.
                let featured = guests.union(otherGuests)
                let left = lhs.subtracting(featured), right = rhs.subtracting(featured)
                guard !left.isDisjoint(with: right) else { return .failure(.lowConfidence) }
                let missingGuest = guests.isEmpty ? otherGuests.isDisjoint(with: lhs) : guests.isDisjoint(with: rhs)
                if missingGuest && !left.isSubset(of: rhs) && !right.isSubset(of: lhs) { return .failure(.lowConfidence) }
            }
            // Aliases improve recall but must never demote an exact billing.
            let billing = source.creditedArtists
            let exact = timed && !billing.isEmpty && billing == candidate.creditedArtists
            let tier = direct ? (exact ? 5 : 4) : (declared ? 3 : 2)
            return accepted(tier, album: distinctAlbum)
        }

        func hasCJK(_ name: String) -> Bool {
            name.range(of: #"[\p{Han}\p{Hiragana}\p{Katakana}\p{Hangul}]"#, options: .regularExpression) != nil
        }
        guard direct, delta <= 2000 else { return .failure(.lowConfidence) }
        let left = source.creditedArtists, right = candidate.creditedArtists
        guard !left.isEmpty, left.count == right.count,
              (left.allSatisfy(hasCJK) && !right.contains(where: hasCJK)) ||
              (right.allSatisfy(hasCJK) && !left.contains(where: hasCJK)) else { return .failure(.lowConfidence) }
        // Apple may return a romanized album (叶惠美 / Ye Hui Mei). Searching by
        // artist alone is insufficient evidence for a different billed name.
        if !sameAlbum {
            guard fromArtistQuery, !album.isEmpty, !otherAlbum.isEmpty,
                  album != a.key, otherAlbum != b.key,
                  let lhs = album.applyingTransform(.toLatin, reverse: false),
                  let rhs = otherAlbum.applyingTransform(.toLatin, reverse: false),
                  !normalizeKey(lhs).isEmpty, normalizeKey(lhs) == normalizeKey(rhs) else {
                return .failure(.lowConfidence)
            }
        } else if !distinctAlbum {
            guard delta <= 100, a.key.count >= 6, a.key == b.key else { return .failure(.lowConfidence) }
        }
        return accepted(1, album: distinctAlbum)
    }
}
