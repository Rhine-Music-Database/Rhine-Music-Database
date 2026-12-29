#include "LyricsScript.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QStringDecoder>
#include <QtGlobal>
#include <algorithm>
#include <memory>
#include <mutex>
#include <vector>

static void initLyricsScriptResource() {
    Q_INIT_RESOURCE(rhine_lyrics_script);
}

namespace {

constexpr quint32 kMaxCodePointBits = 21;
constexpr quint64 kCodePointMask = (quint64(1) << kMaxCodePointBits) - 1;

struct TrieNode {
    int firstEdge = 0;
    int edgeCount = 0;
    int valueIndex = -1;
};

struct TrieEdge {
    char32_t codePoint = 0;
    int next = 0;
};

struct Dictionary {
    std::vector<TrieNode> nodes;
    std::vector<TrieEdge> edges;
    QHash<char32_t, int> singles;
    std::vector<QString> values;
};

struct RawEdge {
    quint64 key = 0;
    int next = 0;
};

void ensureResources() {
    static const int initialized = (initLyricsScriptResource(), 0);
    Q_UNUSED(initialized);
}

void decodeAt(const QChar *data, qsizetype size, qsizetype pos, char32_t &codePoint, qsizetype &step) {
    const ushort unit = data[pos].unicode();
    codePoint = unit;
    step = 1;
    if (unit >= 0xD800 && unit <= 0xDBFF && pos + 1 < size) {
        const ushort low = data[pos + 1].unicode();
        if (low >= 0xDC00 && low <= 0xDFFF) {
            codePoint = 0x10000u + ((char32_t(unit) - 0xD800u) << 10) + (char32_t(low) - 0xDC00u);
            step = 2;
        }
    }
}

qsizetype codePointCount(const QChar *data, qsizetype size) {
    qsizetype count = 0;
    for (qsizetype pos = 0; pos < size; ++count) {
        char32_t codePoint = 0;
        qsizetype step = 1;
        decodeAt(data, size, pos, codePoint, step);
        pos += step;
    }
    return count;
}

bool readTableText(const QString &path, QString &content, QString &error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("无法读取词典资源 %1").arg(path);
        return false;
    }
    const QByteArray raw = file.readAll();
    if (raw.isEmpty()) {
        error = QStringLiteral("词典资源为空 %1").arg(path);
        return false;
    }
    QStringDecoder decoder(QStringDecoder::Utf8);
    content = decoder.decode(raw);
    if (decoder.hasError()) {
        error = QStringLiteral("词典资源不是有效 UTF-8 %1").arg(path);
        return false;
    }
    return true;
}

bool insertPhrase(Dictionary &dictionary, const QChar *key, qsizetype keySize, const QString &value,
                  QHash<quint64, int> &transitions, QString &error) {
    int node = 0;
    for (qsizetype pos = 0; pos < keySize;) {
        char32_t codePoint = 0;
        qsizetype step = 1;
        decodeAt(key, keySize, pos, codePoint, step);
        const quint64 edgeKey = (quint64(node) << kMaxCodePointBits) | quint64(codePoint);
        const auto hit = transitions.constFind(edgeKey);
        if (hit == transitions.cend()) {
            const int next = int(dictionary.nodes.size());
            dictionary.nodes.push_back(TrieNode{});
            transitions.insert(edgeKey, next);
            node = next;
        } else {
            node = hit.value();
        }
        pos += step;
    }
    if (dictionary.nodes[size_t(node)].valueIndex >= 0) {
        error = QStringLiteral("短语词典存在重复键");
        return false;
    }
    dictionary.nodes[size_t(node)].valueIndex = int(dictionary.values.size());
    dictionary.values.push_back(value);
    return true;
}

