#include "WebSongFormats.h"
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>
#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace WebSongFormats {
namespace {
QJsonArray first(const QJsonArray &rows, int limit) {
    QJsonArray result;
    for (int index = 0; index < qMin(limit, int(rows.size())); ++index) {
        result.append(rows.at(index));
    }
    return result;
}

QString fold(QString value) {
    value = value.left(640).normalized(QString::NormalizationForm_KC).toCaseFolded();
#ifdef Q_OS_MACOS
    static const QRegularExpression han("\\p{Han}");
    if (value.contains(han)) {
        const auto original = value.toCFString();
        const auto text = CFStringCreateMutableCopy(nullptr, 0, original);
        CFStringTransform(text, nullptr, CFSTR("Hant-Hans"), false);
        value = QString::fromCFString(text);
        CFRelease(text);
        CFRelease(original);
    }
#endif
    static const QRegularExpression accent("\\p{Mn}+");
    return value.normalized(QString::NormalizationForm_D).remove(accent);
}

QString key(QString value) {
    static const QRegularExpression punctuation("[^\\p{L}\\p{N}]+");
    return value.remove(punctuation);
}

bool cjk(const QString &value) {
    static const QRegularExpression pattern("[\\p{Han}\\p{Hiragana}\\p{Katakana}\\p{Hangul}]");
    return value.contains(pattern);
}

QSet<QString> versions(const QString &value) {
    static const QRegularExpression pattern(
        R"(\b(live|instrumental|acoustic|remix|karaoke|piano|cover|demo|edit|sped up|slowed|clean|explicit|unplugged|re-recorded)\b|现场|伴奏|翻唱|重录|不插电|纯音乐|钢琴|中文版|日文版|英文版|粤语版)",
        QRegularExpression::UseUnicodePropertiesOption);
    QSet<QString> tags;
    auto it = pattern.globalMatch(value);
    while (it.hasNext()) {
        tags.insert(it.next().captured());
    }
    return tags;
}

QSet<QString> artistNames(const QString &value) {
    static const QRegularExpression split(
        R"(\s*(?:&|,|、|/|×|\+|;)\s*|\s+(?:feat\.?|ft\.?|featuring|with|and|x)\s+)");
    static const QRegularExpression voice(R"(^.*\(\s*(?:cv|vo)[.:\s]+([^)]+)\)$)");
    QSet<QString> names;
    for (auto name : fold(value).split(split, Qt::SkipEmptyParts)) {
        const auto normalized = key(name.replace(voice, "\\1"));
        if (!normalized.isEmpty()) {
            names.insert(normalized);
        }
    }
    return names;
}

struct Title {
    QString cleaned;
    QString name;
    QSet<QString> alternatives;
    QStringList translations;
    QSet<QString> guests;

    explicit Title(QString value) {
        static const QRegularExpression guest(
            R"((?:[\[(]|\s)(?:feat\.?|ft\.?|featuring|with)\s+([^\])]+)[\])]?)");
        static const QRegularExpression extra(
            R"([\[(【][^\])】]*?(?:主题曲|同人曲|印象曲|插曲|片尾曲|片头曲|推广曲)[^\])】]*[\])】])");
        static const QRegularExpression part(R"(\bpt\.\s*(?=\d))");
        static const QRegularExpression pair(R"(^(.+?)\s*[\[(]([^\])]+)[\])]$)");
        static const QRegularExpression suffix(R"(^((?:[^a-z]*\p{Han}[^a-z]*)|(?:[a-z].*?))\s+(.+)$)");
        cleaned = fold(value);
        auto it = guest.globalMatch(cleaned);
        while (it.hasNext()) {
            guests.unite(artistNames(it.next().captured(1)));
        }
        cleaned = cleaned.remove(guest).remove(extra).replace(part, "part").simplified();
        name = key(cleaned);
        for (const auto *pattern : {&pair, &suffix}) {
            const auto match = pattern->match(cleaned);
            const auto left = key(match.captured(1));
            const auto right = key(match.captured(2));
            if (!left.isEmpty() && !right.isEmpty() && cjk(left) != cjk(right) && !right.startsWith("part") &&
                !right.startsWith("pt")) {
                alternatives.insert(left);
                alternatives.insert(right);
                translations = {match.captured(1).trimmed(), match.captured(2).trimmed()};
                break;
            }
        }
    }
};

struct Recording {
    Title title;
    QString album;
    QSet<QString> tags;
    QSet<QString> artists;
    QSet<QString> credited;
    QSet<QString> aliases;
    double duration;

