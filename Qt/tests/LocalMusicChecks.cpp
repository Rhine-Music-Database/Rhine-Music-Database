#include "LocalMusicLibrary.h"
#include "Glyphs.h"
#include "MusicLibrary.h"
#include "ProviderRegistry.h"
#include "NativeHud.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <cmath>

namespace {
bool waitFor(const std::function<bool()> &ready, int timeout = 10000) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready() && elapsed.elapsed() < timeout) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    return ready();
}
bool write(const QString &path, const QByteArray &content) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
}
QByteArray chunk(const char *name, QByteArray payload) {
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData(name, 4);
    stream << quint32(payload.size());
    stream.writeRawData(payload.constData(), payload.size());
    if (payload.size() % 2) {
        stream << quint8(0);
    }
    return bytes;
}
/** 生成真实 PCM 与 RIFF INFO 标签，直接验证本地索引和标签解析，不依赖在线音乐或用户文件。 */
QByteArray wave(QString title, const QByteArray &genre = {}, const QByteArray &track = {}) {
    QByteArray format;
    QDataStream stream(&format, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << quint16(1) << quint16(1) << quint32(8000) << quint32(16000) << quint16(2) << quint16(16);
    QByteArray samples;
    QDataStream pcm(&samples, QIODevice::WriteOnly);
    pcm.setByteOrder(QDataStream::LittleEndian);
    for (int i = 0; i < 32000; ++i) {
        pcm << qint16(800 * std::sin(i * 440.0 * 2 * 3.141592653589793 / 8000));
    }
    QByteArray info = QByteArray("INFO") + chunk("INAM", title.toUtf8() + '\0') +
                      chunk("IART", QByteArray("Fixture Artist\0", 15)) +
                      chunk("IPRD", QByteArray("Fixture Album\0", 14));
    if (!genre.isEmpty()) {
        info += chunk("IGNR", genre + '\0');
    }
    if (!track.isEmpty()) {
        info += chunk("IPRT", track + '\0');
    }
    const auto body =
        QByteArray("WAVE") + chunk("fmt ", format) + chunk("LIST", info) + chunk("data", samples);
    return chunk("RIFF", body);
}
QByteArray id3Frame(const char *id, const QByteArray &text) {
    QByteArray payload(1, '\0');
    payload += text;
    QByteArray frame;
    QDataStream stream(&frame, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::BigEndian);
    stream.writeRawData(id, 4);
    stream << quint32(payload.size()) << quint16(0);
    stream.writeRawData(payload.constData(), payload.size());
    return frame;
}
QByteArray id3CommentFrame(const QByteArray &text) {
    QByteArray payload;
    payload += char(0); // ISO-8859-1 (ID3v2.3)
    payload += "eng";
    payload += char(0); // empty description
    payload += text;
    QByteArray frame;
    QDataStream stream(&frame, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::BigEndian);
    stream.writeRawData("COMM", 4);
    stream << quint32(payload.size()) << quint16(0);
    stream.writeRawData(payload.constData(), payload.size());
    return frame;
}
QByteArray id3UserTextFrame(const QByteArray &name, const QByteArray &value) {
    QByteArray payload(1, char(0));
    payload += name;
    payload += char(0);
    payload += value;
    QByteArray frame;
    QDataStream stream(&frame, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::BigEndian);
    stream.writeRawData("TXXX", 4);
    stream << quint32(payload.size()) << quint16(0);
    stream.writeRawData(payload.constData(), payload.size());
    return frame;
}
QByteArray waveWithId3(QString title, const QByteArray &genre, const QByteArray &track,
                       const QByteArray &disc, const QByteArray &year,
                       const QByteArray &extraFrames = {}, const QByteArray &album = "Fixture Album") {
    QByteArray format;
    QDataStream stream(&format, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << quint16(1) << quint16(1) << quint32(8000) << quint32(16000) << quint16(2) << quint16(16);
    QByteArray samples;
    QDataStream pcm(&samples, QIODevice::WriteOnly);
    pcm.setByteOrder(QDataStream::LittleEndian);
    for (int i = 0; i < 32000; ++i) {
        pcm << qint16(800 * std::sin(i * 440.0 * 2 * 3.141592653589793 / 8000));
    }
    const QByteArray frames =
        id3Frame("TIT2", title.toLatin1()) + id3Frame("TPE1", "Fixture Artist") +
        id3Frame("TALB", album) + id3Frame("TCON", genre) +
        id3Frame("TRCK", track) + id3Frame("TPOS", disc) + id3Frame("TYER", year) + extraFrames;
    const int size = frames.size();
    QByteArray header("ID3", 3);
    header += char(3);
    header += char(0);
    header += char(0);
    header += char((size >> 21) & 0x7f);
    header += char((size >> 14) & 0x7f);
    header += char((size >> 7) & 0x7f);
    header += char(size & 0x7f);
    const auto body = QByteArray("WAVE") + chunk("fmt ", format) +
                      chunk("ID3 ", header + frames) + chunk("data", samples);
    return chunk("RIFF", body);
}
bool hudCommandsContain(const QJsonArray &commands, const QString &needle) {
    QString joined;
    for (const auto &entry : commands) {
        const auto command = entry.toArray();
        if (command.size() >= 2 && command.at(0) == "text") {
            const auto text = command.at(1).toString();
            if (text.contains(needle)) {
                return true;
            }
            joined += text + QLatin1Char('\n');
        }
    }
    return joined.contains(needle);
}
void checkLocalAlbumArchiveSidebar(const QString &resourceRoot, const QJsonObject &sceneContent,
                                   const std::function<void(bool, const char *)> &check) {
    QTemporaryDir temp;
    check(temp.isValid(), "create temp dir for album sidebar check");
    const auto musicDir = temp.filePath("music");
    const auto richDir = musicDir + "/rich";
    const auto commentDir = musicDir + "/comment-only";
    const auto bareDir = musicDir + "/bare";

    // 专辑 1：首曲缺部分标签、次曲补齐版权/发行方/简介，验证聚合逻辑与左侧栏展示。
    check(write(richDir + "/01.wav",
                waveWithId3("Rich One", "Pop", "1/2", "1/1", "2020", {}, "Rich Album")),
          "create rich album track 1");
    const QByteArray richExtra =
        id3Frame("TPUB", "Fixture Publisher") +
        id3Frame("TCOP", "2020 Fixture Copyright") +
        id3UserTextFrame("DESCRIPTION", "Live acoustic studio album notes");
    check(write(richDir + "/02.wav",
                waveWithId3("Rich Two", "Pop", "2/2", "1/1", "2020", richExtra, "Rich Album")),
          "create rich album track 2");

    // 专辑 2：无 DESCRIPTION，仅带 COMMENT，验证回退歌曲备注并标注来源。
    check(write(commentDir + "/01.wav",
                waveWithId3("Comment Song", "Folk", "1/1", "1/1", "2019",
                            id3CommentFrame("Track remark fallback"), "Comment Album")),
          "create comment-only album track");

    // 专辑 3：仅有曲目时长，无日期/版权/发行方/简介。
    check(write(bareDir + "/01.wav", wave("Bare Song")), "create bare album track");

    Host host(resourceRoot, true);
    Glyphs glyphs(resourceRoot);
    MusicLibrary music(&host, sceneContent);
    music.switchProvider("local");
    QCoreApplication::processEvents();
    music.importLocal({musicDir});
    check(waitFor([&] { return !music.local->busy; }), "album sidebar fixtures indexed");

    // 1. LocalMusicLibrary::collections("album") 完整聚合元数据
    QJsonObject richAlbum;
    QJsonObject commentAlbum;
    for (const auto &entry : music.local->collections("album")) {
        const auto album = entry.toObject();
        if (album["title"] == "Rich Album") {
            richAlbum = album;
        } else if (album["title"] == "Comment Album") {
            commentAlbum = album;
        }
    }
    check(!richAlbum.isEmpty() && richAlbum["date"] == "2020" &&
              richAlbum["publisher"] == "Fixture Publisher" &&
              richAlbum["copyright"] == "2020 Fixture Copyright" &&
              richAlbum["description"] == "Live acoustic studio album notes" &&
              richAlbum["descriptionSource"] == "description" &&
              richAlbum["duration"].toInt() == 8000 && richAlbum["trackCount"].toInt() == 2,
          "local collections(album) aggregates date, publisher, copyright, description and duration");
    check(!commentAlbum.isEmpty() && commentAlbum["date"] == "2019" &&
              commentAlbum["description"] == "Track remark fallback" &&
              commentAlbum["descriptionSource"] == "comment",
          "local collections(album) falls back to comment when description is absent");

    // 2. 从歌曲详情“在资料库打开”进入本地专辑（仅传最小 album item），仍应聚合出完整左侧信息
    QJsonObject richSong;
    for (const auto &entry : music.local->songs()) {
        if (entry.toObject()["title"] == "Rich One") {
            richSong = entry.toObject();
            break;
        }
    }
    check(!richSong.isEmpty(), "locate song in rich local album");
    music.choose(richSong);
    music.openSongAlbum();
    check(music.directory && music.directory->item["kind"] == "album" &&
              music.directory->item["date"] == "2020" &&
              music.directory->item["copyright"] == "2020 Fixture Copyright" &&
              music.directory->item["publisher"] == "Fixture Publisher" &&
              music.directory->item["description"] == "Live acoustic studio album notes",
          "openSongAlbum enriches local album archive metadata");

    music.showDirectoryInfo(true);
    NativeHud hud(&host, &glyphs, &music, {});
    hud.reduced = true;
    const QJsonObject frame{{"mode", "detail"}, {"detail", 1.0}, {"dark", false}, {"glassCase", false}};
    hud.draw(frame, 1440, 1.0);
    check(hudCommandsContain(hud.commands, QStringLiteral("Fixture Artist · 2020")) &&
              hudCommandsContain(hud.commands, QStringLiteral("DURATION / 总时长")) &&
              hudCommandsContain(hud.commands, QStringLiteral("00:08")) &&
              hudCommandsContain(hud.commands, QStringLiteral("PUBLISHER / 发行方")) &&
              hudCommandsContain(hud.commands, QStringLiteral("Fixture Publisher")) &&
              hudCommandsContain(hud.commands, QStringLiteral("COPYRIGHT / 版权")) &&
              hudCommandsContain(hud.commands, QStringLiteral("2020 Fixture Copyright")) &&
              hudCommandsContain(hud.commands, QStringLiteral("Live acoustic studio")) &&
              !hudCommandsContain(hud.commands, QStringLiteral("暂无简介")),
          "desktop album archive sidebar renders release date, duration, publisher, copyright and description");

    // 3. 紧凑/移动端专辑详情同样显示发行日期与简介
    hud.draw(frame, 500, 1.2);
    check(hudCommandsContain(hud.commands, QStringLiteral("Fixture Artist · 2020")) &&
              hudCommandsContain(hud.commands, QStringLiteral("Live acoustic studio")),
          "compact album archive summary renders release date and description");

    // 4. 仅含备注的本地专辑在左侧栏标注“（摘自歌曲备注）”
    music.enterDirectory(commentAlbum);
    music.showDirectoryInfo(true);
    hud.draw(frame, 1440, 1.4);
    check(hudCommandsContain(hud.commands, QStringLiteral("Fixture Artist · 2019")) &&
              hudCommandsContain(hud.commands, QStringLiteral("（摘自歌曲备注）")) &&
              hudCommandsContain(hud.commands, QStringLiteral("Track remark fallback")),
          "album archive sidebar renders comment fallback notice for local album");

    // 5. 缺少版权/发行方/简介的本地专辑不输出空项占位
    QJsonObject bareAlbum;
    for (const auto &entry : music.local->collections("album")) {
        if (entry.toObject()["title"] == "Fixture Album") {
            bareAlbum = entry.toObject();
            break;
        }
    }
    check(!bareAlbum.isEmpty(), "locate bare local album");
    music.enterDirectory(bareAlbum);
    music.showDirectoryInfo(true);
    hud.draw(frame, 1440, 1.6);
    check(hudCommandsContain(hud.commands, QStringLiteral("DURATION / 总时长")) &&
              !hudCommandsContain(hud.commands, QStringLiteral("COPYRIGHT / 版权")) &&
              !hudCommandsContain(hud.commands, QStringLiteral("PUBLISHER / 发行方")) &&
              !hudCommandsContain(hud.commands, QStringLiteral("暂无简介")),
          "bare local album omits absent metadata fields cleanly");

    host.shutdown();
}
void checkTaggedTracks(const QString &root, const QString &storage, const std::function<void(bool, const char *)> &check) {
    const auto first = root + "/tagged.wav";
    const auto second = root + "/numeric.wav";
    check(write(first, waveWithId3("Tagged Song", "Rock", "1/12", "1/2", "2020")),
          "create ID3 genre track disc fixture");
    check(write(second, waveWithId3("Numeric Song", "Jazz", "10", "2", "2019")),
          "create numeric ID3 genre track disc fixture");
    LocalMusicLibrary tagged(storage);
    tagged.importPaths({root});
    check(waitFor([&] { return !tagged.busy; }), "tagged fixtures indexed");
    QJsonObject firstTrack;
    QJsonObject secondTrack;
    for (const auto &value : tagged.songs()) {
        const auto track = value.toObject();
        if (track["title"] == "Tagged Song") {
            firstTrack = track;
        } else if (track["title"] == "Numeric Song") {
            secondTrack = track;
        }
    }
    check(firstTrack["genre"] == "Rock" && firstTrack["trackNumber"] == "01" &&
              firstTrack["discNumber"] == "01",
          "local tag metadata keeps genre and normalizes slash track and disc numbers");
    check(secondTrack["genre"] == "Jazz" && secondTrack["trackNumber"] == "10" &&
              secondTrack["discNumber"] == "02",
          "local tag metadata keeps numeric track and disc numbers");
    if (firstTrack.isEmpty() || secondTrack.isEmpty()) {
        qCritical() << "Local tagged fixture titles were not read as expected";
        return;
    }

    // 模拟旧版索引，保留文件指纹和目录，并混入一条已更新的记录。
    auto legacy = firstTrack;
    legacy.remove("genre");
    legacy.remove("trackNumber");
    legacy.remove("discNumber");
    const QJsonObject index{{"version", 1}, {"roots", tagged.roots()}, {"songs", QJsonArray{legacy, secondTrack}}};
    check(write(storage + "/index.json", QJsonDocument(index).toJson()), "save legacy local index");
    LocalMusicLibrary upgraded(storage);
    upgraded.rescan();
    check(waitFor([&] { return !upgraded.busy; }) && upgraded.roots() == tagged.roots() &&
              upgraded.songs().contains(firstTrack) && upgraded.songs().contains(secondTrack) &&
              upgraded.status.contains("复用 1"),
          "rescan restores missing tags only for legacy tracks with unchanged fingerprints");
    LocalMusicLibrary reopened(storage);
    reopened.rescan();
    check(waitFor([&] { return !reopened.busy; }) && reopened.songs() == tagged.songs() &&
              reopened.status.contains("复用 2"),
          "upgraded tags persist and unchanged tracks are reused after restart");
}
QJsonObject document(QString source = "remote") {
    return {{"version", 1},
            {"source", source},
            {"timing", "line"},
            {"offsetMs", 0},
            {"plainText", ""},
            {"lines", QJsonArray{QJsonObject{{"startMs", 0}, {"text", "one"}},
                                 QJsonObject{{"startMs", 1000}, {"text", "two"}}}}};
}
}

int main(int argc, char **argv) {
    qputenv("QT_MEDIA_BACKEND", "ffmpeg");
    QGuiApplication app(argc, argv);
    if (argc < 2) {
        return 1;
    }
    bool ok = true;
    const auto check = [&](bool result, const char *name) {
        if (!result) {
            qCritical() << "Local music regression:" << name;
            ok = false;
        }
    };
    // 可选真实目录验收始终使用临时索引，不写回或移动用户音乐。
    if (argc >= 3) {
        QTemporaryDir realStorage;
        LocalMusicLibrary real(realStorage.path());
        real.importPaths({app.arguments().at(2)});
        check(waitFor([&] { return !real.busy; }, 120000), "real directory scan completes");
        const auto tracks = real.songs();
        check(!tracks.isEmpty(), "real directory contains valid tracks");
        int covers = 0;
        int lyrics = 0;
        for (const auto &value : tracks) {
            const auto track = value.toObject();
            covers += !track["cover"].toString().isEmpty();
            const auto path = track["path"].toString();
            lyrics += QFileInfo::exists(QFileInfo(path).absolutePath() + '/' +
                                        QFileInfo(path).completeBaseName() + ".lrc");
            check(track["duration"].toInt() > 0 && track["sampleRate"].toInt() > 0,
                  "real track has valid duration and sample rate");
            check(!real.search(track["title"].toString(), "song").isEmpty(), "real local title search");
        }
        real.rescan();
        check(waitFor([&] { return !real.busy; }, 120000) && real.songs() == tracks,
              "real incremental scan preserves index");
        qInfo() << "REAL LIBRARY tracks" << tracks.size() << "covers" << covers << "sidecars" << lyrics
                << real.status;
        return ok ? 0 : 1;
    }
    QTemporaryDir temporary;
    const auto untagged = temporary.filePath("Singer,Guest - Untagged.wav");
    check(write(untagged, wave("")), "create filename fallback fixture");
    LocalMusicLibrary filenameLibrary({}, true);
    filenameLibrary.importPaths({untagged});
    check(waitFor([&] { return !filenameLibrary.busy; }), "filename fixture indexed");
    const auto inferred = filenameLibrary.songs().first().toObject();
    check(inferred["title"] == "Untagged", "missing title inferred from filename");
    const auto root = temporary.filePath("music");
    const auto storage = temporary.filePath("index");
    const auto first = root + "/album/one.wav";
    check(write(first, wave("First Song")), "create tagged fixture");
    check(write(root + "/album/two.wav", wave("Second Song")), "create nested fixture");
    check(write(root + "/album/skipped.wav", wave("Skip")), "create ignored fixture");
    check(write(root + "/album/bad.mp3", "not audio"), "create invalid fixture");
    check(write(root + "/.foliaignore", "**/skipped.wav\n*.wav\n!**/one.wav\n!**/two.wav\n"),
          "create ordered ignore rules");
    QImage cover(64, 64, QImage::Format_RGB32);
    cover.fill(Qt::darkGreen);
    check(cover.save(root + "/album/cover.png"), "create folder cover");
    LocalMusicLibrary local(storage);
    local.importPaths({root, root + "/album"});
    check(waitFor([&] { return !local.busy; }), "background import completes");
    check(local.songs().size() == 2 && local.roots().size() == 2, "recursive import and overlapping dedupe");
    const auto song = local.search("First", "song").first().toObject();
    check(song["title"] == "First Song" && song["artist"] == "Fixture Artist" &&
              song["album"] == "Fixture Album" && song["duration"].toInt() == 4000,
          "real TagLib metadata");
    check(!song["cover"].toString().isEmpty() && local.collections("album").size() == 1 &&
              local.collections("folder").size() == 1 && local.collections("artist").size() == 1,
          "cover asset and distinct collection types");
    qInfo() << "Indexed tracks:" << local.songs().size() << local.status;
    QTemporaryDir taggedTemporary;
    checkTaggedTracks(taggedTemporary.filePath("music"), taggedTemporary.filePath("index"), check);
    const auto originalId = song["id"];
    local.importPaths({root});
    check(waitFor([&] { return !local.busy; }) && local.roots().size() == 2 &&
              local.status.contains("复用 2"),
          "repeat import reuses unchanged metadata");
    check(write(first, wave("Changed Song")), "modify audio tags");
    check(QFile::remove(root + "/album/two.wav"), "remove fixture file");
    local.rescan();
    check(waitFor([&] { return !local.busy; }) && local.songs().size() == 1 &&
              local.songs().first().toObject()["title"] == "Changed Song" &&
              local.songs().first().toObject()["id"] == originalId,
          "incremental update and deleted file removal preserve path identity");
    LocalMusicLibrary restored(storage);
    check(restored.songs() == local.songs(), "index survives restart");
    check(QDir().rename(root, root + "-away"), "simulate unavailable root");
    local.rescan();
    check(waitFor([&] { return !local.busy; }) && local.songs().size() == 1 &&
              local.status.contains("不可访问"),
          "unavailable root retains old index");
    check(QDir().rename(root + "-away", root), "restore root");
    local.rescan();
    local.cancel();
    check(!local.busy && local.songs().size() == 1, "cancel preserves committed index");
    local.removeRoot(0);
    check(local.songs().size() == 1 && QFileInfo::exists(first), "overlapping root retains referenced song");
    local.removeRoot(0);
    check(local.songs().isEmpty() && QFileInfo::exists(first), "remove only index, retain original audio");

    Host host(app.arguments().at(1), true);
    QFile sceneContent(host.root + "/slots.json");
    check(sceneContent.open(QIODevice::ReadOnly), "load independent scene content");
    // 本地缺失元数据的测试需要两个支持歌词的来源，不能依赖机器是否安装插件，
    // 也不能把只提供目录与播放的内置 Apple Music 误作歌词插件。
    const auto lyricFixture = [](const QString &id, int order) {
        const QJsonObject capabilities{{"search", true}, {"lyrics", true}};
        const QJsonArray columns{"搜索", "歌曲", "歌单", "收藏", "专辑"};
        const QJsonObject manifest{{"id", id},
                                   {"display", QJsonObject{{"name", id}, {"order", order}}},
                                   {"capabilities", capabilities},
                                   {"operations", capabilities},
                                   {"media", QJsonObject{{"coverHosts", QJsonArray{"covers.example.invalid"}}}},
                                   {"library", QJsonObject{{"columns", columns}}}};
        return QJsonObject{{"manifest", manifest}};
    };
    const auto remoteProvider = QStringLiteral("lyrics-first");
    const auto fixtureCover = QStringLiteral("https://covers.example.invalid/local-fixture.png");
    ProviderRegistry::instance().load(host.root,
                                      {lyricFixture(remoteProvider, 5), lyricFixture("lyrics-other", 6)});
    MusicLibrary music(&host, QJsonDocument::fromJson(sceneContent.readAll()).object());
    QStringList requests;
    bool missingFirstCover = false;
    host.fixture = [&](QString route, QJsonObject values) {
        requests.append(route);
        if (route == "/local/lyrics") {
            check(values.contains("contentBase64") &&
                      QByteArray::fromBase64(values["contentBase64"].toString().toLatin1())
                          .contains("[00:00.00]"),
                  "sidecar lyrics retain original bytes until bridge decoding");
            return QJsonObject{{"body", QJsonObject{{"code", 200}, {"document", document("local")}}}};
        }
        const auto operation = route.section('/', 3, 3);
        QJsonValue response;
        if (operation == "search") {
            auto candidate = song;
            candidate["provider"] = route.section('/', 2, 2);
            candidate["id"] = "7";
            candidate["cover"] = missingFirstCover && candidate["provider"] == remoteProvider
                                     ? QString()
                                     : fixtureCover;
            response = QJsonObject{{"items", QJsonArray{candidate}}};
        } else if (operation == "lyrics") {
            response = document();
        }
        return QJsonObject{{"body", QJsonObject{{"code", 200}, {"value", response}}}};
    };
    music.switchProvider("local");
    QCoreApplication::processEvents();
    requests.clear();
    host.fixtureImage(fixtureCover, cover);
    music.importLocal({root});
    check(waitFor([&] { return !music.local->busy; }), "library imports local fixture");
    music.search("Changed");
    check(music.lists[0].size() == 1 && requests.isEmpty(),
          "local search and selection issue no online request");
    music.startLogin();
    music.restoreAccount();
    music.restoreIdentityName();
    music.playOfficial();
    check(requests.isEmpty() && !music.editable() && music.canMutate("/like") &&
              !music.canMutate("/playlist/create") && !music.canMutate("/playlist/name/update") &&
              !music.canMutate("/playlist/delete") && !music.canMutate("/playlist/tracks") &&
              !music.canMutate("/album/sub") && !music.canMutate("/playlist/subscribe") &&
              !music.canMutate("/artist/sub") && music.provider == "local",
          "local mode allows only favorite writes and disables login, account, other writes and official delivery");
    bool rejected = false;
    host.requestJson("/native/" + remoteProvider + "/playback", {},
                     [&](QJsonObject, QString error) { rejected = !error.isEmpty(); });
    check(rejected && requests.isEmpty(), "transport rejects online playback in local mode");
    const auto track = music.lists[0].first().toObject();
    check(write(root + "/album/one.lrc", "[00:00.00]one\n[00:01.00]two\n"), "create sidecar lyrics");
    music.player.play(track);
    check(waitFor([&] { return music.player.lyrics.status == "ready"; }) &&
              requests == QStringList{"/local/lyrics"},
          "local cover and sidecar lyrics suppress matching");
    music.player.stop();
    requests.clear();
    check(QFile::remove(root + "/album/one.lrc"), "remove sidecar lyrics");
    {
        missingFirstCover = true;
        auto missing = song;
        missing["cover"] = "";
        missing["localLyrics"] = "";
        QString matchedCover;
        QObject::connect(&music.player.lyrics, &LyricsController::coverMatched, &music,
                         [&](QString, QString url) { matchedCover = url; });
        music.player.lyrics.load(missing);
        const bool fallbackReady =
            waitFor([&] { return music.player.lyrics.status == "ready" && !matchedCover.isEmpty(); });
        const auto remoteSearch = std::any_of(
            requests.begin(), requests.end(), [](const QString &route) {
                return route.startsWith("/native/") && route.endsWith("/search");
            });
        const auto remoteLyrics = std::any_of(
            requests.begin(), requests.end(), [](const QString &route) {
                return route.startsWith("/native/") && route.endsWith("/lyrics");
            });
        check(fallbackReady && remoteSearch && remoteLyrics && matchedCover == fixtureCover &&
                  requests.contains("/native/lyrics-other/search"),
              "missing local metadata reuses existing online recording and lyrics matching");
        music.switchProvider(remoteProvider);
        check(music.provider == remoteProvider && !music.columns.isEmpty() &&
                  music.local->songs().size() == 1 && music.player.queue.isEmpty(),
              "switch restores online columns and retains independent local index");
    }
    host.shutdown();
    sceneContent.seek(0);
    checkLocalAlbumArchiveSidebar(app.arguments().at(1),
                                  QJsonDocument::fromJson(sceneContent.readAll()).object(), check);
    qInfo() << "Local library, provider isolation and metadata priority:" << ok;
    return ok ? 0 : 1;
}
