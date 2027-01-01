#include "LocalMusicLibrary.h"
#include "AppStorage.h"
#include "PoolTaskGuard.h"
#include <QCryptographicHash>
#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUrl>
#include <QtConcurrentRun>
#include <fileref.h>
#include <tfilestream.h>
#include <tag.h>
#include <tpropertymap.h>
#include <tvariant.h>
#include <algorithm>
#include <flac/flacproperties.h>
#include <mp4/mp4properties.h>
#include <riff/wav/wavproperties.h>
#include <riff/aiff/aiffproperties.h>
#include <ape/apeproperties.h>
#include <wavpack/wavpackproperties.h>
#include <dsf/dsfproperties.h>
#include <dsdiff/dsdiffproperties.h>

namespace {
constexpr int LocalMetadataVersion = 1;
QString digest(const QByteArray &bytes) {
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}
QString normalizedPath(const QString &path) {
    const QFileInfo file(path);
    const auto canonical = file.canonicalFilePath();
    return QDir::cleanPath(canonical.isEmpty() ? file.absoluteFilePath() : canonical);
}
QString string(const TagLib::String &value) {
    return QString::fromUtf8(value.toCString(true));
}
QString normalizedNumber(const QString &raw) {
    auto value = raw.trimmed();
    const auto slash = value.indexOf('/');
    if (slash >= 0) {
        value = value.left(slash).trimmed();
    }
    bool ok = false;
    const int number = value.toInt(&ok);
    if (!ok || number <= 0) {
        return {};
    }
    return QString::number(number).rightJustified(2, QLatin1Char('0'));
}
QString readableText(const QString &raw, qsizetype limit = 256 * 1024) {
    QString value;
    value.reserve(std::min(raw.size(), limit));
    for (const auto character : raw) {
        if (value.size() >= limit) {
            break;
        }
        const auto category = character.category();
        const bool unsafe = category == QChar::Other_Control || category == QChar::Other_Format ||
                            category == QChar::Separator_Line || category == QChar::Separator_Paragraph;
        value.append(unsafe || character.isSpace() ? QLatin1Char(' ') : character);
    }
    return value.simplified();
}
QString tagText(const TagLib::PropertyMap &tags, std::initializer_list<const char *> names,
                qsizetype limit = 16 * 1024) {
    for (const auto name : names) {
        const auto found = tags.value(TagLib::String(name, TagLib::String::UTF8));
        QStringList values;
        for (auto index = 0u; index < found.size(); ++index) {
            const auto value = readableText(string(found[index]), limit);
            if (!value.isEmpty()) {
                values.append(value);
            }
        }
        if (!values.isEmpty()) {
            return values.join(QStringLiteral(" / ")).left(limit);
        }
    }
    return {};
}
int positiveCount(QString value, qsizetype limit = 1000000) {
    value = value.trimmed();
    if (value.isEmpty()) {
        return 0;
    }
    for (const auto character : value) {
        if (character < u'0' || character > u'9') {
            return 0;
        }
    }
    bool ok = false;
    const auto number = value.toLongLong(&ok);
    return ok && number > 0 && number <= limit ? int(number) : 0;
}
int totalAfterSlash(const QString &raw) {
    const auto parts = raw.trimmed().split('/');
    return parts.size() == 2 ? positiveCount(parts.at(1)) : 0;
}
int bitDepthOf(const TagLib::AudioProperties *properties) {
    int depth = 0;
    if (const auto *value = dynamic_cast<const TagLib::FLAC::Properties *>(properties)) {
        depth = value->bitsPerSample();
    } else if (const auto *value = dynamic_cast<const TagLib::MP4::Properties *>(properties)) {
        depth = value->bitsPerSample();
    } else if (const auto *value = dynamic_cast<const TagLib::RIFF::WAV::Properties *>(properties)) {
        depth = value->bitsPerSample();
    } else if (const auto *value = dynamic_cast<const TagLib::RIFF::AIFF::Properties *>(properties)) {
        depth = value->bitsPerSample();
    } else if (const auto *value = dynamic_cast<const TagLib::APE::Properties *>(properties)) {
        depth = value->bitsPerSample();
    } else if (const auto *value = dynamic_cast<const TagLib::WavPack::Properties *>(properties)) {
        depth = value->bitsPerSample();
    } else if (const auto *value = dynamic_cast<const TagLib::DSF::Properties *>(properties)) {
        depth = value->bitsPerSample();
    } else if (const auto *value = dynamic_cast<const TagLib::DSDIFF::Properties *>(properties)) {
        depth = value->bitsPerSample();
    }
    return depth > 0 && depth <= 64 ? depth : 0;
}
struct IgnoreRule {
    QString base;
    QRegularExpression expression;
    bool negate = false;
    bool directory = false;
};
QVector<IgnoreRule> readRules(const QString &directory, QVector<IgnoreRule> rules) {
    for (const auto &name : {".rhineignore", ".foliaignore"}) {
        QFile file(directory + "/" + name);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) {
            continue;
        }
        for (auto line : QString::fromUtf8(file.readAll()).split('\n')) {
            line = line.trimmed();
            if (line.isEmpty() || line.startsWith('#')) {
                continue;
            }
            IgnoreRule rule;
            rule.base = directory;
            rule.negate = line.startsWith('!');
            if (rule.negate) {
                line.remove(0, 1);
            }
            rule.directory = line.endsWith('/');
            if (rule.directory) {
                line.chop(1);
            }
            const bool anchored = line.startsWith('/');
            if (anchored) {
                line.remove(0, 1);
            }
            const bool basename = !line.contains('/') && !anchored;
            QString expression = basename ? "(?:^|/)" : "^";
            for (qsizetype i = 0; i < line.size(); ++i) {
                const auto character = line.at(i);
                if (character == '\\' && i + 1 < line.size()) {
                    expression += QRegularExpression::escape(QString(line.at(++i)));
                } else if (character == '*') {
                    if (i + 1 < line.size() && line.at(i + 1) == '*') {
                        ++i;
                        if (i + 1 < line.size() && line.at(i + 1) == '/') {
                            ++i;
                            expression += "(?:.*/)?";
                        } else {
                            expression += ".*";
                        }
                    } else {
                        expression += "[^/]*";
                    }
                } else if (character == '?') {
                    expression += "[^/]";
                } else {
                    expression += QRegularExpression::escape(QString(character));
                }
            }
            rule.expression = QRegularExpression(expression + '$');
            rules.append(rule);
        }
    }
    return rules;
}
bool ignored(const QFileInfo &file, const QVector<IgnoreRule> &rules) {
    bool excluded = false;
    for (const auto &rule : rules) {
        const auto relative = QDir(rule.base).relativeFilePath(file.absoluteFilePath());
        if ((!rule.directory || file.isDir()) && rule.expression.match(relative).hasMatch()) {
            excluded = !rule.negate;
        }
    }
    return excluded;
}
QString folderCover(const QString &directory) {
    const QDir folder(directory);
    const auto entries = folder.entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
    for (const auto &name : {"cover", "folder", "front"}) {
        for (const auto &file : entries) {
            if (file.completeBaseName().compare(name, Qt::CaseInsensitive) == 0 &&
                QStringList{"jpg", "jpeg", "png", "webp"}.contains(file.suffix().toLower())) {
                return file.absoluteFilePath();
            }
        }
    }
    return {};
}
QString fingerprint(const QFileInfo &file, const QString &cover) {
    const QFileInfo image(cover);
    return QString::number(file.size()) + ':' + QString::number(file.lastModified().toMSecsSinceEpoch()) +
           ':' + cover + ':' + QString::number(image.size()) + ':' +
           QString::number(image.lastModified().toMSecsSinceEpoch());
}
QString storeCover(const QByteArray &bytes, const QString &storage) {
    if (bytes.isEmpty() || bytes.size() > 16 * 1024 * 1024) {
        return {};
    }
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    const auto size = reader.size();
    if (!size.isValid() || size.width() > 8192 || size.height() > 8192) {
        return {};
    }
    const auto path = storage + "/covers/" + digest(bytes);
    if (!QFileInfo::exists(path)) {
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            return {};
        }
    }
    return QUrl::fromLocalFile(path).toString();
}
QJsonObject readTrack(const QFileInfo &file, const QString &cover, const QString &storage) {
#ifdef Q_OS_WIN
    const auto filename = file.absoluteFilePath().toStdWString();
#else
    const auto filename = QFile::encodeName(file.absoluteFilePath());
#endif
    TagLib::FileStream stream(filename.data(), true);
    const TagLib::FileRef reference(&stream, true, TagLib::AudioProperties::Average);
    if (reference.isNull() || !reference.file()->isValid() || !reference.audioProperties() ||
        reference.audioProperties()->sampleRate() <= 0) {
        return {};
    }
    const auto tag = reference.tag();
    const auto properties = reference.audioProperties();
    const auto path = normalizedPath(file.absoluteFilePath());
    const auto id = digest(path.toUtf8());
    auto title = tag ? string(tag->title()) : QString();
    auto artist = tag ? string(tag->artist()) : QString();
    // 无标签下载文件常用“歌手 - 歌名”，拆出可靠的检索词供既有匹配流程使用。
    if (title.isEmpty()) {
        const auto basename = file.completeBaseName();
        const auto separator = basename.indexOf(" - ");
        if (separator > 0 && separator + 3 < basename.size()) {
            title = basename.mid(separator + 3).trimmed();
            if (artist.isEmpty()) {
                artist = basename.left(separator).trimmed();
            }
        } else {
            title = basename;
        }
    }
    const auto album = tag ? string(tag->album()) : QString();
    const auto tags = reference.properties();
    const auto trackNumberRaw = tags.contains("TRACKNUMBER") ? string(tags.value("TRACKNUMBER").toString()) : QString();
    const auto discNumberRaw = tags.contains("DISCNUMBER") ? string(tags.value("DISCNUMBER").toString()) : QString();
    int trackTotal = totalAfterSlash(trackNumberRaw);
    if (trackTotal <= 0) {
        trackTotal = positiveCount(tagText(tags, {"TRACKTOTAL", "TOTALTRACKS", "TOTALTRACK", "TRACKS"}));
    }
    int discTotal = totalAfterSlash(discNumberRaw);
    if (discTotal <= 0) {
        discTotal = positiveCount(tagText(tags, {"DISCTOTAL", "TOTALDISCS", "TOTALDISCS", "DISCS"}));
    }
    auto date = tagText(tags, {"DATE", "RECORDINGDATE", "RECORDING DATE", "RELEASEDATE", "RELEASE DATE", "YEAR", "ORIGINALDATE"}, 4096);
    if (date.isEmpty() && tag && tag->year() > 0) {
        date = QString::number(tag->year());
    }
    QJsonObject track{{"provider", "local"},
                      {"kind", "song"},
                      {"key", "local:song:" + id},
                      {"id", id},
                      {"path", path},
                      {"url", QUrl::fromLocalFile(path).toString()},
                      {"title", title},
                      {"artist", artist.isEmpty() ? QStringLiteral("未知歌手") : artist},
                      {"album", album},
                      {"duration", properties->lengthInMilliseconds()},
                      {"sampleRate", properties->sampleRate()},
                      {"bitrate", properties->bitrate()},
                      {"format", file.suffix().toUpper()},
                      {"fingerprint", fingerprint(file, cover)},
                      {"date", date},
                      {"bitDepth", bitDepthOf(properties)},
                      {"channels", properties->channels() > 0 && properties->channels() <= 64 ? properties->channels() : 0},
                      {"fileSize", static_cast<qint64>(std::max<qint64>(0, file.size()))},
                      {"trackTotal", trackTotal},
                      {"discTotal", discTotal},
                      {"copyright", tagText(tags, {"COPYRIGHT", "RIGHTS", "COPYRIGHT NOTICE"})},
                      {"publisher", tagText(tags, {"PUBLISHER", "ORGANIZATION", "LABEL", "RECORDLABEL", "RECORD LABEL"})},
                      {"description", tagText(tags, {"DESCRIPTION", "SUMMARY"})},
                      {"comment", tagText(tags, {"COMMENT", "COMMENTS", "NOTES"})},
                      {"metadataVersion", LocalMetadataVersion}};
    auto genre = tags.contains("GENRE") ? string(tags.value("GENRE").toString()).trimmed() : QString();
    if (genre.isEmpty() && tag) {
        genre = string(tag->genre()).trimmed();
    }
    auto trackNumber = normalizedNumber(trackNumberRaw);
    if (trackNumber.isEmpty() && tag && tag->track() > 0) {
        trackNumber = normalizedNumber(QString::number(tag->track()));
    }
    const auto discNumber = normalizedNumber(discNumberRaw);
    track["genre"] = genre;
    track["trackNumber"] = trackNumber;
    track["discNumber"] = discNumber;
    const auto albumArtist =
        tags.contains("ALBUMARTIST") ? string(tags.value("ALBUMARTIST").toString()) : artist;
    track["albumID"] = digest((album + '\n' + albumArtist).toUtf8());
    QJsonArray trackArtists;
    const auto names =
        artist.split(QRegularExpression(QStringLiteral("\\s*[,;/、]\\s*")), Qt::SkipEmptyParts);
    for (const auto &name : names) {
        trackArtists.append(QJsonObject{{"id", digest(name.toUtf8())}, {"name", name}});
    }
    track["artists"] = trackArtists;
    QByteArray bytes;
    if (!cover.isEmpty()) {
        QFile image(cover);
        if (image.open(QIODevice::ReadOnly) && image.size() <= 16 * 1024 * 1024) {
            bytes = image.readAll();
        }
    }
    if (bytes.isEmpty()) {
        for (const auto &picture : reference.complexProperties("PICTURE")) {
            const auto image = picture.value("data").toByteVector();
            if (!image.isEmpty() && image.size() <= 16 * 1024 * 1024) {
                bytes = QByteArray(image.data(), int(image.size()));
                break;
            }
        }
    }
    track["cover"] = storeCover(bytes, storage);
    if (tags.contains("LYRICS")) {
        track["localLyrics"] = string(tags.value("LYRICS").toString()).left(1024 * 1024);
    }
    return track;
}
struct ScanResult {
    QJsonObject index;
    int added = 0;
    int reused = 0;
    int skipped = 0;
    QStringList unavailable;
    bool failed = false;
};
/** 工作者只使用值快照；取消时不发布半成品，离线目录保留旧索引以便恢复。 */
ScanResult scanRoots(const QJsonArray &roots, const QJsonArray &previous, const QString &storage,
                     const std::shared_ptr<std::atomic_bool> &cancelled) {
    QHash<QString, QJsonObject> old;
    for (const auto &entry : previous) {
        old.insert(entry.toObject()["path"].toString(), entry.toObject());
    }
    ScanResult result;
    QJsonArray songs;
    QSet<QString> visited;
    QSet<QString> indexed;
    QHash<QString, QString> folderCovers;
    const QSet<QString> formats{"mp3", "flac", "m4a",  "mp4", "aac", "ogg", "opus",
                                "ape", "wav",  "aiff", "aif", "wv",  "wma", "mpc"};
    std::function<void(QFileInfo, QVector<IgnoreRule>)> walk;
    walk = [&](QFileInfo file, QVector<IgnoreRule> rules) {
        if (cancelled->load() || ignored(file, rules) || file.isSymLink()) {
            return;
        }
        const auto path = normalizedPath(file.absoluteFilePath());
        if (file.isDir()) {
            if (visited.contains(path)) {
                return;
            }
            visited.insert(path);
            if (!file.isReadable()) {
                result.unavailable.append(path);
                for (auto it = old.cbegin(); it != old.cend(); ++it) {
                    if (it.key().startsWith(path + '/') && !indexed.contains(it.key())) {
                        songs.append(it.value());
                        indexed.insert(it.key());
                    }
                }
                return;
            }
            rules = readRules(path, rules);
            for (const auto &child :
                 QDir(path).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
                walk(child, rules);
            }
            return;
        }
        if (!formats.contains(file.suffix().toLower()) || indexed.contains(path)) {
            return;
        }
        indexed.insert(path);
        const auto directory = file.absolutePath();
        if (!folderCovers.contains(directory)) {
            folderCovers.insert(directory, folderCover(directory));
        }
        const auto cover = folderCovers.value(directory);
        const auto cached = old.value(path);
        // 旧版索引缺少分组字段，已解析但没有标签的曲目则保留空字符串。
        const bool hasGroupTags = cached["genre"].isString() && cached["trackNumber"].isString() &&
                                  cached["discNumber"].isString();
        const bool hasArchiveMetadata = cached["metadataVersion"].toInt() == LocalMetadataVersion;
        if (hasGroupTags && hasArchiveMetadata && cached["fingerprint"] == fingerprint(file, cover) &&
            (cached["cover"].toString().isEmpty() ||
             QFileInfo::exists(QUrl(cached["cover"].toString()).toLocalFile()))) {
            songs.append(cached);
            ++result.reused;
            return;
        }
        auto track = readTrack(file, cover, storage);
        if (!track.isEmpty()) {
            songs.append(track);
            ++result.added;
        } else {
            ++result.skipped;
        }
    };
    for (const auto &entry : roots) {
        const auto root = entry.toObject();
        const auto path = root["path"].toString();
        const QFileInfo file(path);
        if (!file.exists() || !file.isReadable()) {
            result.unavailable.append(path);
            for (const auto &song : previous) {
                const auto track = song.toObject();
                const auto trackPath = track["path"].toString();
                if ((trackPath == path || trackPath.startsWith(path + '/')) && !indexed.contains(trackPath)) {
                    songs.append(track);
                    indexed.insert(trackPath);
                }
            }
        } else {
            walk(file, {});
        }
    }
    result.index = {{"version", 1}, {"roots", roots}, {"songs", songs}};
    return result;
}
}