bool loadTable(const QString &path, Dictionary &dictionary, bool singleCharacters,
               QHash<quint64, int> &transitions, QString &error) {
    QString content;
    if (!readTableText(path, content, error)) {
        return false;
    }
    const QChar *data = content.constData();
    const qsizetype size = content.size();
    qsizetype start = 0;
    qsizetype rows = 0;
    while (start < size) {
        qsizetype end = content.indexOf(QLatin1Char('\n'), start);
        const bool lastRow = end < 0;
        if (lastRow) {
            end = size;
        }
        const qsizetype length = end - start;
        if (length <= 0 || data[end - 1] == QLatin1Char('\r')) {
            error = QStringLiteral("词典资源格式错误 %1 行 %2").arg(path).arg(rows + 1);
            return false;
        }
        const QChar *line = data + start;
        qsizetype tab = -1;
        for (qsizetype at = 0; at < length; ++at) {
            if (line[at] == QLatin1Char('\t')) {
                if (tab >= 0) {
                    error = QStringLiteral("词典资源格式错误 %1 行 %2").arg(path).arg(rows + 1);
                    return false;
                }
                tab = at;
            }
        }
        if (tab <= 0 || tab >= length - 1) {
            error = QStringLiteral("词典资源格式错误 %1 行 %2").arg(path).arg(rows + 1);
            return false;
        }
        const QChar *key = line;
        const qsizetype keySize = tab;
        const QChar *target = line + tab + 1;
        const qsizetype targetSize = length - tab - 1;
        const qsizetype keyCount = codePointCount(key, keySize);
        if (keyCount != codePointCount(target, targetSize)) {
            error = QStringLiteral("词典条目码点长度不一致 %1 行 %2").arg(path).arg(rows + 1);
            return false;
        }
        const QString value(target, targetSize);
        if (singleCharacters) {
            if (keyCount != 1) {
                error = QStringLiteral("单字词典键不是单码点 %1 行 %2").arg(path).arg(rows + 1);
                return false;
            }
            char32_t codePoint = 0;
            qsizetype step = 1;
            decodeAt(key, keySize, 0, codePoint, step);
            if (dictionary.singles.contains(codePoint)) {
                error = QStringLiteral("单字词典存在重复键 %1 行 %2").arg(path).arg(rows + 1);
                return false;
            }
            const int index = int(dictionary.values.size());
            dictionary.values.push_back(value);
            dictionary.singles.insert(codePoint, index);
        } else if (!insertPhrase(dictionary, key, keySize, value, transitions, error)) {
            error += QStringLiteral(" %1 行 %2").arg(path).arg(rows + 1);
            return false;
        }
        ++rows;
        if (lastRow) {
            break;
        }
        start = end + 1;
    }
    if (rows == 0) {
        error = QStringLiteral("词典资源没有条目 %1").arg(path);
        return false;
    }
    return true;
}

std::shared_ptr<const Dictionary> buildDictionary(LyricsScript::Mode mode, QString &error) {
    const bool simplified = mode == LyricsScript::Mode::Simplified;
    const QString phrasePath =
        simplified ? QStringLiteral(":/lyrics-script/ts-phrases.tsv")
                   : QStringLiteral(":/lyrics-script/st-phrases.tsv");
    const QString characterPath =
        simplified ? QStringLiteral(":/lyrics-script/ts-characters.tsv")
                   : QStringLiteral(":/lyrics-script/st-characters.tsv");
    auto dictionary = std::make_shared<Dictionary>();
    dictionary->nodes.push_back(TrieNode{});
    QHash<quint64, int> transitions;
    transitions.reserve(262144);
    if (!loadTable(phrasePath, *dictionary, false, transitions, error)) {
        return {};
    }
    if (!loadTable(characterPath, *dictionary, true, transitions, error)) {
        return {};
    }
    std::vector<RawEdge> rawEdges;
    rawEdges.reserve(size_t(transitions.size()));
    for (auto it = transitions.cbegin(); it != transitions.cend(); ++it) {
        rawEdges.push_back(RawEdge{it.key(), it.value()});
    }
    std::sort(rawEdges.begin(), rawEdges.end(),
              [](const RawEdge &left, const RawEdge &right) { return left.key < right.key; });
    dictionary->edges.resize(rawEdges.size());
    for (size_t at = 0; at < rawEdges.size(); ++at) {
        const quint32 nodeIndex = quint32(rawEdges[at].key >> kMaxCodePointBits);
        const char32_t codePoint = char32_t(rawEdges[at].key & kCodePointMask);
        TrieNode &node = dictionary->nodes[size_t(nodeIndex)];
        if (node.edgeCount == 0) {
            node.firstEdge = int(at);
        }
        ++node.edgeCount;
        dictionary->edges[at] = TrieEdge{codePoint, rawEdges[at].next};
    }
    return dictionary;
}

