#include "Recording.h"
#include "Lyrics.h"
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>
#ifdef Q_OS_DARWIN
#include <CoreFoundation/CoreFoundation.h>
#elif defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#include <icu.h>
#include <memory>
#endif

namespace AppleMusic::Song {
namespace {
const QString LowConfidence = QStringLiteral("歌手或歌名置信度不足");
const QString WrongVersion = QStringLiteral("版本不匹配");
const QString WrongDuration = QStringLiteral("时长差异过大");
const QString Unplayable = QStringLiteral("当前地区不可播放");
const QString Missing = QStringLiteral("未找到候选");
constexpr double HighConfidence = .85;
constexpr double AutoAccept = .72;

QJsonArray first(const QJsonArray &rows, int limit) {
    if (rows.size() <= limit) {
        return rows;
    }
    QJsonArray result;
    for (int index = 0; index < qMin(limit, int(rows.size())); ++index) {
        result.append(rows.at(index));
    }
    return result;
}

QString transform(const QString &text, bool latin) {
#ifdef Q_OS_DARWIN
    const auto original = text.toCFString();
    const auto copy = CFStringCreateMutableCopy(nullptr, 0, original);
    CFRelease(original);
    CFStringTransform(copy, nullptr, latin ? kCFStringTransformToLatin : CFSTR("Hant-Hans"), false);
    const auto result = QString::fromCFString(copy);
    CFRelease(copy);
    return result;
#elif defined(Q_OS_WIN)
    // 复用 Windows 系统 ICU。每个线程只创建一次转换器，避免逐条候选重复加载词典。
    // 仅匹配录音时才需要 ICU。旧版 Windows 不提供合并的 icu.dll。
    // 系统模块与进程同寿命，线程退出时仍可释放转换器。
    static const auto module = LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) {
        return latin ? QString() : text;
    }
    static const auto create = reinterpret_cast<decltype(&utrans_openU)>(GetProcAddress(module, "utrans_openU"));
    static const auto close = reinterpret_cast<decltype(&utrans_close)>(GetProcAddress(module, "utrans_close"));
    static const auto convert =
        reinterpret_cast<decltype(&utrans_transUChars)>(GetProcAddress(module, "utrans_transUChars"));
    if (!create || !close || !convert) {
        return latin ? QString() : text;
    }
    const auto open = [](const char16_t *id) {
        UErrorCode status = U_ZERO_ERROR;
        auto *handle = create(id, -1, UTRANS_FORWARD, nullptr, 0, nullptr, &status);
        return std::unique_ptr<UTransliterator, decltype(&utrans_close)>(handle, close);
    };
    static thread_local const auto hans = open(u"Hant-Hans");
    static thread_local const auto roman = open(u"Any-Latin");
    const auto &converter = latin ? roman : hans;
    if (converter && text.size() < std::numeric_limits<int32_t>::max() / 8) {
        auto output = text.toStdU16String();
        int32_t length = int32_t(output.size());
        int32_t limit = length;
        output.resize(8 * output.size() + 1);
        UErrorCode status = U_ZERO_ERROR;
        convert(converter.get(), output.data(), &length, int32_t(output.size()), 0, &limit, &status);
        if (U_SUCCESS(status)) {
            return QString::fromUtf16(output.data(), length);
        }
    }
    return latin ? QString() : text;
#else
    return latin ? QString() : text;
#endif
}

QString simplified(QString value) {
    static const QRegularExpression han("\\p{Han}");
    if (value.contains(han)) {
        value = transform(value, false);
    }
    return value;
}

bool simpleWord(const QString &value) {
    return !value.isEmpty() && std::all_of(value.cbegin(), value.cend(), [](QChar ch) {
        return ch.unicode() < 128 && ch.isLetterOrNumber();
    });
}

QString unaccented(QString value) {
    static const QRegularExpression accent("\\p{Mn}+");
    if (std::none_of(value.cbegin(), value.cend(),
                     [](QChar ch) { return ch.unicode() >= 0x80 && ch.script() != QChar::Script_Han; })) {
        return value;
    }
    return value.normalized(QString::NormalizationForm_D).remove(accent);
}

QString fold(QString value) {
    if (simpleWord(value)) {
        return value.left(640).toLower();
    }
    return unaccented(simplified(value.left(640).normalized(QString::NormalizationForm_KC)).toCaseFolded());
}

QString key(QString value) {
    static const QRegularExpression punctuation("[^\\p{L}\\p{N}]+");
    return value.remove(punctuation);
}

QString titleKey(const QString &value) {
    const auto result = key(unaccented(value));
    return result.isEmpty() ? value : result;
}

bool cjk(const QString &value) {
    static const QRegularExpression pattern("[\\p{Han}\\p{Hiragana}\\p{Katakana}\\p{Hangul}]");
    return value.contains(pattern);
}

QString cleanQuery(QString input) {
    static const QRegularExpression noise(R"([《》「」『』“”‘’"'·•]+)");
    return input.replace(noise, " ").simplified();
}

QString bareTitle(const QString &title) {
    static const QRegularExpression brackets(R"(\s*[\[(（【][^)\]）】]*[)\]）】])");
    static const QRegularExpression suffix(R"(\s+[-–—]\s+.+$)");
    auto result = cleanQuery(QString(title).remove(brackets).remove(suffix));
    return result.isEmpty() ? cleanQuery(title) : result;
}

QString coreTitle(const QString &original) {
    static const QRegularExpression markup(R"([\[(【–—-]|\s(?:feat\.?|ft\.?|featuring)\s)",
                                           QRegularExpression::CaseInsensitiveOption);
    if (!original.contains(markup)) {
        return original.simplified();
    }
    // 只去掉不影响录音识别的装饰。语言、洁净版和版本标签另从原文提取。
    static const QList<QRegularExpression> patterns{
        QRegularExpression(R"((?i)\s*[\[(【]\s*(?:feat\.?|ft\.?|featuring|with)\s+[^)\]】]+[)\]】])"),
        QRegularExpression(
            R"((?i)\s*[\[(【]\s*(?:explicit|clean|single|single version|album version|original|original mix|radio edit|deluxe(?:\s+edition)?|bonus track|std|standard(?:\s+edition)?|taylor['’]s version|国语|粤语|日语版|中文版|原版|完整版|官方版|正式版)\s*[)\]】])"),
        QRegularExpression(R"((?i)\s*[\[(【][^\]】]*?(?:remaster(?:ed)?|重制)[^\]】]*[)\]】])"),
        QRegularExpression(
            R"((?i)\s*[\[(【]\s*(?:original\s+[^\]】]*soundtrack|from\s+["“][^"”]+["”]|from\s+[^\]】]+)\s*[)\]】])"),
        QRegularExpression(
            R"((?i)\s*[\[(【][^\]】]*(?:(?:电影|电视剧|动画|动漫|游戏|综艺)[^\]】]*(?:主题曲|插曲|片尾曲|片头曲|推广曲|宣传曲|原声|ost)|《[^》]+》[^\]】]*(?:主题曲|插曲|片尾曲|片头曲|推广曲|宣传曲))[^\]】]*[)\]】])"),
        QRegularExpression(
            R"((?i)\s*[-–—]\s*(?:single|album version|single version|radio edit|explicit|clean|(?:\d{4}\s+)?remaster(?:ed)?(?:\s+\d{4})?)\s*$)"),
        QRegularExpression(R"((?i)\s+(?:feat\.?|ft\.?|featuring)\s+.+$)")};
    auto value = original;
    for (const auto &pattern : patterns) {
        value.remove(pattern);
    }
    value = value.simplified();
    return value.isEmpty() ? original.trimmed() : value;
}