LocalMusicLibrary::LocalMusicLibrary(QString storage, bool temporary, QObject *parent)
    : QObject(parent), m_temporary(temporary ? std::make_unique<QTemporaryDir>() : nullptr),
      m_storage(temporary ? m_temporary->path()
                          : (storage.isEmpty() ? AppStorage::dataDirectory() + "/local-library" : storage)) {
    QDir().mkpath(m_storage + "/covers");
    QFile file(m_storage + "/index.json");
    if (file.open(QIODevice::ReadOnly)) {
        const auto index = QJsonDocument::fromJson(file.readAll()).object();
        if (index["version"].toInt() == 1) {
            m_index = index;
        }
    }
}
LocalMusicLibrary::~LocalMusicLibrary() {
    if (m_cancel) {
        m_cancel->store(true);
    }
}
QJsonArray LocalMusicLibrary::roots() const {
    return m_index["roots"].toArray();
}
QJsonArray LocalMusicLibrary::songs() const {
    return m_index["songs"].toArray();
}
bool LocalMusicLibrary::contains(const QString &path) const {
    for (const auto &song : songs()) {
        if (song.toObject()["path"] == path) {
            return true;
        }
    }
    return false;
}
bool LocalMusicLibrary::save(const QJsonObject &index) {
    QSaveFile file(m_storage + "/index.json");
    const auto bytes = QJsonDocument(index).toJson(QJsonDocument::Compact);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}