struct DirectionState {
    std::mutex mutex;
    std::shared_ptr<const Dictionary> dictionary;
    bool failed = false;
    bool warned = false;
};

DirectionState &stateFor(LyricsScript::Mode mode) {
    static DirectionState simplified;
    static DirectionState traditional;
    return mode == LyricsScript::Mode::Simplified ? simplified : traditional;
}

std::shared_ptr<const Dictionary> dictionaryFor(LyricsScript::Mode mode) {
    if (mode != LyricsScript::Mode::Simplified && mode != LyricsScript::Mode::Traditional) {
        return {};
    }
    DirectionState &state = stateFor(mode);
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.dictionary) {
        return state.dictionary;
    }
    if (state.failed) {
        return {};
    }
    ensureResources();
    QString error;
    std::shared_ptr<const Dictionary> dictionary = buildDictionary(mode, error);
    if (!dictionary) {
        state.failed = true;
        if (!state.warned) {
            state.warned = true;
            qWarning().noquote() << "LyricsScript: dictionary unavailable, falling back to original text:"
                                 << error;
        }
        return {};
    }
    state.dictionary = dictionary;
    return dictionary;
}

QString convertWithDictionary(const QString &text, const Dictionary &dictionary) {
    if (text.isEmpty()) {
        return {};
    }
    const QChar *data = text.constData();
    const qsizetype size = text.size();
    QString result;
    result.reserve(size + 8);
    qsizetype pos = 0;
    while (pos < size) {
        int bestValue = -1;
        qsizetype bestEnd = pos;
        int nodeIndex = 0;
        qsizetype cursor = pos;
        while (cursor < size) {
            char32_t codePoint = 0;
            qsizetype step = 1;
            decodeAt(data, size, cursor, codePoint, step);
            const TrieNode &node = dictionary.nodes[size_t(nodeIndex)];
            int low = 0;
            int high = node.edgeCount;
            while (low < high) {
                const int middle = low + (high - low) / 2;
                if (dictionary.edges[size_t(node.firstEdge + middle)].codePoint < codePoint) {
                    low = middle + 1;
                } else {
                    high = middle;
                }
            }
            if (low >= node.edgeCount ||
                dictionary.edges[size_t(node.firstEdge + low)].codePoint != codePoint) {
                break;
            }
            nodeIndex = dictionary.edges[size_t(node.firstEdge + low)].next;
            cursor += step;
            const int valueIndex = dictionary.nodes[size_t(nodeIndex)].valueIndex;
            if (valueIndex >= 0) {
                bestValue = valueIndex;
                bestEnd = cursor;
            }
        }
        if (bestValue >= 0) {
            result.append(dictionary.values[size_t(bestValue)]);
            pos = bestEnd;
            continue;
        }
        char32_t codePoint = 0;
        qsizetype step = 1;
        decodeAt(data, size, pos, codePoint, step);
        const auto single = dictionary.singles.constFind(codePoint);
        if (single != dictionary.singles.cend()) {
            result.append(dictionary.values[size_t(single.value())]);
        } else {
            result.append(data + pos, step);
        }
        pos += step;
    }
    return result;
}

bool boundaryInsideSurrogatePair(const QString &text, qsizetype boundary) {
    if (boundary <= 0 || boundary >= text.size()) {
        return false;
    }
    const ushort high = text.at(boundary - 1).unicode();
    const ushort low = text.at(boundary).unicode();
    return high >= 0xD800 && high <= 0xDBFF && low >= 0xDC00 && low <= 0xDFFF;
}