QStringList pairedNames(const QString &name) {
    static const QRegularExpression eastPattern(R"(\p{Han}.*\p{Han})");
    static const QRegularExpression westPattern("[a-zA-Z]");
    if (!name.contains(westPattern) || !name.contains(eastPattern)) {
        return {};
    }
    static const QList<QRegularExpression> patterns{
        QRegularExpression(R"(^(.*?\p{Han}.*?\p{Han}.*?)\s+(?:[-–—]\s+)?([a-zA-Z].*)$)"),
        QRegularExpression(R"(^(.+?)\s*\(([^()]+)\)$)"),
        QRegularExpression(R"(^(.+?)\s+[-–—]\s+(\p{Han}.*)$)")};
    static const QRegularExpression han("\\p{Han}");
    static const QRegularExpression mixed(R"(\p{Han}.*[a-zA-Z])");
    static const QRegularExpression qualifier(
        R"((?i)\b(?:ver|version|edit|edition|mix|part|vol|feat|live|remix|piano|instrumental|acoustic|cover|demo|karaoke|unplugged|remaster(?:ed)?)\b)");
    for (const auto &pattern : patterns) {
        const auto match = pattern.match(name);
        if (!match.hasMatch()) {
            continue;
        }
        auto east = match.captured(1);
        auto west = match.captured(2);
        if (!east.contains(han)) {
            east.swap(west);
        }
        if (east.contains(eastPattern) && !east.endsWith(u'版') && !east.contains(mixed) &&
            !west.contains(han) && !west.contains(qualifier) && key(west).size() >= 3) {
            return {east, west};
        }
    }
    return {};
}

