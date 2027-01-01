#include "Lyrics.h"
#include <QJsonArray>
#include <QTextBoundaryFinder>
#include <QSet>
#include <QXmlStreamReader>
#include <algorithm>
#include <cmath>

namespace AppleMusic::Song {
namespace {
// 极长行才按字素计数，保留 Swift String.count 对组合字符和表情符号的边界。
bool validLine(const QString &text) {
    if (text.size() <= 2000) {
        return !text.isEmpty();
    }
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, text);
    for (int count = 0; finder.toNextBoundary() >= 0; ++count) {
        if (count == 2000) {
            return false;
        }
    }
    return true;
}

int milliseconds(const QString &value) {
    if (value.isEmpty() || value.size() > 24) {
        return -1;
    }
    const auto parts = value.split(':');
    if (parts.size() > 3) {
        return -1;
    }
    double seconds = 0;
    for (const auto &part : parts) {
        bool ok = false;
        const auto field = part.toDouble(&ok);
        if (part.isEmpty() || part.front().isSpace() || part.back().isSpace() || !ok ||
            !std::isfinite(field) || field < 0) {
            return -1;
        }
        seconds = seconds * 60 + field;
    }
    return seconds < 86400 ? qRound(seconds * 1000) : -1;
}

using Rows = QList<QJsonObject>;

QJsonObject document(Rows rows, const QString &source, const QString &plain = {}, int offset = 0) {
    if (rows.size() > 5000 || plain.toUtf8().size() > 250000) {
        return {};
    }
    std::stable_sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
        return a["startMs"].toInt() < b["startMs"].toInt();
    });
    QJsonArray lines;
    QStringList texts;
    bool words = false;
    for (const auto &row : rows) {
        words |= !row["words"].toArray().isEmpty();
        texts.append(row["text"].toString());
        lines.append(row);
    }
    const auto text = lines.isEmpty() ? plain.trimmed() : texts.join('\n');
    if (text.isEmpty() || text.toUtf8().size() > 250000) {
        return {};
    }
    const auto timing = lines.isEmpty() ? "none" : "line";
    return {{"version", 1},       {"source", source}, {"timing", words ? "word" : timing},
            {"offsetMs", offset}, {"lines", lines},   {"plainText", text}};
}

Rows timed(const QString &text, int &offset) {
    Rows rows;
    QStringView input(text);
    while (!input.isEmpty()) {
        qsizetype n = 0;
        for (; n < input.size(); ++n) {
            const auto ch = input[n].unicode();
            if ((ch >= 10 && ch <= 13) || ch == 0x85 || ch == 0x2028 || ch == 0x2029) {
                break;
            }
        }
        auto line = input.first(n).trimmed();
        input = input.sliced(qMin(n + 1, input.size()));
        QList<int> times;
        while (line.startsWith('[')) {
            const auto end = line.indexOf(']');
            if (end <= 1) {
                break;
            }
            const auto tag = line.mid(1, end - 1).toString();
            if (tag.startsWith("offset:", Qt::CaseInsensitive)) {
                bool ok = false;
                const auto value = tag.mid(7).toInt(&ok);
                if (!ok || value < -60000 || value > 60000) {
                    break;
                }
                offset = value;
            } else {
                const auto ms = milliseconds(tag);
                if (ms < 0 || !tag.contains(':')) {
                    break;
                }
                times.append(ms);
            }
            line = line.mid(end + 1);
        }
        const auto content = line.trimmed().toString();
        if (!validLine(content)) {
            continue;
        }
        if (rows.size() + times.size() > 5000) {
            return {};
        }
        for (int start : times) {
            rows.append({{"startMs", start}, {"text", content}});
        }
    }
    return rows;
}

struct Paragraph {
    QJsonObject row;
    QJsonArray words;
    QJsonObject word;
    QString text;
    QString wordText;

    void append(const QString &part) {
        text += part;
        if (!word.isEmpty()) {
            wordText += part;
        } else if (!words.isEmpty() && part.trimmed().isEmpty() && !part.contains('\n')) {
            auto last = words.last().toObject();
            last["text"] = last["text"].toString() + part;
            words[words.size() - 1] = last;
        }
    }
};
}

QJsonObject lrc(const QString &synced, const QString &source, const QString &plain,
                const QString &translated) {
    int offset = 0;
    auto rows = timed(synced, offset);
    if (!translated.isEmpty()) {
        int ignored = 0;
        QHash<int, QString> translation;
        for (const auto &line : timed(translated, ignored)) {
            const auto ms = line["startMs"].toInt();
            translation.insert(ms, line["text"].toString());
        }
        for (auto &row : rows) {
            const auto value = translation.value(row["startMs"].toInt());
            if (!value.isEmpty()) {
                row["translation"] = value;
            }
        }
    }
    return document(rows, source, plain, offset);
}