void LocalMusicLibrary::cancel() {
    if (!busy) {
        return;
    }
    ++m_generation;
    if (m_cancel) {
        m_cancel->store(true);
    }
    busy = false;
    status = QStringLiteral("已取消扫描，保留上次完成的索引");
    emit changed();
}
void LocalMusicLibrary::importPaths(const QStringList &paths) {
    if (busy) {
        return;
    }
    auto entries = roots();
    QSet<QString> known;
    for (const auto &root : entries) {
        known.insert(root.toObject()["path"].toString());
    }
    for (const auto &input : paths) {
        const auto path = normalizedPath(input);
        if (QFileInfo::exists(path) && !known.contains(path)) {
            entries.append(QJsonObject{{"path", path}, {"name", QFileInfo(path).fileName()}});
            known.insert(path);
        }
    }
    scan(entries);
}
void LocalMusicLibrary::rescan() {
    if (!busy) {
        scan(roots());
    }
}
/** 主线程仅提交完成且可原子保存的索引，旧代数及取消任务不会覆盖后续操作。 */
void LocalMusicLibrary::scan(QJsonArray entries) {
    const auto generation = ++m_generation;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    busy = true;
    status = QStringLiteral("正在扫描文件并读取标签与封面…");
    emit changed();
    auto fallback = ScanResult{};
    fallback.index = m_index;
    fallback.failed = true;
    auto watcher = new QFutureWatcher<ScanResult>(this);
    connect(watcher, &QFutureWatcher<ScanResult>::finished, this, [this, watcher, generation] {
        const auto result = watcher->result();
        watcher->deleteLater();
        if (generation != m_generation) {
            return;
        }
        busy = false;
        auto persisted = m_index;
        persisted["version"] = result.index["version"];
        persisted["roots"] = result.index["roots"];
        persisted["songs"] = result.index["songs"];
        if (result.failed) {
            status = QStringLiteral("本地索引扫描失败，保留原索引，请检查磁盘空间与权限");
        } else if (!save(persisted)) {
            status = QStringLiteral("本地索引保存失败，保留原索引，请检查磁盘空间与权限");
        } else {
            m_index = persisted;
            status = QStringLiteral("索引完成：%1 首，读取 %2，复用 %3，跳过 %4")
                         .arg(songs().size())
                         .arg(result.added)
                         .arg(result.reused)
                         .arg(result.skipped);
            if (!result.unavailable.isEmpty()) {
                status += QStringLiteral("；%1 个目录不可访问，已保留其索引").arg(result.unavailable.size());
            }
        }
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run(
        [entries, previous = songs(), storage = m_storage, cancel = m_cancel, fallback] {
            return Rhine::runPoolTaskValue("local-music-scan", [&] {
                return scanRoots(entries, previous, storage, cancel);
            }, fallback);
        }));
}
void LocalMusicLibrary::removeRoot(int index) {
    if (index < 0 || index >= roots().size()) {
        return;
    }
    cancel();
    auto entries = roots();
    const auto path = entries.at(index).toObject()["path"].toString();
    entries.removeAt(index);
    QJsonArray retained;
    for (const auto &song : songs()) {
        const auto track = song.toObject();
        const auto location = track["path"].toString();
        bool included = false;
        for (const auto &root : entries) {
            const auto remaining = root.toObject()["path"].toString();
            included |= location == remaining || location.startsWith(remaining + '/');
        }
        if (included || (location != path && !location.startsWith(path + '/'))) {
            retained.append(track);
        }
    }
    auto next = m_index;
    next["version"] = 1;
    next["roots"] = entries;
    next["songs"] = retained;
    if (save(next)) {
        m_index = next;
        status = QStringLiteral("已移除索引，磁盘文件保持原样");
    } else {
        status = QStringLiteral("移除失败：无法保存索引");
    }
    emit changed();
}
QJsonObject LocalMusicLibrary::enrichAlbum(QJsonObject album, const QJsonArray &tracks) {
    QString cover = album["cover"].toString();
    QString artist = album["artist"].toString().trimmed();
    QString date;
    QString copyright;
    QString publisher;
    QString description;
    QString comment;
    qint64 totalDuration = 0;
    for (const auto &entry : tracks) {
        const auto track = entry.toObject();
        if (cover.isEmpty()) {
            cover = track["cover"].toString();
        }
        if (artist.isEmpty()) {
            artist = track["artist"].toString().trimmed();
        }
        if (date.isEmpty()) {
            date = track["date"].toString().trimmed();
        }
        if (copyright.isEmpty()) {
            copyright = track["copyright"].toString().trimmed();
        }
        if (publisher.isEmpty()) {
            publisher = track["publisher"].toString().trimmed();
        }
        if (description.isEmpty()) {
            description = track["description"].toString().trimmed();
        }
        if (comment.isEmpty()) {
            comment = track["comment"].toString().trimmed();
        }
        totalDuration += std::max<qint64>(0, qRound64(track["duration"].toDouble()));
    }
    album["cover"] = cover;
    if (!artist.isEmpty()) {
        album["artist"] = artist;
    }
    if (!tracks.isEmpty() || !album.contains("date")) {
        album["date"] = date;
    }
    album["copyright"] = copyright;
    album["publisher"] = publisher;
    album["description"] = description.isEmpty() ? comment : description;
    album["descriptionSource"] =
        description.isEmpty() && !comment.isEmpty() ? QStringLiteral("comment") : QStringLiteral("description");
    album["duration"] = totalDuration;
    album["trackCount"] = int(tracks.size());
    return album;
}

QJsonArray LocalMusicLibrary::collections(QString kind) const {
    QMap<QString, QJsonObject> values;
    QMap<QString, QJsonArray> groupedTracks;
    for (const auto &entry : songs()) {
        const auto song = entry.toObject();
        QString id;
        QString title;
        if (kind == "folder") {
            id = QFileInfo(song["path"].toString()).absolutePath();
            title = QFileInfo(id).fileName();
        } else if (kind == "album") {
            id = song["albumID"].toString();
            title = song["album"].toString();
            if (title.isEmpty()) {
                continue;
            }
        } else {
            id = song["artists"].toArray().first().toObject()["id"].toString();
            title = song["artist"].toString();
        }
        auto value = values.value(id, QJsonObject{{"provider", "local"},
                                                  {"kind", kind},
                                                  {"id", id},
                                                  {"key", "local:" + kind + ':' + digest(id.toUtf8())},
                                                  {"title", title},
                                                  {"cover", song["cover"]},
                                                  {"artist", song["artist"]}});
        if (value["cover"].toString().isEmpty() && !song["cover"].toString().isEmpty()) {
            value["cover"] = song["cover"];
        }
        value["trackCount"] = value["trackCount"].toInt() + 1;
        values[id] = value;
        if (kind == "album") {
            groupedTracks[id].append(song);
        }
    }
    QJsonArray result;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (kind == "album") {
            result.append(enrichAlbum(it.value(), groupedTracks.value(it.key())));
        } else {
            result.append(it.value());
        }
    }
    return result;
}
QJsonArray LocalMusicLibrary::tracks(const QJsonObject &collection) const {
    const auto kind = collection["kind"].toString();
    const auto id = collection["id"].toString();
    QJsonArray result;
    for (const auto &entry : songs()) {
        const auto song = entry.toObject();
        const auto path = song["path"].toString();
        const bool folder =
            kind == "folder" && (QFileInfo(path).absolutePath() == id || path.startsWith(id + '/'));
        const bool album = kind == "album" && song["albumID"] == id;
        const bool artist = kind == "artist" && song["artists"].toArray().first().toObject()["id"] == id;
        if (folder || album || artist) {
            result.append(song);
        }
    }
    return result;
}
QJsonArray LocalMusicLibrary::search(QString query, QString kind) const {
    const auto values = kind == "song" ? songs() : collections(kind == "playlist" ? "folder" : kind);
    const auto words = query.normalized(QString::NormalizationForm_KC)
                           .toCaseFolded()
                           .split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
    QJsonArray result;
    for (const auto &entry : values) {
        const auto item = entry.toObject();
        const auto text = (item["title"].toString() + ' ' + item["artist"].toString() + ' ' +
                           item["album"].toString() + ' ' + item["path"].toString())
                              .normalized(QString::NormalizationForm_KC)
                              .toCaseFolded();
        if (std::all_of(words.cbegin(), words.cend(),
                        [&text](const auto &word) { return text.contains(word); })) {
            result.append(item);
        }
    }
    return result;
}