struct Title {
    QString original;
    QString cleaned;
    QString name;
    QStringList translations;

    explicit Title(const QString &value) {
        static const QRegularExpression decoration(
            R"((?i)\s*[(\[【](?:[^)\]】]*(?:同人曲|印象曲|original soundtrack)|original ver\.?|monster siren records)\s*[)\]】])");
        static const QRegularExpression part(R"((?i)\bpt\.?\s*(?=\d))");
        static const QRegularExpression version(R"((?i)\bver\.?(?=\s*[\])】]))");
        auto normalized = simplified(value.left(640).trimmed().normalized(QString::NormalizationForm_KC));
        auto stripped = normalized;
        if (stripped.contains(u'(') || stripped.contains(u'[') || stripped.contains(u'【')) {
            stripped.remove(decoration);
        }
        cleaned = coreTitle(stripped.isEmpty() ? normalized : stripped);
        if (cleaned.contains(u"pt", Qt::CaseInsensitive)) {
            cleaned.replace(part, "Part ");
        }
        if (cleaned.contains(u"ver", Qt::CaseInsensitive)) {
            cleaned.replace(version, "Version");
        }
        original = normalized.toCaseFolded();
        name = titleKey(cleaned.toCaseFolded());
        if (stripped != normalized && original.contains("original soundtrack") && cleaned.contains(':')) {
            const auto track = cleaned.section(':', 1).trimmed();
            if (track.size() >= 3) {
                translations.append(track);
            }
        } else {
            translations = pairedNames(cleaned);
        }
    }
};

const QRegularExpression
    ArtistSplit(R"((?i)\s*(?:&|,|，|、|/|／|×|\+|;)\s*|\s+(?:feat\.?|ft\.?|featuring|with|and|x)\s+)");
const QRegularExpression Alias(R"(^([^\[(（【]+?)\s*[\[(（【]([^)\]）】]+)[)\]）】]\s*$)");

QString primary(const QString &name) {
    const auto match = Alias.match(name);
    return match.hasMatch() ? match.captured(1) : name;
}

QSet<QString> artistNames(const QString &value) {
    QSet<QString> result;
    const auto append = [&](const QString &text) {
        const auto k = key(text);
        if (!k.isEmpty()) {
            result.insert(k);
        }
    };
    for (const auto &name : fold(value).split(ArtistSplit, Qt::SkipEmptyParts)) {
        const auto match = Alias.match(name.trimmed());
        if (match.hasMatch()) {
            append(match.captured(1));
            append(match.captured(2));
        } else {
            append(name);
        }
    }
    return result;
}

QSet<QString> guests(const QString &title) {
    static const QRegularExpression guest(
        R"([\[(【]\s*(?:feat\.?|ft\.?|featuring|with)\s+([^)\]】]+)[)\]】]|\s+(?:feat\.?|ft\.?|featuring)\s+(.+)$)");
    QSet<QString> result;
    auto it = guest.globalMatch(title);
    while (it.hasNext()) {
        const auto hit = it.next();
        result.unite(artistNames(hit.captured(1) + hit.captured(2)));
    }
    return result;
}