    explicit Recording(const QJsonObject &item)
        : title(item["title"].toString(item["name"].toString())),
          duration(item["duration"].toDouble(item["dt"].toDouble())) {
        auto albumName = item["album"].toString(item["album"].toObject()["name"].toString());
        if (albumName.isEmpty()) {
            albumName = item["al"].toObject()["name"].toString();
        }
        albumName = fold(albumName);
        album = key(albumName);
        tags = versions(title.cleaned + ' ' + albumName);
        auto rows = item["artists"].toArray();
        if (rows.isEmpty()) {
            rows = item["ar"].toArray();
        }
        for (const auto &entry : first(rows, 16)) {
            const auto artist = entry.toObject();
            credited.unite(artistNames(artist["name"].toString()));
            for (const auto *field : {"alias", "alia", "transNames"}) {
                for (const auto &alias : first(artist[field].toArray(), 8)) {
                    artists.unite(artistNames(alias.toString()));
                }
            }
        }
        const auto display = artistNames(item["artist"].toString());
        if (credited.isEmpty()) {
            credited = display;
        }
        artists.unite(credited).unite(display).unite(title.guests);
        for (const auto *field : {"alias", "transNames", "tns"}) {
            for (const auto &alias : first(item[field].toArray(), 8)) {
                aliases.insert(key(fold(alias.toString())));
            }
        }
    }
};

// 同名不等于同一录音。检查版本和客串署名，再依次考虑同名、别名、对译和跨文字署名。
int rank(const Recording &a, const Recording &b, double delta, bool sameAlbum) {
    if (delta > 4000 && a.duration > 0 && b.duration > 0) {
        return 0;
    }
    if (a.title.name.isEmpty() || b.title.name.isEmpty() || a.tags != b.tags) {
        return 0;
    }
    const bool direct = a.title.name == b.title.name;
    const bool declared = a.aliases.contains(b.title.name) || b.aliases.contains(a.title.name);
    if (!direct && !declared &&
        (delta > 100 ||
         (!a.title.alternatives.contains(b.title.name) && !b.title.alternatives.contains(a.title.name)))) {
        return 0;
    }
    const auto &guests = a.title.guests;
    const auto &others = b.title.guests;
    if (!guests.isEmpty() && !others.isEmpty() && !guests.intersects(others)) {
        return 0;
    }
    if (a.artists.intersects(b.artists)) {
        const auto featured = guests | others;
        const auto left = a.artists - featured;
        const auto right = b.artists - featured;
        if (!left.intersects(right)) {
            return 0;
        }
        const bool missing = guests.isEmpty() ? !others.intersects(a.artists) : !guests.intersects(b.artists);
        if (!featured.isEmpty() && missing && !(left - right).isEmpty() && !(right - left).isEmpty()) {
            return 0;
        }
        if (direct) {
            return std::isfinite(delta) && a.credited == b.credited ? 5 : 4;
        }
        return declared ? 3 : 2;
    }
    if (!direct || !sameAlbum || delta > 2000 || a.credited.isEmpty() ||
        a.credited.size() != b.credited.size() ||
        (a.album == a.title.name && (delta > 100 || a.title.name.size() < 6))) {
        return 0;
    }
    const auto allCjk = [](const auto &names) { return std::all_of(names.begin(), names.end(), cjk); };
    const auto noCjk = [](const auto &names) { return std::none_of(names.begin(), names.end(), cjk); };
    const bool opposite =
        (allCjk(a.credited) && noCjk(b.credited)) || (allCjk(b.credited) && noCjk(a.credited));
    return opposite ? 1 : 0;
}

double similarity(const QString &left, const QString &right) {
    if (left.isEmpty() || right.isEmpty()) {
        return 0;
    }
    if (left == right) {
        return 1;
    }
    const int longest = int(qMax(left.size(), right.size()));
    if (qMin(left.size(), right.size()) < 6 || longest > 160) {
        return 0;
    }
    QList<int> costs;
    for (int i = 0; i <= right.size(); ++i) {
        costs.append(i);
    }
    for (int i = 0; i < left.size(); ++i) {
        int previous = costs[0];
        costs[0] = i + 1;
        for (int j = 0; j < right.size(); ++j) {
            const auto old = costs[j + 1];
            costs[j + 1] = std::min({old + 1, costs[j] + 1, previous + int(left[i] != right[j])});
            previous = old;
        }
    }
    return 1.0 - double(costs.last()) / longest;
}
}