// 词典保证转换前后码点数相同，但 UTF-16 单元数可能改变。整行只转换一次，
// 按原文中的顺序定位时间戳覆盖的片段，跳过 TTML 中没有时间戳的标点和空白。
QJsonArray convertWords(QJsonArray words, const QString &source, const QString &converted,
                        const Dictionary &dictionary) {
    qsizetype sourceOffset = 0;
    qsizetype convertedOffset = 0;
    const auto advanceTo = [&](qsizetype end) {
        while (sourceOffset < end) {
            char32_t codePoint;
            qsizetype step;
            decodeAt(source.constData(), source.size(), sourceOffset, codePoint, step);
            sourceOffset += step;
            decodeAt(converted.constData(), converted.size(), convertedOffset, codePoint, step);
            convertedOffset += step;
        }
    };
    for (qsizetype i = 0; i < words.size(); ++i) {
        auto word = words.at(i).toObject();
        const auto text = word.value("text").toString();
        const auto token = QStringView(text).trimmed();
        if (token.isEmpty()) {
            continue;
        }
        const auto start = source.indexOf(token, sourceOffset);
        const auto end = start + token.size();
        if (start < 0 || boundaryInsideSurrogatePair(source, start) || boundaryInsideSurrogatePair(source, end)) {
            // 不完整或与原文不一致的逐字数据不能覆盖已正确转换的整行。
            word["text"] = convertWithDictionary(text, dictionary);
        } else {
            advanceTo(start);
            const auto from = convertedOffset;
            advanceTo(end);
            auto aligned = text;
            aligned.replace(token.data() - text.constData(), token.size(), converted.mid(from, convertedOffset - from));
            word["text"] = aligned;
        }
        words[i] = word;
    }
    return words;
}

QJsonObject convertDocumentWithDictionary(const QJsonObject &document, const Dictionary &dictionary) {
    QJsonObject result = document;
    if (const auto plain = document.value("plainText"); plain.isString()) {
        result["plainText"] = convertWithDictionary(plain.toString(), dictionary);
    }
    for (const auto &key : {QStringLiteral("lines"), QStringLiteral("plainLines")}) {
        auto rows = document.value(key).toArray();
        if (rows.isEmpty()) {
            continue;
        }
        for (qsizetype i = 0; i < rows.size(); ++i) {
            if (!rows.at(i).isObject()) {
                continue;
            }
            auto line = rows.at(i).toObject();
            const auto text = line.value("text");
            const auto source = text.toString();
            const auto converted = convertWithDictionary(source, dictionary);
            if (text.isString()) {
                line["text"] = converted;
            }
            if (const auto translation = line.value("translation"); translation.isString()) {
                line["translation"] = convertWithDictionary(translation.toString(), dictionary);
            }
            if (const auto words = line.value("words").toArray(); !words.isEmpty()) {
                line["words"] = convertWords(words, source, converted, dictionary);
            }
            rows[i] = line;
        }
        result[key] = rows;
    }
    return result;
}

} // namespace

namespace LyricsScript {

Mode modeFromPreference(const QString &value) {
    if (value == QStringLiteral("simplified")) {
        return Mode::Simplified;
    }
    if (value == QStringLiteral("traditional")) {
        return Mode::Traditional;
    }
    return Mode::Original;
}

QString convertText(const QString &text, Mode mode) {
    if (mode == Mode::Original || text.isEmpty()) {
        return text;
    }
    const std::shared_ptr<const Dictionary> dictionary = dictionaryFor(mode);
    if (!dictionary) {
        return text;
    }
    return convertWithDictionary(text, *dictionary);
}

QJsonObject convertDocument(const QJsonObject &document, Mode mode) {
    if (mode == Mode::Original || document.isEmpty()) {
        return document;
    }
    const std::shared_ptr<const Dictionary> dictionary = dictionaryFor(mode);
    if (!dictionary) {
        return document;
    }
    return convertDocumentWithDictionary(document, *dictionary);
}

bool resetFailedLoads() {
    bool hadFailure = false;
    for (const Mode mode : {Mode::Simplified, Mode::Traditional}) {
        DirectionState &state = stateFor(mode);
        std::lock_guard<std::mutex> lock(state.mutex);
        if (state.failed) {
            hadFailure = true;
            state.failed = false;
        }
    }
    return hadFailure;
}

} // namespace LyricsScript