// 在注释、破折号后或句尾识别英文版别，标题 Live Forever 中的 Live 不是现场版标签。
QSet<QString> versions(const QString &name, const QString &album) {
    static const QRegularExpression sections(R"([(\[【]([^)\]】]+)[)\]】]|[-–—]\s*([^-–—]+)$)");
    static const QRegularExpression chinese(
        "(现场|演唱会|音乐会)|(混音|改编版)|(伴奏|纯音乐|无人声|卡拉ok)|(原声版|不插电)|(翻唱)|(小样)|(降调|"
        "升调|变速)|(清唱)|(钢琴版|交响版)|(短版|加长版)");
    static const QString english = QStringLiteral(
        "(live|unplugged)|(remix|bootleg|mashup|rework|vip mix)|(instrumental|karaoke|off vocal|no "
        "vocal|backing track)|(acoustic(?: session)?)|(cover|tribute)|(demo|rough mix)|(sped up|speed "
        "up|slowed|nightcore|8d)|(acapella|a cappella)|(piano ver|piano version|orchestral|symphonic)|(tv "
        "size|short ver|short version|game ver|game version|extended)");
    static const QRegularExpression annotation("\\b(?:" + english + ")\\b",
                                               QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression suffix("\\s+(?:" + english + ")\\s*$");
    static const QStringList groups{"live", "remix",      "instrumental", "acoustic",          "cover",
                                    "demo", "speedAlter", "acapella",     "pianoOrOrchestral", "editLength"};
    static const QRegularExpression other(
        R"((\blive\s+(?:at|in|from)\b)|(\bremix\s+by\b)|(\bpiano\s+solo\b|[(\[]piano[)\]])|(\bacoustic\s+session\b))");
    static const QStringList additional{"live", "remix", "pianoOrOrchestral", "acoustic"};
    static const QRegularExpression albumVersion("^(?:" + english + ")$");
    static const QRegularExpression liveAlbum(R"(^live\s+(?:at|in|from)\s+\S)");
    static const QRegularExpression pianoAlbum(
        R"((?:^|[(\[【–—-])\s*(?:piano(?:\s+solo)?|钢琴(?:独奏|版)?)\s*(?:[)\]】]|$))");
    QSet<QString> result;
    const auto collect = [&](const QRegularExpression &pattern, const QString &text,
                             const QStringList &labels) {
        auto it = pattern.globalMatch(text);
        while (it.hasNext()) {
            const int group = it.next().lastCapturedIndex();
            if (group > 0) {
                result.insert(labels.at(group - 1));
            }
        }
    };
    // 大多数候选只有普通标题。先检查标记，再运行对应的版本规则。
    const auto inspect = [&](const QString &text, bool song) {
        if (text.isEmpty() || simpleWord(text)) {
            return;
        }
        bool han = false;
        bool space = false;
        bool marked = false;
        for (const auto ch : text) {
            han |= ch.script() == QChar::Script_Han;
            space |= ch.isSpace();
            marked |= QStringView(u"[(【–—-").contains(ch);
        }
        if (han) {
            collect(chinese, text, groups);
        }
        if (space) {
            collect(suffix, text, groups);
        }
        if (song && (space || marked)) {
            collect(other, text, additional);
        }
        if (!marked) {
            return;
        }
        auto it = sections.globalMatch(text);
        while (it.hasNext()) {
            const auto section = it.next();
            collect(annotation, section.captured(1) + section.captured(2), groups);
        }
    };
    inspect(name, true);
    if (album.isEmpty()) {
        return result;
    }
    inspect(album, false);
    // 单独作为歌名的常用词保留原义，专辑名完整标注版本时参与校验。
    const int full = albumVersion.match(album).lastCapturedIndex();
    if (full > 0) {
        result.insert(groups.at(full - 1));
    }
    if (album.startsWith("live") && album.contains(liveAlbum)) {
        result.insert("live");
    }
    if ((album.contains("piano") || album.contains("钢琴")) && album.contains(pianoAlbum)) {
        result.insert("pianoOrOrchestral");
    }
    return result;
}

QSet<QString> editions(const QString &title, const QString &album) {
    // 歌名和专辑使用同一套版别名称，避免本地化或缩写使同一录音被拒绝。
    static const auto edition = QStringLiteral(
        R"(国语版?|粤语版?|日[文语]版|中文版|英文版|重录版?|taylor['’]s version|(?:radio|single) edit\b|(?:chinese|japanese|english) ver(?:sion)?\b\.?|re-?record(?:ed)?(?: version)?)");
    static const QRegularExpression labels(
        edition + R"(|[(\[【]\s*(explicit|clean)\s*[)\]】]|[-–—]\s*(explicit|clean)$)");
    // 专辑只采用明确标注的版别，不能把普通标题中的单词当成版本。
    static const QRegularExpression albumLabels(R"((?:^|[(\[【–—-])\s*()" + edition +
                                                R"(|explicit|clean)\s*(?:[)\]】]|$))");
    QSet<QString> result;
    const auto collect = [&](const QRegularExpression &pattern, const QString &text) {
        auto it = pattern.globalMatch(text);
        while (it.hasNext()) {
            const auto hit = it.next();
            auto label = hit.captured(hit.lastCapturedIndex());
            label.replace(u'’', u'\'');
            if (label.startsWith("re-record") || label.startsWith("rerecord") || label.startsWith("重录")) {
                label = "重录";
            } else if (label == "粤语版" || label == "国语版") {
                label.chop(1);
            } else if (label == "日文版" || label.startsWith("japanese ver")) {
                label = "日语版";
            } else if (label.startsWith("chinese ver")) {
                label = "中文版";
            } else if (label.startsWith("english ver")) {
                label = "英文版";
            }
            result.insert(label);
        }
    };
    collect(labels, title);
    if (!album.isEmpty()) {
        collect(albumLabels, album);
    }
    return result;
}

QString albumKey(QString album) {
    if (simpleWord(album)) {
        return album;
    }
    static const QRegularExpression suffix(R"(\s*(?:-\s*ep$|(?:【通常盤】)?\s+歌[:：].+$))");
    static const QRegularExpression season(R"((\d+)(?:st|nd|rd|th)\s+season)");
    return titleKey(coreTitle(album.remove(suffix).replace(season, "第\\1期")));
}

QStringList names(const QJsonObject &track) {
    auto rows = track["artists"].toArray();
    if (rows.isEmpty()) {
        rows = track["ar"].toArray();
    }
    QStringList result;
    for (const auto &entry : rows) {
        const auto value = entry.toString(entry.toObject()["name"].toString()).trimmed();
        if (!value.isEmpty()) {
            result.append(value);
        }
        if (result.size() >= 16) {
            break;
        }
    }
    return result;
}

struct Recording {
    Title title;
    QString album;
    QSet<QString> tags;
    QSet<QString> edition;
    QSet<QString> artists;
    QSet<QString> credited;
    QSet<QString> romanized;
    QSet<QString> aliases;
    QSet<QString> featured;
    double duration;
    bool remaster;

    explicit Recording(const QJsonObject &item)
        : title(item["title"].toString(item["name"].toString())),
          duration(item["duration"].toDouble(item["dt"].toDouble())) {
        static const QRegularExpression remastered(R"(\b(?:remaster|remastered|re-master)\b|重制|重新母带)");
        auto albumName = item["album"].toString(item["album"].toObject()["name"].toString());
        if (albumName.isEmpty()) {
            albumName = item["al"].toObject()["name"].toString();
        }
        albumName = fold(albumName);
        album = albumKey(albumName);
        // Apple 的发行类型常在版本标签之后，例如 Star - Instrumental - EP。
        static const QRegularExpression releaseSuffix(R"(\s+[-–—]\s*(?:single|ep)\s*$)");
        if (albumName.endsWith("single") || albumName.endsWith("ep")) {
            albumName.remove(releaseSuffix);
        }
        tags = versions(title.original, albumName);
        edition = editions(title.original, albumName);
        featured = guests(title.original);
        remaster = title.original.contains(remastered);
        for (const auto *field : {"alias", "aliases", "transNames", "tns"}) {
            for (const auto &alias : first(item[field].toArray(), 8)) {
                aliases.insert(Title(alias.toString()).name);
            }
        }
        credits(item);
    }

    void credits(const QJsonObject &item) {
        static const QRegularExpression voice(R"((?i)([(\[【])\s*(?:c\.?v|vo|vocal)[.:\s]+)");
        static const QRegularExpression joined(R"(^(\p{Han}{2,})_([a-zA-Z]{3,})$)");
        static const QRegularExpression brackets(R"([(\[【][^)\]】]*[)\]】])");
        static const QRegularExpression kana(R"(^[\p{Katakana}\p{Hiragana}ー]{3,}$)");
        const auto display = item["artist"].toString().trimmed();
        auto billing = names(item);
        if (billing.isEmpty() && !display.isEmpty()) {
            billing.append(display);
        }
        const auto add = [&](const QString &text, bool billed) {
            if (simpleWord(text)) {
                const auto simple = text.left(640).toLower();
                artists.insert(simple);
                if (billed) {
                    credited.insert(simple);
                }
                return;
            }
            auto original = text.left(640).normalized(QString::NormalizationForm_KC);
            auto clean = QString(original).replace(voice, "\\1").replace(joined, "\\1 (\\2)");
            auto tokens = artistNames(clean);
            if (billed) {
                const auto label = original.remove(brackets);
                credited.unite(label == clean ? tokens : artistNames(label));
            }
            artists.unite(tokens);
        };
        for (const auto &name : billing) {
            add(name, true);
        }
        if (!display.isEmpty() && !billing.contains(display)) {
            add(display, false);
        }
        for (const auto &alias : first(item["artistAliases"].toArray(), 16)) {
            add(alias.toString(), false);
        }
        auto rows = item["artists"].toArray();
        if (rows.isEmpty()) {
            rows = item["ar"].toArray();
        }
        for (const auto &row : first(rows, 16)) {
            const auto artist = row.toObject();
            for (const auto *field : {"alias", "alia", "transNames"}) {
                for (const auto &alias : first(artist[field].toArray(), 8)) {
                    add(alias.toString(), false);
                }
            }
        }
        if (artists.contains("monstersirenrecords")) {
            artists.insert("塞壬唱片msr");
        }
        const auto keys = artists;
        for (const auto &name : keys) {
            if (name.contains(kana)) {
                const auto token = key(fold(transform(name, true)));
                if (!token.isEmpty()) {
                    if (!artists.contains(token)) {
                        romanized.insert(token);
                    }
                    artists.insert(token);
                }
            }
        }
        artists.unite(featured);
    }
};

bool translatedCredits(const Recording &a, const Recording &b, bool artistQuery, bool sameAlbum,
                       bool distinctAlbum, double delta) {
    if (delta > 2000 || a.credited.isEmpty() || a.credited.size() != b.credited.size()) {
        return false;
    }
    const auto allCjk = [](const auto &names) { return std::all_of(names.begin(), names.end(), cjk); };
    const auto noCjk = [](const auto &names) { return std::none_of(names.begin(), names.end(), cjk); };
    if (!(allCjk(a.credited) && noCjk(b.credited)) && !(allCjk(b.credited) && noCjk(a.credited))) {
        return false;
    }
    if (!sameAlbum) {
        if (!artistQuery || a.album.isEmpty() || b.album.isEmpty() || a.album == a.title.name ||
            b.album == b.title.name) {
            return false;
        }
        const auto left = key(fold(transform(a.album, true)));
        return !left.isEmpty() && left == key(fold(transform(b.album, true)));
    }
    return distinctAlbum || (delta <= 100 && a.title.name.size() >= 6 && a.title.name == b.title.name);
}

bool compatibleGuests(const Recording &a, const Recording &b) {
    const auto &guests = a.featured;
    const auto &others = b.featured;
    if (guests.isEmpty() && others.isEmpty()) {
        return true;
    }
    const auto featured = guests | others;
    const auto left = a.artists - featured;
    const auto right = b.artists - featured;
    if (!left.intersects(right)) {
        return false;
    }
    const bool missing = guests.isEmpty() ? !others.intersects(a.artists) : !guests.intersects(b.artists);
    return !missing || (left - b.artists).isEmpty() || (right - a.artists).isEmpty();
}

QSet<QString> lyricVersions(const QString &value) {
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

Match reject(const QString &reason) {
    Match result;
    result.reason = reason;
    return result;
}

// 相同署名优先于别名。只允许时差不超过 100 毫秒的双语标题推断，并排除版本、客串和专辑冲突。
Match rank(const Recording &a, const Recording &b, bool artistQuery = false) {
    const bool timed = a.duration > 0 && b.duration > 0;
    const double delta = timed ? std::abs(a.duration - b.duration) : std::numeric_limits<double>::infinity();
    if (timed && delta > 4000) {
        return reject(WrongDuration);
    }
    const auto &left = a.title.name;
    const auto &right = b.title.name;
    if (left.isEmpty() || right.isEmpty()) {
        return reject(LowConfidence);
    }
    const bool direct = left == right || titleKey(a.title.original) == titleKey(b.title.original);
    const bool declared = !direct && (a.aliases.contains(right) || b.aliases.contains(left));
    const bool inferred = !direct && !declared;
    const auto paired = [](const Title &title, const QString &name) {
        return std::any_of(title.translations.cbegin(), title.translations.cend(),
                           [&](const auto &text) { return titleKey(text.toCaseFolded()) == name; });
    };
    const bool sameVersion = a.tags == b.tags && a.edition == b.edition;
    if (inferred && (delta > 100 || (!paired(a.title, right) && !paired(b.title, left)))) {
        return reject(!sameVersion && (left.startsWith(right) || right.startsWith(left)) ? WrongVersion
                                                                                         : LowConfidence);
    }
    if (!sameVersion) {
        return reject(WrongVersion);
    }
    if (!a.featured.isEmpty() && !b.featured.isEmpty() && !a.featured.intersects(b.featured)) {
        return reject(LowConfidence);
    }
    const bool album = !a.album.isEmpty() && a.album == b.album;
    const bool distinct = album && a.album != left && a.album != right;
    Match match;
    match.difference = delta;
    match.album = distinct;
    match.remasterMismatch = a.remaster != b.remaster;
    if (a.artists.intersects(b.artists)) {
        if (!a.romanized.isEmpty() || !b.romanized.isEmpty()) {
            match.transliterated = !(a.artists - a.romanized).intersects(b.artists - b.romanized);
        }
        if (!compatibleGuests(a, b)) {
            return reject(LowConfidence);
        }
        const bool exact = timed && !a.credited.isEmpty() && a.credited == b.credited;
        if (direct) {
            match.tier = exact ? 5 : 4;
        } else {
            match.tier = declared ? 3 : 2;
        }
        if (inferred) {
            match.inferredTitle = right;
        }
    } else if (direct && translatedCredits(a, b, artistQuery, album, distinct, delta)) {
        match.tier = 1;
    } else {
        return reject(LowConfidence);
    }
    return match;
}

bool canImport(const QJsonObject &item) {
    const auto id = item["id"].toString();
    return !id.isEmpty() && !id.startsWith("library-") && item["playable"].toBool(true);
}

QString sorted(const QSet<QString> &values) {
    auto list = values.values();
    std::sort(list.begin(), list.end());
    return list.join(',');
}
}

bool Match::precedes(const Match &other) const {
    const auto order = [](const Match &m) {
        return std::tuple(-m.tier, m.difference > 100, m.remasterMismatch, !m.album, m.difference);
    };
    return order(*this) < order(other);
}

double Match::score() const {
    static constexpr double scores[] = {0, AutoAccept, HighConfidence, .90, .95, 1};
    const double value = scores[tier];
    return remasterMismatch ? qMax(AutoAccept, value - .03) : value;
}

bool Match::highConfidence() const {
    return score() >= HighConfidence;
}

QString fingerprint(const QJsonObject &track) {
    const auto billing = names(track);
    const auto firstName =
        billing.isEmpty() ? track["artist"].toString().split(ArtistSplit).value(0) : billing.first();
    const Recording song(track);
    return QStringList{song.title.name, key(fold(primary(firstName))), sorted(song.tags),
                       sorted(song.edition), sorted(song.featured)}
        .join('|');
}

QString exactRecording(const QJsonObject &track, const QJsonArray &candidates) {
    const auto isrc = track["isrc"].toString().trimmed().toUpper();
    if (isrc.isEmpty()) {
        return {};
    }
    const Recording source(track);
    for (const auto &entry : candidates) {
        const auto row = entry.toObject();
        if (canImport(row) && row["isrc"].toString().trimmed().toUpper() == isrc) {
            const Recording song(row);
            if (source.tags == song.tags && source.edition == song.edition) {
                return row["id"].toString();
            }
        }
    }
    return {};
}

Match selectRecording(const QJsonObject &track, const QJsonArray &candidates) {
    const Recording source(track);
    QList<Match> accepted;
    QSet<QString> inferred;
    QSet<QString> reasons;
    for (const auto &entry : candidates) {
        const auto row = entry.toObject();
        if (!canImport(row)) {
            reasons.insert(Unplayable);
            continue;
        }
        auto hit = rank(source, Recording(row), row["artistQuery"].toBool());
        if (!hit.tier) {
            reasons.insert(hit.reason);
            continue;
        }
        if (!hit.inferredTitle.isEmpty()) {
            inferred.insert(hit.inferredTitle);
        }
        hit.id = row["id"].toString();
        accepted.append(hit);
    }
    if (inferred.size() > 1) {
        accepted.removeIf([](const Match &m) { return !m.inferredTitle.isEmpty(); });
        reasons.insert(LowConfidence);
    }
    if (!accepted.isEmpty()) {
        return *std::min_element(accepted.cbegin(), accepted.cend(),
                                 [](const Match &a, const Match &b) { return a.precedes(b); });
    }
    for (const auto &reason : {LowConfidence, WrongDuration, WrongVersion, Unplayable}) {
        if (reasons.contains(reason)) {
            return reject(reason);
        }
    }
    return reject(Missing);
}

QList<SearchTerm> catalogQueries(const QJsonObject &track) {
    const auto name = track["title"].toString();
    const auto bare = bareTitle(name);
    const Title title(name);
    const auto core = cleanQuery(title.cleaned);
    const auto artist = cleanQuery(primary(names(track).value(0, track["artist"].toString())));
    const auto bareKey = key(fold(bare));
    QList<SearchTerm> result;
    QSet<QString> seen;
    const auto append = [&](const QString &value, bool includeArtist) {
        const auto term = cleanQuery(includeArtist ? value + ' ' + artist : value);
        const auto marker = fold(term);
        if (!term.isEmpty() && !seen.contains(marker)) {
            seen.insert(marker);
            result.append({term, includeArtist});
        }
    };
    if (!artist.isEmpty()) {
        append(bare, true);
        if (key(fold(core)) != bareKey) {
            append(core, true);
        }
    }
    for (const auto &translation : title.translations) {
        append(translation, !artist.isEmpty());
    }
    const auto aliases = track["aliases"].toArray();
    if (!aliases.isEmpty()) {
        const auto alias = bareTitle(aliases.first().toString());
        if (key(fold(alias)) != bareKey) {
            append(alias, !artist.isEmpty());
        }
    }
    if (bareKey.size() >= 2) {
        append(bare, false);
    }
    if (result.isEmpty()) {
        append(name, false);
    }
    return result;
}
QString number(const QJsonValue &value) {
    const auto text = value.isString() ? value.toString() : QString::number(value.toInteger(-1));
    static const QRegularExpression valid("^[0-9]{1,20}\\z");
    return valid.match(text).hasMatch() ? text : QString();
}

QString displayArtist(const QJsonObject &track) {
    // 资料库项目可能只有艺人关系，没有展示用的 artistName。
    const auto artist = track["artist"].toString().trimmed();
    return artist.isEmpty() ? names(track).value(0) : artist;
}

QStringList queries(const QJsonObject &track) {
    const auto name = track["title"].toString().trimmed();
    const auto artist = displayArtist(track);
    if (name.isEmpty() || artist.isEmpty() || name.size() > 300 || artist.size() > 300) {
        return {};
    }
    const auto primary = names(track).value(0, artist).section(" & ", 0, 0);
    const Title title(name);
    QStringList candidates{name + ' ' + artist, title.cleaned + ' ' + primary, title.cleaned};
    for (const auto &translated : title.translations) {
        candidates.append(translated.toCaseFolded());
    }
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
        auto hit = rank(source, Recording(item));
        if (!hit.tier) {
            continue;
        }
        hit.id = id;
        auto found = std::find_if(m_hits.begin(), m_hits.end(), [&](const Match &m) { return m.id == id; });
        if (found == m_hits.end()) {
            m_hits.append(hit);
        } else if (hit.precedes(*found)) {
            *found = hit;
        }
    }
    for (const auto &hit : std::as_const(m_hits)) {
        if (!hit.inferredTitle.isEmpty()) {
            m_ambiguous |= !m_inferred.isEmpty() && m_inferred != hit.inferredTitle;
            m_inferred = hit.inferredTitle;
        }
    }
    if (m_ambiguous) {
        m_hits.removeIf([](const Match &m) { return !m.inferredTitle.isEmpty(); });
    }
}

