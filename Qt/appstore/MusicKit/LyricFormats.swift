import Foundation

enum LyricFormats {
    static func milliseconds(_ value: String?) -> Int? {
        guard let value, !value.isEmpty, value.count <= 24 else { return nil }
        let parts = value.split(separator: ":", omittingEmptySubsequences: false)
        guard parts.count <= 3 else { return nil }
        var seconds = 0.0
        for part in parts {
            guard let n = Double(part), n >= 0, n.isFinite else { return nil }
            seconds = seconds * 60 + n
        }
        return seconds < 86400 ? Int((seconds * 1000).rounded()) : nil
    }

    static func document(_ lines: [Object], source: String, plain: String = "", offset: Int = 0) -> Object? {
        guard lines.count <= 5000, plain.utf8.count <= 250000 else { return nil }
        let ordered = lines.sorted { ($0["startMs"] as? Int ?? 0) < ($1["startMs"] as? Int ?? 0) }
        let text = ordered.isEmpty ? plain.trimmingCharacters(in: .whitespacesAndNewlines)
            : ordered.map { $0.text("text") }.joined(separator: "\n")
        guard !text.isEmpty, text.utf8.count <= 250000 else { return nil }
        let words = ordered.contains { $0["words"] != nil }
        return ["version": 1, "timing": words ? "word" : ordered.isEmpty ? "none" : "line",
                "source": source, "plainText": text, "lines": ordered, "offsetMs": offset]
    }

    private static func timedLines(_ text: String) -> ([Object], Int) {
        var lines = [Object]()
        var offset = 0
        for row in text.split(whereSeparator: \.isNewline) {
            var rest = row[...]
            var times = [Int]()
            while rest.first == "[", let end = rest.firstIndex(of: "]") {
                let tag = String(rest[rest.index(after: rest.startIndex)..<end])
                if tag.lowercased().hasPrefix("offset:"), let n = Int(tag.dropFirst(7)), (-60000...60000).contains(n) {
                    offset = n
                } else if tag.contains(":"), let ms = milliseconds(tag) {
                    times.append(ms)
                } else { break }
                rest = rest[rest.index(after: end)...]
            }
            let content = rest.trimmingCharacters(in: .whitespacesAndNewlines)
            guard !content.isEmpty, content.count <= 2000 else { continue }
            guard lines.count + times.count <= 5000 else { return ([], offset) }
            for time in times { lines.append(["startMs": time, "text": content]) }
        }
        return (lines, offset)
    }

    static func lrc(_ synced: String, plain: String, translation: String = "", source: String = "lrclib") -> Object? {
        var (lines, offset) = timedLines(synced)
        if !translation.isEmpty && !lines.isEmpty {
            let (translatedLines, _) = timedLines(translation)
            var translations = [Int: String]()
            for row in translatedLines {
                if let start = row["startMs"] as? Int {
                    let value = row.text("text")
                    if !value.isEmpty { translations[start] = value }
                }
            }
            if !translations.isEmpty {
                for index in lines.indices {
                    if let start = lines[index]["startMs"] as? Int, let value = translations[start] {
                        lines[index]["translation"] = value
                    }
                }
            }
        }
        return document(lines, source: source, plain: plain, offset: offset)
    }

    static func ttml(_ data: Data, catalogID: String) -> Object? {
        guard data.count <= 2_000_000, let xml = String(data: data, encoding: .utf8),
            !xml.contains("<!DOCTYPE"), !xml.contains("<!ENTITY") else { return nil }
        let delegate = TTML()
        let parser = XMLParser(data: data)
        parser.shouldResolveExternalEntities = false
        parser.delegate = delegate
        guard parser.parse(), delegate.ids.isEmpty || delegate.ids.contains(catalogID) else { return nil }
        return document(delegate.lines, source: "amll")
    }
}

private final class TTML: NSObject, XMLParserDelegate {
    var ids = Set<String>()
    var lines = [Object]()
    private var translations = [String: String]()
    private var headLanguage = ""
    private var target: String?
    private var translated = ""
    private var line: Object?
    private var text = ""
    private var words = [Object]()
    private var word: Object?
    private var wordText = ""
    private var depth = 0
    private var ignored = 0
    private var inlineTranslation = 0

    func parser(_ parser: XMLParser, didStartElement name: String, namespaceURI: String?,
                qualifiedName: String?, attributes a: [String: String]) {
        depth += 1
        guard depth <= 48, lines.count <= 5000 else { parser.abortParsing(); return }
        guard ignored == 0 else { return }
        let lang = a["xml:lang"] ?? ""
        switch name {
        case "amll:meta":
            if a["key"] == "appleMusicId", let id = a["value"] { ids.insert(id) }
        case "translation": headLanguage = lang
        case "text" where headLanguage.hasPrefix("zh"):
            target = a["for"]
            translated = ""
        case "p":
            guard let start = LyricFormats.milliseconds(a["begin"]) else { ignored = depth; return }
            line = ["startMs": start]
            if let end = LyricFormats.milliseconds(a["end"]), end > start { line?["endMs"] = end }
            if let key = a["itunes:key"], let t = translations[key] { line?["translation"] = t }
            text = ""
            words = []
        case "span" where line != nil && inlineTranslation == 0:
            if let role = a["ttm:role"] {
                if role == "x-translation", lang.isEmpty || lang.hasPrefix("zh") {
                    inlineTranslation = depth
                    translated = ""
                } else { ignored = depth }
            } else if let start = LyricFormats.milliseconds(a["begin"]),
                      let end = LyricFormats.milliseconds(a["end"]), end > start {
                word = ["startMs": start, "endMs": end]
                wordText = ""
            }
        default: break
        }
    }

    func parser(_ parser: XMLParser, foundCharacters string: String) {
        guard ignored == 0 else { return }
        if target != nil || inlineTranslation != 0 {
            translated += string
        } else if line != nil {
            text += string
            if word != nil { wordText += string }
            else if !words.isEmpty && string.allSatisfy(\.isWhitespace) && !string.contains("\n") {
                let last = words.count - 1
                words[last]["text"] = words[last].text("text") + string
            }
        }
    }

    func parser(_ parser: XMLParser, didEndElement name: String, namespaceURI: String?, qualifiedName: String?) {
        defer { depth -= 1 }
        if ignored != 0 {
            if ignored == depth { ignored = 0 }
            return
        }
        let trimmed = translated.trimmingCharacters(in: .whitespacesAndNewlines)
        if inlineTranslation != 0 {
            if inlineTranslation == depth {
                if !trimmed.isEmpty && line?["translation"] == nil { line?["translation"] = trimmed }
                inlineTranslation = 0
            }
            return
        }
        switch name {
        case "translation": headLanguage = ""
        case "text":
            if let target, !trimmed.isEmpty { translations[target] = trimmed }
            target = nil
        case "span":
            if var w = word, !wordText.isEmpty {
                w["text"] = wordText
                words.append(w)
            }
            word = nil
        case "p":
            let original = text.trimmingCharacters(in: .whitespacesAndNewlines)
            if var row = line, !original.isEmpty, original.count <= 2000 {
                row["text"] = original
                if !words.isEmpty { row["words"] = words }
                lines.append(row)
            }
            line = nil
        default: break
        }
    }
}