QStringList queries(const QJsonObject &track) {
    const auto name = track["title"].toString().trimmed();
    const auto artist = track["artist"].toString().trimmed();
    if (name.isEmpty() || artist.isEmpty() || name.size() > 300 || artist.size() > 300) {
        return {};
    }
    const auto primary =
        track["artists"].toArray().at(0).toObject()["name"].toString(artist).section(" & ", 0, 0);
    const Title title(name);
    QStringList candidates{name + ' ' + artist, title.cleaned + ' ' + primary, title.cleaned};
    candidates.append(title.translations);
    candidates.append(name);
    QStringList result;
    for (const auto &query : candidates) {
        const auto text = query.trimmed();
        if (!text.isEmpty() && text.size() <= 601 && !result.contains(text, Qt::CaseInsensitive)) {
            result.append(text);
        }
        if (result.size() == 4) {
            break;
        }
    }
    return result;
}

void RecordingMatches::append(const QJsonObject &track, const QJsonArray &songs,
                              const QStringList &excluded) {
    const Recording source(track);
    for (const auto &value : first(songs, 30)) {
        const auto item = value.toObject();
        const auto id = number(item["id"]);
        if (id.isEmpty() || excluded.contains(id)) {
            continue;
        }
        const Recording candidate(item);
        const auto delta = source.duration > 0 && candidate.duration > 0
                               ? std::abs(source.duration - candidate.duration)
                               : std::numeric_limits<double>::infinity();
        const bool album = !source.album.isEmpty() && source.album == candidate.album;
        const int tier = rank(source, candidate, delta, album);
        if (tier > 0) {
            if (tier == 2) {
                m_ambiguous |= !m_inferred.isEmpty() && m_inferred != candidate.title.name;
                m_inferred = candidate.title.name;
            }
            m_hits.append({id, tier, album, delta});
        }
    }
}

bool RecordingMatches::confident() const {
    return std::any_of(m_hits.cbegin(), m_hits.cend(),
                       [this](const Hit &hit) { return hit.tier > 2 || (hit.tier == 2 && !m_ambiguous); });
}

QStringList RecordingMatches::ids() const {
    auto found = m_hits;
    std::stable_sort(found.begin(), found.end(), [](const Hit &a, const Hit &b) {
        return std::tuple(-a.tier, a.difference > 100, !a.album, a.difference) <
               std::tuple(-b.tier, b.difference > 100, !b.album, b.difference);
    });
    QStringList ids;
    for (const auto &match : found) {
        if (match.tier == 2 && m_ambiguous) {
            continue;
        }
        if (!ids.contains(match.id)) {
            ids.append(match.id);
        }
    }
    return ids.mid(0, 3);
}

QJsonObject bestLyrics(const QJsonObject &track, const QJsonArray &choices) {
    const auto title = fold(track["title"].toString());
    const auto artist = key(fold(track["artist"].toString()));
    const auto album = fold(track["album"].toString());
    const auto tags = versions(title + ' ' + album);
    const double seconds = track["duration"].toDouble() / 1000;
    double highest = 0;
    QJsonObject best;
    for (const auto &value : first(choices, 20)) {
        const auto row = value.toObject();
        const auto name = fold(row["trackName"].toString());
        const auto release = fold(row["albumName"].toString());
        if (row["instrumental"].toBool() || versions(name + ' ' + release) != tags) {
            continue;
        }
        const auto t = similarity(key(title), key(name));
        const auto a = similarity(artist, key(fold(row["artistName"].toString())));
        const auto length = row["duration"].toDouble();
        const bool timed = seconds > 0 && length > 0;
        const auto diff = timed ? std::abs(seconds - length) : 0;
        const bool sameAlbum = !album.isEmpty() && key(album) == key(release);
        if (t < .85 || a < .85 || diff > 4 || (!timed && (t < 1 || a < 1 || !sameAlbum))) {
            continue;
        }
        const auto synced = row["syncedLyrics"].toString();
        const double score = t + a + (sameAlbum ? .1 : 0) + (synced.isEmpty() ? 0 : .15) - diff * .03;
        if (score > highest) {
            const auto doc = lrc(synced, "lrclib", row["plainLyrics"].toString());
            if (!doc.isEmpty()) {
                best = doc;
                highest = score;
            }
        }
    }
    return best;
}
}