bool RecordingMatches::confident(bool acceptTransliteration) const {
    // 社区版保留补查明确署名的机会，系统版沿用假名转写直接命中的策略。
    return std::any_of(m_hits.cbegin(), m_hits.cend(), [acceptTransliteration](const Match &m) {
        return m.tier >= 2 && (acceptTransliteration || !m.transliterated);
    });
}

QStringList RecordingMatches::ids() const {
    auto found = m_hits;
    std::stable_sort(found.begin(), found.end(),
                     [](const Match &a, const Match &b) { return a.precedes(b); });
    QStringList result;
    for (const auto &hit : std::as_const(found)) {
        result.append(hit.id);
        if (result.size() == 3) {
            break;
        }
    }
    return result;
}

QJsonObject bestLyrics(const QJsonObject &track, const QJsonArray &choices) {
    const auto title = fold(track["title"].toString());
    const auto artist = key(fold(displayArtist(track)));
    const auto album = fold(track["album"].toString());
    const auto tags = lyricVersions(title + ' ' + album);
    const double seconds = track["duration"].toDouble() / 1000;
    double highest = 0;
    QJsonObject best;
    for (const auto &value : first(choices, 20)) {
        const auto row = value.toObject();
        const auto name = fold(row["trackName"].toString());
        const auto release = fold(row["albumName"].toString());
        if (row["instrumental"].toBool() || lyricVersions(name + ' ' + release) != tags) {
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