// 仅接受无 DTD 的定长文档。保留逐字时间、内嵌译文和按 itunes:key 对应的头部译文。
QJsonObject ttml(const QByteArray &bytes, const QString &catalogId) {
    if (bytes.size() > 2000000 || !bytes.isValidUtf8() || bytes.contains("<!DOCTYPE") ||
        bytes.contains("<!ENTITY")) {
        return {};
    }
    QXmlStreamReader xml(bytes);
    xml.setNamespaceProcessing(false);
    QSet<QString> ids;
    QHash<QString, QString> translations;
    Rows rows;
    Paragraph line;
    int depth = 0;
    int inlineDepth = 0;
    int ignoredDepth = 0;
    bool chinese = false;
    QString target;
    QString translation;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference) {
            return {};
        }
        const auto name = xml.qualifiedName();
        if (xml.isStartElement()) {
            if (++depth > 48 || rows.size() > 5000) {
                return {};
            }
            // 忽略无时间戳的段落或注音时仍检查每层深度。
            if (ignoredDepth) {
                continue;
            }
            const auto attrs = xml.attributes();
            const auto lang = attrs.value("xml:lang");
            if (name == u"amll:meta" && attrs.value("key") == u"appleMusicId" &&
                attrs.hasAttribute("value")) {
                ids.insert(attrs.value("value").toString());
            } else if (name == u"translation") {
                chinese = lang.startsWith(u"zh");
            } else if (name == u"text" && chinese) {
                target = attrs.value("for").toString();
                translation.clear();
            } else if (name == u"p") {
                const auto start = milliseconds(attrs.value("begin").toString());
                if (start < 0) {
                    ignoredDepth = depth;
                    continue;
                }
                line = {};
                line.row["startMs"] = start;
                const auto end = milliseconds(attrs.value("end").toString());
                if (end > start) {
                    line.row["endMs"] = end;
                }
                const auto value = translations.value(attrs.value("itunes:key").toString());
                if (!value.isEmpty()) {
                    line.row["translation"] = value;
                }
            } else if (name == u"span" && !line.row.isEmpty() && !inlineDepth) {
                const auto role = attrs.value("ttm:role");
                if (role == u"x-translation" && (lang.isEmpty() || lang.startsWith(u"zh"))) {
                    inlineDepth = depth;
                    translation.clear();
                } else if (attrs.hasAttribute("ttm:role")) {
                    ignoredDepth = depth;
                } else {
                    const auto start = milliseconds(attrs.value("begin").toString());
                    const auto end = milliseconds(attrs.value("end").toString());
                    if (start >= 0 && end > start) {
                        line.word = {{"startMs", start}, {"endMs", end}};
                        line.wordText.clear();
                    }
                }
            }
        } else if (xml.isCharacters() && !ignoredDepth) {
            if (inlineDepth || !target.isEmpty()) {
                translation += xml.text();
            } else if (!line.row.isEmpty()) {
                line.append(xml.text().toString());
            }
        } else if (xml.isEndElement()) {
            if (ignoredDepth) {
                if (depth == ignoredDepth) {
                    ignoredDepth = 0;
                }
            } else if (inlineDepth) {
                if (depth == inlineDepth) {
                    if (!translation.trimmed().isEmpty() && !line.row.contains("translation")) {
                        line.row["translation"] = translation.trimmed();
                    }
                    inlineDepth = 0;
                }
            } else if (name == u"translation") {
                chinese = false;
            } else if (name == u"text" && !target.isEmpty()) {
                if (!translation.trimmed().isEmpty()) {
                    translations.insert(target, translation.trimmed());
                }
                target.clear();
            } else if (name == u"span" && !line.word.isEmpty()) {
                if (!line.wordText.isEmpty()) {
                    line.word["text"] = line.wordText;
                    line.words.append(line.word);
                }
                line.word = {};
            } else if (name == u"p" && !line.row.isEmpty()) {
                const auto text = line.text.trimmed();
                if (validLine(text)) {
                    line.row["text"] = text;
                    if (!line.words.isEmpty()) {
                        line.row["words"] = line.words;
                    }
                    rows.append(line.row);
                }
                line = {};
            }
            --depth;
        }
    }
    if (xml.hasError() || (!ids.isEmpty() && !ids.contains(catalogId))) {
        return {};
    }
    return document(rows, "amll");
}
}
