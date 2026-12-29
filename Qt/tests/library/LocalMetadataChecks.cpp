#include "LocalMetadataAudioFixtures.h"
#include "LocalMusicLibrary.h"
#include "MusicLibrary.h"
#include "NativeHud.h"
#include "Host.h"
#include "Glyphs.h"
#include "AppStorage.h"
#include "ProviderRegistry.h"
#include "MusicData.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

namespace {
int passed = 0;
int failed = 0;
QString sectionName;

QString valueText(const QJsonValue &value) {
    if (value.isUndefined()) {
        return QStringLiteral("<missing>");
    }
    if (value.isString()) {
        return QLatin1Char('"') + value.toString() + QLatin1Char('"');
    }
    if (value.isDouble()) {
        return QString::number(value.toDouble(), 'g', 16);
    }
    if (value.isBool()) {
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    }
    return QStringLiteral("<other>");
}

void expect(bool ok, const QString &name, const QString &detail = {}) {
    if (ok) {
        ++passed;
        return;
    }
    ++failed;
    QString line = QStringLiteral("[local metadata FAIL][%1] %2").arg(sectionName, name);
    if (!detail.isEmpty()) {
        line += QStringLiteral(" | ") + detail;
    }
    std::fprintf(stderr, "%s\n", line.toUtf8().constData());
    std::fflush(stderr);
}

void begin(const char *name) {
    sectionName = QString::fromUtf8(name);
    const int before = failed;
    qInfo().noquote() << "[local metadata section]" << sectionName << "start; prior failures" << before;
}

void finish() {
    qInfo().noquote() << "[local metadata section]" << sectionName << "done; passed so far" << passed << "failed" << failed;
}

bool waitFor(const std::function<bool()> &ready, int timeout = 30000) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready() && elapsed.elapsed() < timeout) {
        QCoreApplication::processEvents();
        QThread::msleep(2);
    }
    return ready();
}

bool writeBytes(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
}

QByteArray readBytes(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QByteArray hexHash(const QByteArray &bytes) {
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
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

QByteArray id3Header(const QByteArray &frames) {
    const int size = frames.size();
    QByteArray header("ID3", 3);
    header += char(3);
    header += char(0);
    header += char(0);
    header += char((size >> 21) & 0x7f);
    header += char((size >> 14) & 0x7f);
    header += char((size >> 7) & 0x7f);
    header += char(size & 0x7f);
    return header + frames;
}

QByteArray format16(quint16 channels, quint32 rate) {
    QByteArray format;
    QDataStream stream(&format, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << quint16(1) << channels << rate << quint32(rate * channels * 2) << quint16(channels * 2) << quint16(16);
    return format;
}

// Runtime RIFF/PCM fixtures keep missing/blank metadata tests independent of external encoders.
QByteArray infoWave(const QString &title, const QString &album, int durationMs) {
    const quint16 channels = 1;
    const quint32 rate = 8000;
    const QByteArray samples(durationMs * 16, '\0');
    const QByteArray info = QByteArray("INFO") + chunk("INAM", title.toUtf8() + '\0') +
                            chunk("IART", QByteArray("Fixture Artist\0", 15)) +
                            chunk("IPRD", album.toUtf8() + '\0');
    const auto body = QByteArray("WAVE") + chunk("fmt ", format16(channels, rate)) + chunk("LIST", info) +
                      chunk("data", samples);
    return chunk("RIFF", body);
}

QByteArray malformedId3Wave() {
    const QByteArray frames = id3Frame("TIT2", "Invalid Bounds") + id3Frame("TPE1", "Bounds Artist") +
                              id3Frame("TALB", "Bounds Album") + id3Frame("TYER", "2020") +
                              id3Frame("TRCK", "-7/999999999999999999999999") +
                              id3Frame("TPOS", "abc/-2");
    const QByteArray samples(16000, '\0');
    const auto body = QByteArray("WAVE") + chunk("fmt ", format16(1, 8000)) +
                      chunk("ID3 ", id3Header(frames)) + chunk("data", samples);
    return chunk("RIFF", body);
}

QJsonObject byTitle(const QJsonArray &songs, const QString &title) {
    for (const auto &value : songs) {
        if (value.toObject().value("title").toString() == title) {
            return value.toObject();
        }
    }
    return {};
}

QJsonArray byAlbum(const QJsonArray &songs, const QString &albumID) {
    QJsonArray result;
    for (const auto &value : songs) {
        if (value.toObject().value("albumID").toString() == albumID) {
            result.append(value);
        }
    }
    return result;
}

void expectNumber(const QJsonObject &object, const QString &key, qint64 expected, const QString &name) {
    const auto value = object.value(key);
    const bool ok = object.contains(key) && value.isDouble() &&
                    std::isfinite(value.toDouble()) && value.toDouble() == double(expected);
    expect(ok, name, QStringLiteral("%1 expected=%2 actual=%3").arg(key).arg(expected).arg(valueText(value)));
}

void expectString(const QJsonObject &object, const QString &key, const QString &expected, const QString &name) {
    const auto value = object.value(key);
    const bool ok = object.contains(key) && value.isString() && value.toString() == expected;
    expect(ok, name, QStringLiteral("%1 expected=%2 actual=%3").arg(key, valueText(QJsonValue(expected)), valueText(value)));
}

void expectNonnegativeInteger(const QJsonObject &object, const QString &key, const QString &name, qint64 maximum = 1000000000000LL) {
    const auto value = object.value(key);
    const bool ok = object.contains(key) && value.isDouble() && std::isfinite(value.toDouble()) &&
                    value.toDouble() >= 0 && value.toDouble() <= double(maximum) && std::floor(value.toDouble()) == value.toDouble();
    expect(ok, name, QStringLiteral("%1 must exist as a bounded nonnegative integer; actual=%2").arg(key, valueText(value)));
}

QJsonObject readJsonObject(const QString &path) {
    return QJsonDocument::fromJson(readBytes(path)).object();
}

QString compact(const QString &text) {
    return text.normalized(QString::NormalizationForm_KC).remove(QRegularExpression(QStringLiteral("\\s+")));
}

struct DrawnText {
    QString raw;
    double x = 0;
    double y = 0;
    double alpha = 1;
};

QVector<DrawnText> drawnTexts(const NativeHud &hud) {
    QVector<double> saved;
    double alpha = 1.;
    QVector<DrawnText> texts;
    for (const auto &entry : hud.commands) {
        const auto command = entry.toArray();
        if (command.isEmpty()) {
            continue;
        }
        const auto op = command.first().toString();
        if (op == "save") {
            saved.append(alpha);
        } else if (op == "restore" && !saved.isEmpty()) {
            alpha = saved.takeLast();
        } else if (op == "alpha") {
            alpha *= command.at(1).toDouble();
        } else if (op == "text") {
            texts.append({command.at(1).toString(), command.at(2).toDouble(), command.at(3).toDouble(), alpha});
        }
    }
    return texts;
}

QString blobOf(const QVector<DrawnText> &texts) {
    QString result;
    for (const auto &entry : texts) {
        if (entry.alpha > 0.001 && !entry.raw.trimmed().isEmpty()) {
            result += compact(entry.raw);
        }
    }
    return result;
}

QString traceTexts(const QVector<DrawnText> &texts) {
    QStringList values;
    for (const auto &entry : texts) {
        if (entry.alpha > 0.001 && !entry.raw.trimmed().isEmpty()) {
            values.append(QStringLiteral("(%1,%2,a%3)%4").arg(entry.x, 0, 'f', 1).arg(entry.y, 0, 'f', 1)
                              .arg(entry.alpha, 0, 'f', 2).arg(entry.raw));
        }
    }
    return values.join(QStringLiteral(" | "));
}

QString trace(const QVector<DrawnText> &texts) {
    return qEnvironmentVariableIsSet("RHINE_LOCAL_METADATA_TRACE") ? traceTexts(texts) : QString();
}

QString expectedFileSize(int bytes) {
    QStringList accepted;
    for (const double base : {1024., 1000.}) {
        const double value = double(bytes) / base;
        for (const int decimals : {0, 1, 2, 3}) {
            QString number = QString::number(value, 'f', decimals);
            if (number.contains('.')) {
                while (number.endsWith('0')) {
                    number.chop(1);
                }
                if (number.endsWith('.')) {
                    number.chop(1);
                }
            }
            if (!accepted.contains(number)) {
                accepted.append(number);
            }
        }
    }
    return accepted.join(QStringLiteral("/")) + QStringLiteral(" KB");
}

bool mentionsFileSize(const QString &blob, int bytes) {
    for (const double base : {1024., 1000.}) {
        const double value = double(bytes) / base;
        for (const int decimals : {0, 1, 2, 3}) {
            QString number = QString::number(value, 'f', decimals);
            if (number.contains('.')) {
                while (number.endsWith('0')) {
                    number.chop(1);
                }
                if (number.endsWith('.')) {
                    number.chop(1);
                }
            }
            if (blob.contains(number + QStringLiteral("KB"), Qt::CaseInsensitive)) {
                return true;
            }
        }
    }
    return false;
}

bool mentionsDurationToken(const QString &blob, qint64 milliseconds) {
    const qint64 seconds = std::max<qint64>(0, milliseconds) / 1000;
    const qint64 hours = seconds / 3600;
    const qint64 minutes = (seconds % 3600) / 60;
    const qint64 secs = seconds % 60;
    if (hours > 0) {
        const QString core = QStringLiteral("%1:%2:%3").arg(hours)
                                 .arg(minutes, 2, 10, QLatin1Char('0'))
                                 .arg(secs, 2, 10, QLatin1Char('0'));
        return blob.contains(core) || blob.contains(QStringLiteral("0") + core);
    }
    const QString core = QStringLiteral("%1:%2").arg(minutes).arg(secs, 2, 10, QLatin1Char('0'));
    return blob.contains(core) || blob.contains(QStringLiteral("0") + core);
}

QString getHitLabel(const QJsonArray &hits, const QString &action) {
    for (const auto &value : hits) {
        const auto hit = value.toObject();
        if (hit.value("action").toString() == action) {
            return hit.value("label").toString();
        }
    }
    return {};
}

QString expectedNumber(int value) {
    return QString::number(value);
}

void checkEncodedFormats(const QString &fixtures) {
    begin("F1 real FLAC/MP3/WAV technical properties and embedded tags");
    QTemporaryDir temp;
    const QString root = temp.filePath("encoded");
    const QString storage = temp.filePath("index");
    QVector<QPair<QString, QByteArray>> sources{{"rich24.flac", localMetadataFixture("rich24.flac")},
                                                {"id3-full.mp3", localMetadataFixture("id3-full.mp3")},
                                                {"comment-only.wav", localMetadataFixture("comment-only.wav")}};
    bool written = true;
    for (const auto &source : sources) {
        written &= !source.second.isEmpty() && writeBytes(root + "/" + source.first, source.second);
    }
    expect(written, "embedded synthetic fixtures decode and write", QStringLiteral("fixtures=%1").arg(fixtures));
    if (!written) {
        finish();
        return;
    }
    QVector<QByteArray> before;
    for (const auto &source : sources) {
        before.append(hexHash(readBytes(root + "/" + source.first)));
    }
    LocalMusicLibrary library(storage);
    library.importPaths({root});
    const bool ready = waitFor([&] { return !library.busy; });
    const QJsonArray songs = library.songs();
    expect(ready && songs.size() == 3, "three real encoded files are indexed", QStringLiteral("ready=%1 count=%2 status=%3")
        .arg(ready).arg(songs.size()).arg(library.status));
    const QJsonObject flac = byTitle(songs, QStringLiteral("星河长夜"));
    const QJsonObject mp3 = byTitle(songs, QStringLiteral("潮声协奏"));
    const QJsonObject wav = byTitle(songs, QStringLiteral("浅湾晨雾"));
    if (flac.isEmpty() || mp3.isEmpty() || wav.isEmpty()) {
        std::fprintf(stderr, "[local metadata indexed titles] %s\n", QJsonDocument(songs).toJson(QJsonDocument::Compact).constData());
    }

    // FLAC: real libFLAC stream, 24-bit / 96 kHz / stereo / two seconds.
    expectNumber(flac, "bitDepth", 24, "FLAC reports its real 24-bit lossless source depth");
    expectNumber(flac, "channels", 2, "FLAC reports real stereo channel count");
    expect(flac.value("sampleRate").toInt() == 48000, "FLAC sampleRate=48000", QStringLiteral("actual=%1").arg(valueText(flac.value("sampleRate"))));
    expect(flac.value("duration").toInt() == 250, "FLAC duration=250 ms", QStringLiteral("actual=%1").arg(valueText(flac.value("duration"))));
    expectNumber(flac, "fileSize", sources.at(0).second.size(), "FLAC fileSize equals actual source bytes");
    expectNumber(flac, "bitrate", flac.value("bitrate").toInt(), "FLAC bitrate is a known integer from encoded stream");
    expect(flac.value("bitrate").toInt() > 0, "FLAC bitrate positive", valueText(flac.value("bitrate")));
    expectString(flac, "format", "FLAC", "FLAC format label stable");
    expectString(flac, "date", "2010-01-24", "FLAC keeps full embedded recording date");
    expectString(flac, "trackNumber", "02", "FLAC trackNumber keeps existing two-digit string");
    expectString(flac, "discNumber", "01", "FLAC discNumber keeps existing two-digit string");
    expectNumber(flac, "trackTotal", 9, "FLAC parses TRACKNUMBER n/total");
    expectNumber(flac, "discTotal", 2, "FLAC parses DISCNUMBER n/total");
    expectString(flac, "copyright", QStringLiteral("© 2010 星河音乐出版集团有限公司 保留所有权利 未经书面许可不得复制或传播"), "FLAC copyright preserved");
    expectString(flac, "publisher", QStringLiteral("星河音乐出版有限公司"), "FLAC publisher preserved");
    expectString(flac, "description", QStringLiteral("潮汐之间，是一张关于归途与潮声的概念专辑。 第二行：我们在夜晚听见海风，也听见彼此。 尾声（特别版）：感谢每一位同行者。"), "FLAC DESCRIPTION keeps all paragraphs in order with embedded whitespace normalized to single spaces");
    expectString(flac, "comment", QStringLiteral("内嵌备注：FLAC 试听片段，仅用于回归测试。"), "FLAC COMMENT stays separate from DESCRIPTION");

    // MP3: real MPEG audio with ID3v2.4. Lossy bit depth is unknown, never fabricated as 16.
    const QString mp3Basics = valueText(mp3.value("format")) + QStringLiteral(" rate=") + valueText(mp3.value("sampleRate")) + QStringLiteral(" bitrate=") + valueText(mp3.value("bitrate"));
    expect(mp3.value("format").toString() == "MP3" && mp3.value("sampleRate").toInt() == 44100 && mp3.value("bitrate").toInt() == 130,
           "MP3 existing format/rate/bitrate parsed", mp3Basics);
    expect(mp3.value("duration").toInt() >= 1900 && mp3.value("duration").toInt() <= 2300,
           "MP3 duration is the real approximately two-second stream", valueText(mp3.value("duration")));
    expect(mp3.contains("bitDepth") && mp3.value("bitDepth").isDouble() && mp3.value("bitDepth").toDouble() == 0,
           "MP3 unknown bit depth is explicitly zero", QStringLiteral("bitDepth actual=%1").arg(valueText(mp3.value("bitDepth"))));
    expect(mp3.contains("channels") && mp3.value("channels").isDouble() && mp3.value("channels").toDouble() == 2,
           "MP3 real channel count is two", QStringLiteral("channels actual=%1").arg(valueText(mp3.value("channels"))));
    expectNumber(mp3, "fileSize", sources.at(1).second.size(), "MP3 fileSize equals source bytes");
    expectString(mp3, "date", "2018-11-03", "MP3 full ID3 recording date is not truncated to year");
    expectString(mp3, "trackNumber", "03", "MP3 trackNumber normalized from 3/12");
    expectString(mp3, "discNumber", "02", "MP3 discNumber normalized from 2/3");
    expectNumber(mp3, "trackTotal", 12, "MP3 TRCK total parsed");
    expectNumber(mp3, "discTotal", 3, "MP3 TPOS total parsed");
    expectString(mp3, "copyright", QStringLiteral("℗ 2018 海港音乐工作室 版权所有"), "MP3 TCOP copyright preserved with unicode");
    expectString(mp3, "publisher", QStringLiteral("海港独立发行"), "MP3 TPUB publisher preserved");
    expectString(mp3, "description", "", "MP3 absent description is an empty string");
    expectString(mp3, "comment", "", "MP3 absent comment is an empty string, not encoder noise");

    // WAV: real 24-bit PCM, ffmpeg-written RIFF INFO tags.
    const QString wavBasics = valueText(wav.value("format")) + QStringLiteral(" rate=") + valueText(wav.value("sampleRate")) + QStringLiteral(" duration=") + valueText(wav.value("duration"));
    expect(wav.value("format").toString() == "WAV" && wav.value("sampleRate").toInt() == 48000 && wav.value("duration").toInt() == 300,
           "WAV existing format/rate/duration parsed", wavBasics);
    expect(wav.value("bitrate").toInt() > 0, "WAV real PCM bitrate positive", valueText(wav.value("bitrate")));
    expect(wav.contains("bitDepth") && wav.value("bitDepth").isDouble() && wav.value("bitDepth").toDouble() == 24,
           "WAV reports real packed 24-bit PCM depth", QStringLiteral("bitDepth actual=%1").arg(valueText(wav.value("bitDepth"))));
    expect(wav.contains("channels") && wav.value("channels").isDouble() && wav.value("channels").toDouble() == 2,
           "WAV reports real stereo channels", QStringLiteral("channels actual=%1").arg(valueText(wav.value("channels"))));
    expectNumber(wav, "fileSize", sources.at(2).second.size(), "WAV fileSize equals source bytes");
    expectString(wav, "date", "2022-06-18", "WAV embedded full date preserved");
    expectString(wav, "comment", QStringLiteral("这是一段来自内嵌备注的专辑介绍，并非在线抓取。"), "WAV embedded comment preserved");
    expectString(wav, "copyright", "", "WAV absent copyright stays empty");
    expectString(wav, "description", "", "WAV absent description stays empty");
    expectString(wav, "publisher", "", "WAV absent publisher stays empty");

    bool untouched = true;
    for (int i = 0; i < sources.size(); ++i) {
        untouched &= hexHash(readBytes(root + "/" + sources.at(i).first)) == before.at(i);
    }
    expect(untouched, "indexing never rewrites user audio bytes");
    expectNumber(flac, "trackTotal", 9, "FLAC embedded totals parsed from Vorbis comments");
    finish();
}

void checkAliasesAndInvalid(const QString &fixtures) {
    begin("F2 dedicated total aliases, malformed values and missing fields");
    QTemporaryDir temp;
    const QString root = temp.filePath("encoded");
    const QString storage = temp.filePath("index");
    writeBytes(root + "/tide-01.flac", localMetadataFixture("tide-01.flac"));
    writeBytes(root + "/tide-03.flac", localMetadataFixture("tide-03.flac"));
    writeBytes(root + "/invalid.wav", malformedId3Wave());
    writeBytes(root + "/missing.wav", infoWave("Missing Values", "Missing Album", 1000));
    LocalMusicLibrary library(storage);
    library.importPaths({root});
    const bool ready = waitFor([&] { return !library.busy; });
    const QJsonArray songs = library.songs();
    expect(ready && songs.size() == 4, "alias/malformed/missing fixtures indexed", QStringLiteral("count=%1 status=%2").arg(songs.size()).arg(library.status));
    const QJsonObject first = byTitle(songs, QStringLiteral("潮汐序曲"));
    const QJsonObject third = byTitle(songs, QStringLiteral("归航"));
    const QJsonObject invalid = byTitle(songs, QStringLiteral("Invalid Bounds"));
    const QJsonObject missing = byTitle(songs, QStringLiteral("Missing Values"));
    expectNumber(first, "trackTotal", 9, "FLAC TRACKTOTAL alias recognized without n/total");
    expectNumber(first, "discTotal", 2, "FLAC TOTALDISCS alias recognized with numeric DISCNUMBER");
    expectNumber(third, "trackTotal", 9, "FLAC TOTALTRACKS alias recognized without n/total");
    expectNumber(third, "discTotal", 2, "FLAC DISCTOTAL alias recognized with numeric DISCNUMBER");
    expect(first.value("discNumber").toString() == "01" && third.value("discNumber").toString() == "02",
           "discNumber formatting stays stable with separate total tags", valueText(first.value("discNumber")) + QStringLiteral("/") + valueText(third.value("discNumber")));
    expect(third.value("date").toString()=="2010-01-24", "dedicated-tag track still keeps full date", valueText(third.value("date")));
    expect(invalid.value("title").toString() == "Invalid Bounds" && invalid.value("album").toString() == "Bounds Album",
           "malformed numeric tags do not discard otherwise readable track", QJsonDocument(invalid).toJson(QJsonDocument::Compact));
    expect(invalid.contains("trackTotal") && invalid.value("trackTotal").isDouble() && invalid.value("trackTotal").toDouble() == 0,
           "negative/overflow track total rejected to zero", QStringLiteral("actual=%1").arg(valueText(invalid.value("trackTotal"))));
    expect(invalid.contains("discTotal") && invalid.value("discTotal").isDouble() && invalid.value("discTotal").toDouble() == 0,
           "non-numeric/negative disc total rejected to zero", QStringLiteral("actual=%1").arg(valueText(invalid.value("discTotal"))));
    expect(invalid.contains("copyright") && invalid.value("copyright").isString() && invalid.value("copyright").toString().isEmpty(),
           "missing malformed-fixture copyright yields empty string", valueText(invalid.value("copyright")));
    expect(missing.contains("bitDepth") && missing.value("bitDepth").isDouble() && missing.value("bitDepth").toDouble() == 16 && missing.value("channels").toDouble() == 1,
           "untagged PCM WAV still reports real 16-bit mono stream", QStringLiteral("bitDepth=%1 channels=%2").arg(valueText(missing.value("bitDepth")), valueText(missing.value("channels"))));
    expectNumber(missing, "fileSize", infoWave("Missing Values", "Missing Album", 1000).size(), "untagged WAV fileSize comes from actual disk bytes");
    expectNumber(missing, "trackTotal", 0, "missing track total is zero");
    expectNumber(missing, "discTotal", 0, "missing disc total is zero");
    for (const auto &key : {QStringLiteral("copyright"), QStringLiteral("publisher"), QStringLiteral("description"), QStringLiteral("comment"), QStringLiteral("date")}) {
        expect(missing.contains(key) && missing.value(key).isString() && missing.value(key).toString().isEmpty(),
               QStringLiteral("missing WAV %1 is an explicit empty string").arg(key), valueText(missing.value(key)));
    }
    finish();
}

void checkCacheUpgrade() {
    begin("F3 legacy index one-time upgrade and subsequent reuse");
    QTemporaryDir temp;
    const QString root = temp.filePath("music");
    const QString storage = temp.filePath("storage");
    writeBytes(root + "/rich24.flac", localMetadataFixture("rich24.flac"));
    writeBytes(root + "/id3-full.mp3", localMetadataFixture("id3-full.mp3"));
    QJsonArray originalSongs;
    QJsonArray originalRoots;
    {
        LocalMusicLibrary original(storage);
        original.importPaths({root});
        expect(waitFor([&] { return !original.busy; }) && original.songs().size() == 2, "fresh index created before legacy simulation", QStringLiteral("count=%1").arg(original.songs().size()));
        originalSongs = original.songs();
        originalRoots = original.roots();
    }
    const QSet<QString> oldKeys{QStringLiteral("provider"), QStringLiteral("kind"), QStringLiteral("key"), QStringLiteral("id"),
                                 QStringLiteral("path"), QStringLiteral("url"), QStringLiteral("title"), QStringLiteral("artist"),
                                 QStringLiteral("album"), QStringLiteral("duration"), QStringLiteral("sampleRate"), QStringLiteral("bitrate"),
                                 QStringLiteral("format"), QStringLiteral("fingerprint"), QStringLiteral("date"), QStringLiteral("genre"),
                                 QStringLiteral("trackNumber"), QStringLiteral("discNumber"), QStringLiteral("albumID"),
                                 QStringLiteral("artists"), QStringLiteral("cover"), QStringLiteral("localLyrics")};
    QJsonArray legacySongs;
    for (const auto &entry : originalSongs) {
        QJsonObject song;
        const auto full = entry.toObject();
        for (auto it = full.begin(); it != full.end(); ++it) {
            if (oldKeys.contains(it.key())) {
                song.insert(it.key(), it.value());
            }
        }
        song["date"] = full["title"].toString() == QStringLiteral("星河长夜") ? QStringLiteral("2010") : QStringLiteral("2018");
        legacySongs.append(song);
    }
    const QJsonObject futureValue{{"marker", "metadata-future-cache"}, {"values", QJsonArray{1, 2, 3}}};
    const QJsonObject legacy{{"version", 1}, {"roots", originalRoots}, {"songs", legacySongs}, {"unknownFutureCache", futureValue}};
    const QString indexPath = storage + "/index.json";
    expect(writeBytes(indexPath, QJsonDocument(legacy).toJson()), "legacy version-1 cache written without new fields");
    QJsonArray upgradedSongs;
    {
        LocalMusicLibrary upgraded(storage);
        upgraded.rescan();
        const bool ready = waitFor([&] { return !upgraded.busy; });
        upgradedSongs = upgraded.songs();
        const QJsonObject rich = byTitle(upgradedSongs, QStringLiteral("星河长夜"));
        const QJsonObject mp3 = byTitle(upgradedSongs, QStringLiteral("潮声协奏"));
        expect(ready && upgraded.status.contains(QStringLiteral("读取 2")) && upgraded.status.contains(QStringLiteral("复用 0")),
               "old cache without metadata revision re-reads each track exactly once", upgraded.status);
        expect(rich.value("bitDepth").toDouble() == 24 && rich.value("channels").toDouble() == 2 && rich.value("trackTotal").toInt() == 9 && rich.value("date").toString() == "2010-01-24",
               "upgrade repopulates FLAC technical fields, totals and full date", QJsonDocument(rich).toJson(QJsonDocument::Compact));
        expect(mp3.value("trackTotal").toInt() == 12 && mp3.value("discTotal").toInt() == 3 && mp3.value("publisher").toString() == QStringLiteral("海港独立发行") && mp3.value("date").toString() == QStringLiteral("2018-11-03"),
               "upgrade repopulates MP3 tags and full date", QJsonDocument(mp3).toJson(QJsonDocument::Compact));
        const QJsonObject saved = readJsonObject(indexPath);
        expect(saved.value("version").toInt() == 1, "cache format version remains readable version 1", valueText(saved.value("version")));
        expect(saved.contains("unknownFutureCache") && saved.value("unknownFutureCache").toObject() == futureValue,
               "unknown future cache payload survives upgraded save", QJsonDocument(saved).toJson(QJsonDocument::Compact).left(5000));
    }
    {
        LocalMusicLibrary reused(storage);
        reused.rescan();
        const bool ready = waitFor([&] { return !reused.busy; });
        expect(ready && reused.status.contains(QStringLiteral("复用 2")) && reused.status.contains(QStringLiteral("读取 0")),
               "second launch reuses upgraded cache with zero rereads", reused.status);
        expect(reused.songs() == upgradedSongs, "reused upgraded tracks are exactly what was persisted", QStringLiteral("expected=%1 actual=%2").arg(upgradedSongs.size()).arg(reused.songs().size()));
        const QJsonObject saved = readJsonObject(indexPath);
        expect(saved.value("unknownFutureCache").toObject() == futureValue, "unknown cache payload still present after reuse save");
    }
    finish();
}

quint32 le32(const QByteArray &bytes, int at) {
    return quint32(quint8(bytes.at(at))) | (quint32(quint8(bytes.at(at + 1))) << 8) |
           (quint32(quint8(bytes.at(at + 2))) << 16) | (quint32(quint8(bytes.at(at + 3))) << 24);
}

void appendLe32(QByteArray &bytes, quint32 value) {
    bytes += char(value & 0xff);
    bytes += char((value >> 8) & 0xff);
    bytes += char((value >> 16) & 0xff);
    bytes += char((value >> 24) & 0xff);
}

QByteArray flacWithComments(const QByteArray &source, const QList<QPair<QString, QString>> &edits) {
    if (!source.startsWith("fLaC")) {
        return {};
    }
    QByteArray result = source.left(4);
    int pos = 4;
    while (pos + 4 <= source.size()) {
        const int first = quint8(source.at(pos));
        const int type = first & 0x7f;
        const bool last = (first & 0x80) != 0;
        const int length = (quint8(source.at(pos + 1)) << 16) | (quint8(source.at(pos + 2)) << 8) | quint8(source.at(pos + 3));
        if (pos + 4 + length > source.size()) {
            return {};
        }
        QByteArray payload = source.mid(pos + 4, length);
        if (type == 4) {
            if (payload.size() < 8) {
                return {};
            }
            const quint32 vendorLength = le32(payload, 0);
            if (qint64(4 + vendorLength + 4) > payload.size()) {
                return {};
            }
            const QByteArray vendor = payload.mid(4, int(vendorLength));
            int p = int(4 + vendorLength);
            const quint32 count = le32(payload, p);
            p += 4;
            QVector<QByteArray> comments;
            for (quint32 i = 0; i < count; ++i) {
                if (qint64(p) + 4 > payload.size()) {
                    return {};
                }
                const quint32 size = le32(payload, p);
                p += 4;
                if (qint64(p) + size > payload.size()) {
                    return {};
                }
                const QByteArray raw = payload.mid(p, int(size));
                p += int(size);
                const QString key = QString::fromUtf8(raw.left(raw.indexOf('='))).toUpper();
                bool replaced = false;
                for (const auto &edit : edits) {
                    if (edit.first.compare(key, Qt::CaseInsensitive) == 0) {
                        replaced = true;
                        if (!edit.second.isEmpty()) {
                            comments.append(edit.first.toUtf8() + '=' + edit.second.toUtf8());
                        }
                        break;
                    }
                }
                if (!replaced) {
                    comments.append(raw);
                }
            }
            for (const auto &edit : edits) {
                bool existed = false;
                for (const QByteArray &raw : comments) {
                    existed |= QString::fromUtf8(raw.left(raw.indexOf('='))).compare(edit.first, Qt::CaseInsensitive) == 0;
                }
                if (!existed && !edit.second.isEmpty()) {
                    comments.append(edit.first.toUtf8() + '=' + edit.second.toUtf8());
                }
            }
            QByteArray rebuilt;
            appendLe32(rebuilt, quint32(vendor.size()));
            rebuilt += vendor;
            appendLe32(rebuilt, quint32(comments.size()));
            for (const QByteArray &comment : comments) {
                appendLe32(rebuilt, quint32(comment.size()));
                rebuilt += comment;
            }
            const quint32 newLength = quint32(rebuilt.size());
            result += char((last ? 0x80 : 0) | 4);
            result += char((newLength >> 16) & 0xff);
            result += char((newLength >> 8) & 0xff);
            result += char(newLength & 0xff);
            result += rebuilt;
        } else {
            result += source.mid(pos, 4 + length);
        }
        pos += 4 + length;
        if (last) {
            result += source.mid(pos);
            return result;
        }
    }
    return {};
}

bool mentionsTotalDuration(const QString &blob, qint64 milliseconds) {
    const qint64 floorSeconds = std::max<qint64>(0, milliseconds) / 1000;
    const qint64 roundedSeconds = (std::max<qint64>(0, milliseconds) + 500) / 1000;
    for (const qint64 seconds : {floorSeconds, roundedSeconds}) {
    const qint64 hours = seconds / 3600;
    const qint64 minutes = (seconds % 3600) / 60;
    const qint64 secs = seconds % 60;
    const QString mm = QStringLiteral("%1").arg(minutes, 2, 10, QLatin1Char('0'));
    const QString ss = QStringLiteral("%1").arg(secs, 2, 10, QLatin1Char('0'));
    QStringList candidates;
    if (hours > 0) {
        candidates << QStringLiteral("%1:%2:%3").arg(hours).arg(mm, ss)
                   << QStringLiteral("%1:%2:%3").arg(hours, 2, 10, QLatin1Char('0')).arg(mm, ss);
    }
    candidates << QStringLiteral("%1:%2").arg(minutes).arg(ss) << QStringLiteral("%1:%2").arg(minutes, 2, 10, QLatin1Char('0')).arg(ss)
               << QStringLiteral("%1:%2").arg(seconds / 60).arg(ss);
    const QString hourWord = hours > 0 ? QString::number(hours) + QStringLiteral("小时") : QString();
    candidates << QStringLiteral("%1%2分%3秒").arg(hourWord).arg(minutes).arg(secs)
               << QStringLiteral("%1%2分%3秒").arg(hourWord).arg(minutes, 2, 10, QLatin1Char('0')).arg(secs, 2, 10, QLatin1Char('0'))
               << QStringLiteral("%1%2分%3秒").arg(hourWord).arg(minutes).arg(secs, 2, 10, QLatin1Char('0'));
    if (hours == 0) {
        candidates << QStringLiteral("%1秒").arg(seconds);
    }
    for (const QString &candidate : candidates) {
        if (blob.contains(candidate, Qt::CaseInsensitive)) {
            return true;
        }
    }
    }
    return false;
}

bool countsAllEqual(const QString &blob, int expected);

QList<int> displayedTrackCounts(const QString &blob) {
    QList<int> counts;
    const QRegularExpression expression(QStringLiteral("(\\d{1,3})首"));
    auto matches = expression.globalMatch(blob);
    while (matches.hasNext()) {
        counts.append(matches.next().captured(1).toInt());
    }
    return counts;
}

struct Rig {
    QTemporaryDir temp;
    QString root;
    QString storage;
    std::unique_ptr<Host> host;
    std::unique_ptr<MusicLibrary> music;
    std::unique_ptr<NativeHud> hud;
    QJsonArray requests;
    bool indexed = false;
    QString error;

    Rig(Glyphs &glyphs, const QVector<QPair<QString, QByteArray>> &files, bool bindHud = true) {
        root = temp.filePath("music");
        storage = temp.filePath("index");
        QDir().mkpath(root);
        if (!temp.isValid() || !QDir().mkpath(storage)) {
            error = QStringLiteral("unable to create an isolated fixture directory");
            return;
        }
        for (const auto &file : files) {
            if (!writeBytes(root + "/" + file.first, file.second)) {
                error = QStringLiteral("unable to write fixture %1").arg(file.first);
                return;
            }
        }
        host = std::make_unique<Host>(qEnvironmentVariable("RHINE_LOCAL_METADATA_ROOT"), false);
        host->setPreference(QStringLiteral("provider"), QStringLiteral("local"));
        host->fixture = [this](QString route, QJsonObject) {
            requests.append(route);
            return QJsonObject{{"code", 200}, {"value", QJsonObject{}}};
        };
        music = std::make_unique<MusicLibrary>(host.get(), QJsonObject{});
        music->local = std::make_unique<LocalMusicLibrary>(storage, false);
        QObject::connect(music->local.get(), &LocalMusicLibrary::changed, music.get(), [this] {
            if (music->isLocal()) {
                music->refreshLocal();
            }
        });
        music->provider = QStringLiteral("local");
        music->api.provider = QStringLiteral("local");
        music->uid.clear();
        music->nickname.clear();
        if (!music->local) {
            error = QStringLiteral("local library was not created");
            return;
        }
        music->local->importPaths({root});
        indexed = waitFor([this] { return !music->local->busy; });
        music->refreshLocal();
        music->refreshArchive();
        if (bindHud) {
            HudSceneActions scene;
            scene.mode = [](QString) {};
            scene.pointer = [](QString, double, double, double) {};
            hud = std::make_unique<NativeHud>(host.get(), &glyphs, music.get(), scene);
            hud->reduced = true;
        }
    }

    QJsonObject song(const QString &title) const {
        return byTitle(music->local->songs(), title);
    }

    QVector<DrawnText> draw(const QString &tabName, double time = 1000) {
        hud->tab = tabName;
        hud->draw(QJsonObject{{"mode", "detail"}, {"detail", 1}}, 1920, time);
        return drawnTexts(*hud);
    }
};

void checkRealFormatHud(Glyphs &glyphs) {
    begin("F4 real encoded file-info display, altered bytes and no false placeholders");
    const QByteArray before = localMetadataFixture("rich24.flac");
    Rig rig(glyphs, {{"rich24.flac", before}, {"id3-full.mp3", localMetadataFixture("id3-full.mp3")},
                     {"comment-only.wav", localMetadataFixture("comment-only.wav")}});
    expect(rig.error.isEmpty() && rig.indexed && rig.music->local->songs().size() == 3,
           "real local files are indexed and reachable through persistent MusicLibrary", rig.error + rig.music->local->status);
    if (!rig.error.isEmpty() || !rig.indexed) {
        finish();
        return;
    }
    expect(rig.music->provider == "local" && rig.music->isLocal(), "test uses the real local provider, not a mock data model",
           rig.music->provider);
    const QJsonObject flac = rig.song(QStringLiteral("星河长夜"));
    const QJsonObject mp3 = rig.song(QStringLiteral("潮声协奏"));
    const QJsonObject wav = rig.song(QStringLiteral("浅湾晨雾"));
    rig.music->current = flac;
    rig.music->tracks = {};
    rig.music->albumLoaded = false;
    auto texts = rig.draw("overview");
    QString blob = blobOf(texts);
    const QVector<DrawnText> fileInfoTexts = texts;
    expect(!blob.contains(QStringLiteral("相关信息有点少")), "local song file info never falls back to the generic empty-information message", traceTexts(texts));
    expect(blob.contains(QStringLiteral("文件信息")), "local song overview keeps the 文件信息 heading", traceTexts(texts));
    for (const QString &label : {QStringLiteral("位深"), QStringLiteral("采样率"), QStringLiteral("比特率"), QStringLiteral("声道"),
                                 QStringLiteral("格式"), QStringLiteral("文件大小"), QStringLiteral("发行时间"), QStringLiteral("版权")}) {
        expect(blob.contains(label), QStringLiteral("rich FLAC file info shows label %1").arg(label), traceTexts(texts));
    }
    expect(QRegularExpression(QStringLiteral("24\\s*(?:bit|位)"), QRegularExpression::CaseInsensitiveOption).match(blobOf(texts)).hasMatch(),
           "rich FLAC shows its real lossless 24-bit depth", traceTexts(texts));
    expect(QRegularExpression(QStringLiteral("48(?:\\.0+)?\\s*kHz"), QRegularExpression::CaseInsensitiveOption).match(blobOf(texts)).hasMatch(),
           "rich FLAC shows 48 kHz sample rate", traceTexts(texts));
    expect(QRegularExpression(QStringLiteral("\\d+(?:\\.\\d+)?\\s*kbps"), QRegularExpression::CaseInsensitiveOption).match(blobOf(texts)).hasMatch(),
           "rich FLAC shows a real encoded bitrate with kbps unit", traceTexts(texts));
    expect(blob.contains(QStringLiteral("立体声")), "rich FLAC reports true stereo channels in readable form", traceTexts(texts));
    expect(blob.contains(QStringLiteral("FLAC")), "format row shows FLAC", traceTexts(texts));
    expect(mentionsFileSize(blob, before.size()), "file size is shown in human-readable units from actual on-disk bytes",
           QStringLiteral("bytes=%1 expectedUnit=%2").arg(before.size()).arg(expectedFileSize(before.size())));
    expect(blob.contains(QStringLiteral("2010-01-24")), "release row shows full embedded date, not just 2010", traceTexts(texts));
    expect(blob.contains(QStringLiteral("星河音乐出版集团有限公司")), "copyright row exposes the real embedded declaration without truncating it to a symbol", traceTexts(texts));
    const int initialRequests = rig.requests.size();
    expect(hexHash(readBytes(rig.root + "/rich24.flac")) == hexHash(before), "drawing and scanning did not rewrite the user's original FLAC bytes");

    rig.music->current = mp3;
    texts = rig.draw("overview", 1010);
    blob = blobOf(texts);
    expect(!blob.contains(QStringLiteral("相关信息有点少")), "lossy local song also keeps a real file-info panel", traceTexts(texts));
    expect(blob.contains("MP3") && blob.contains("44.1") && QRegularExpression(QStringLiteral("\\d+(?:\\.\\d+)?\\s*kbps"), QRegularExpression::CaseInsensitiveOption).match(blob).hasMatch(),
           "MP3 file info shows real container, sample rate and bitrate", traceTexts(texts));
    expect(QRegularExpression(QStringLiteral("位深[^。]{0,32}未知")).match(blob).hasMatch() || blob.contains(QStringLiteral("未知bit")),
           "MP3 unknown lossy bit depth is honestly marked unknown rather than hard-coded to 16", traceTexts(texts));
    expect(blob.contains(QStringLiteral("立体声")) && blob.contains(QStringLiteral("2018-11-03")) && blob.contains(QStringLiteral("海港音乐工作室")),
           "MP3 file info shows stereo, complete date and its own copyright", traceTexts(texts));
    expect(mentionsFileSize(blob, localMetadataFixture("id3-full.mp3").size()), "MP3 file size comes from actual encoded bytes");
    expect(!blob.contains(QStringLiteral("星河音乐出版集团有限公司")), "previous FLAC's copyright never leaks into MP3 file info", traceTexts(texts));

    rig.music->current = wav;
    texts = rig.draw("overview", 1020);
    blob = blobOf(texts);
    expect(blob.contains("WAV") && blob.contains(QStringLiteral("立体声")) && blob.contains("24") &&
           QRegularExpression(QStringLiteral("48(?:\\.0+)?\\s*kHz"), QRegularExpression::CaseInsensitiveOption).match(blob).hasMatch() &&
           QRegularExpression(QStringLiteral("\\d+(?:\\.\\d+)?\\s*kbps"), QRegularExpression::CaseInsensitiveOption).match(blob).hasMatch(),
           "24-bit WAV file info shows real format, depth, channels, rate and bitrate", traceTexts(texts));
    expect(blob.contains(QStringLiteral("2022-06-18")) && mentionsFileSize(blob, localMetadataFixture("comment-only.wav").size()),
           "WAV file info shows embedded date and actual human-readable file size", traceTexts(texts));
    expect(!blob.contains(QStringLiteral("℗")) && !blob.contains(QStringLiteral("©")) && !blob.contains(QStringLiteral("星河音乐出版集团有限公司")),
           "WAV without copyright tag does not borrow another song's copyright", traceTexts(texts));
    expect(rig.requests.size() == initialRequests, "local file-information display performs no network requests", QString::number(rig.requests.size()));
    Q_UNUSED(fileInfoTexts);
    finish();
}

// 竖屏歌曲操作面板的详情正文最多显示 4 行，本地文件信息必须在这 4 行内给出关键字段。
void checkCompactFileSummary(Glyphs &glyphs) {
    begin("F4b compact portrait song options keep the key local file facts within four lines");
    const QByteArray before = localMetadataFixture("rich24.flac");
    Rig rig(glyphs, {{"rich24.flac", before}, {"comment-only.wav", localMetadataFixture("comment-only.wav")}});
    expect(rig.error.isEmpty() && rig.indexed && rig.music->local->songs().size() == 2,
           "compact fixtures are indexed through the real local provider", rig.error + rig.music->local->status);
    if (!rig.error.isEmpty() || !rig.indexed) {
        finish();
        return;
    }
    const double compactWidth = 393. * 1080 / 852;
    const auto drawCompact = [&rig, compactWidth](const QJsonObject &song, double time) {
        rig.music->current = song;
        rig.music->tracks = {};
        rig.music->albumLoaded = false;
        rig.hud->tab = QStringLiteral("overview");
        rig.hud->draw(QJsonObject{{"mode", "detail"}, {"detail", 1}}, compactWidth, time);
        rig.hud->action(QStringLiteral("mobile:song-options"));
        rig.hud->draw(QJsonObject{{"mode", "detail"}, {"detail", 1}}, compactWidth, time + 1);
        return blobOf(drawnTexts(*rig.hud));
    };

    const auto flacBlob = drawCompact(rig.song(QStringLiteral("星河长夜")), 2000);
    expect(flacBlob.contains(QStringLiteral("歌曲操作")), "compact draw actually opened the song options sheet", flacBlob);
    expect(flacBlob.contains(QStringLiteral("FLAC")), "compact summary shows the container format", flacBlob);
    expect(QRegularExpression(QStringLiteral("24\\s*bit"), QRegularExpression::CaseInsensitiveOption).match(flacBlob).hasMatch(),
           "compact summary shows the 24-bit depth", flacBlob);
    expect(QRegularExpression(QStringLiteral("48(?:\\.0+)?\\s*kHz"), QRegularExpression::CaseInsensitiveOption).match(flacBlob).hasMatch(),
           "compact summary shows the 48 kHz sample rate", flacBlob);
    expect(flacBlob.contains(QStringLiteral("立体声")), "compact summary shows the channel layout", flacBlob);
    expect(mentionsFileSize(flacBlob, before.size()), "compact summary shows the real file size", flacBlob);
    expect(flacBlob.contains(QStringLiteral("2010-01-24")), "compact summary shows the full release date", flacBlob);
    expect(flacBlob.contains(QStringLiteral("星河音乐出版集团有限公司")),
           "compact summary still reaches the copyright statement within four lines", flacBlob);
    expect(!flacBlob.contains(QStringLiteral("文件信息")),
           "compact summary spends no line on the fixed heading used by the desktop panel", flacBlob);

    const auto wavBlob = drawCompact(rig.song(QStringLiteral("浅湾晨雾")), 2010);
    expect(wavBlob.contains(QStringLiteral("WAV")) && wavBlob.contains(QStringLiteral("2022-06-18")),
           "compact summary of a second local song shows its own format and date", wavBlob);
    expect(!wavBlob.contains(QStringLiteral("星河音乐出版集团有限公司")),
           "compact summary never borrows another song's copyright", wavBlob);
    expect(!wavBlob.contains(QStringLiteral("未知")),
           "compact summary omits unknown fields instead of printing placeholders", wavBlob);
    expect(rig.requests.isEmpty(), "compact file summary performs no network requests", QString::number(rig.requests.size()));
    finish();
}

void checkAggregateAndFourStates(Glyphs &glyphs) {
    begin("F5 album aggregation, four metadata states, refresh and row playback");
    const QByteArray rich = localMetadataFixture("rich24.flac");
    Rig trio(glyphs, {{"rich24.flac", rich}, {"tide-01.flac", localMetadataFixture("tide-01.flac")}, {"tide-03.flac", localMetadataFixture("tide-03.flac")}});
    expect(trio.error.isEmpty() && trio.indexed && trio.music->local->songs().size() == 3, "three real FLAC tracks form one local album in persistent library", trio.error + trio.music->local->status);
    if (trio.error.isEmpty() && trio.indexed) {
        const QJsonArray songs = trio.music->local->songs();
        const QJsonObject richSong = byTitle(songs, QStringLiteral("星河长夜"));
        const QJsonObject quietSong = byTitle(songs, QStringLiteral("归航"));
        qint64 expectedMs = 0;
        for (const auto &value : songs) {
            expectedMs += static_cast<qint64>(value.toObject().value("duration").toDouble());
        }
        expect(expectedMs > 3600 * 1000, "real album duration crosses the one-hour boundary", QString::number(expectedMs));
        trio.music->current = quietSong;
        trio.music->tracks = {};
        trio.music->albumLoaded = false;
        trio.music->sameAlbum();
        expect(trio.music->albumLoaded && trio.music->tracks.size() == 3 && trio.music->current.value("albumID") == richSong.value("albumID"),
               "sameAlbum loads all same-album local tracks, including for a track without its own description/copyright",
               QStringLiteral("loaded=%1 count=%2 current=%3").arg(trio.music->albumLoaded).arg(trio.music->tracks.size()).arg(QString::fromUtf8(QJsonDocument(trio.music->current).toJson(QJsonDocument::Compact))));
        auto overviewTexts = trio.draw("overview");
        const QString quietFileBlob = blobOf(overviewTexts);
        expect(quietFileBlob.contains(QStringLiteral("文件信息")) && !quietFileBlob.contains(QStringLiteral("星河音乐出版集团有限公司")) &&
               !quietFileBlob.contains(QStringLiteral("未经书面许可不得复制或传播")),
               "file info of a plain track never impersonates another track's embedded copyright", traceTexts(overviewTexts));
        trio.hud->action("tab:history");
        auto texts = trio.draw("history", 1001);
        QString blob = blobOf(texts);
        expect(trio.hud->tab == "history", "real album tab is active for local track", trio.hud->tab);
        expect(blob.contains(QStringLiteral("专辑简介")) && !blob.contains(QStringLiteral("暂无专辑简介")),
               "album with description from a fellow track is not a fake empty state", traceTexts(texts));
        for (const QString &piece : {QStringLiteral("是一张关于归途与潮声的概念专辑"), QStringLiteral("我们在夜晚听见海风"), QStringLiteral("感谢每一位同行者")}) {
            expect(blob.contains(piece), QStringLiteral("album overview shows wrapped multiline embedded description: %1").arg(piece), traceTexts(texts));
        }
        expect(blob.contains(QStringLiteral("星河音乐出版集团有限公司")) || blob.contains(QStringLiteral("保留所有权利")),
               "album page shows nonzero copyright obtained from another track on the same album", traceTexts(texts));
        expect(blob.contains(QStringLiteral("总时长")) || blob.contains(QStringLiteral("专辑时长")), "album page labels total duration with its meaning", traceTexts(texts));
        expect(mentionsTotalDuration(blob, expectedMs), "album page shows the sum of all three track durations with hour/minute/second carry",
               QStringLiteral("sumMs=%1").arg(expectedMs));
        const auto counts = displayedTrackCounts(blob);
        bool countConsistent = !counts.isEmpty();
        for (int count : counts) {
            countConsistent &= count == 3;
        }
        expect(countConsistent, "album count is three everywhere and never contradicts the track list", traceTexts(texts));
        expect(blob.contains(QStringLiteral("潮汐序曲")) && blob.contains(QStringLiteral("归航")) && blob.contains(QStringLiteral("星河长夜")),
               "all three same-album track titles remain visible alongside metadata", traceTexts(texts));
        const QString rowLabel = getHitLabel(trio.hud->hits, "music:album-track:1");
        expect(!rowLabel.isEmpty(), "album rows remain real clickable hits after showing aggregated metadata", traceTexts(texts));
        if (!rowLabel.isEmpty()) {
            trio.hud->action("music:album-track:1");
            expect(trio.music->current.value("title").toString() == rowLabel && trio.music->playContext.size() == 3,
                   "clicking an album row selects/plays that track with the full album context", QStringLiteral("selected=%1 context=%2 expectedRow=%3")
                       .arg(trio.music->current.value("title").toString()).arg(trio.music->playContext.size()).arg(rowLabel));
        }
        const QByteArray added = flacWithComments(rich, {{"TITLE", QStringLiteral("归潮新章")}});
        expect(!added.isEmpty() && writeBytes(trio.root + "/tide-04.flac", added), "a new real FLAC on the same album can be indexed for refresh");
        trio.music->local->rescan();
        const bool rescanned = waitFor([&] { return !trio.music->local->busy; });
        trio.music->refreshLocal();
        trio.music->refreshArchive();
        const QJsonObject newSong = trio.song(QStringLiteral("归潮新章"));
        expect(rescanned && !newSong.isEmpty() && trio.music->local->songs().size() == 4, "rescan discovers the added track on an already-open local library",
               QStringLiteral("rescanned=%1 status=%2").arg(rescanned).arg(trio.music->local->status));
        if (!newSong.isEmpty()) {
            trio.music->current = newSong;
            trio.music->albumLoaded = false;
            trio.music->sameAlbum();
            expect(trio.music->tracks.size() == 4, "re-entering/retriggering sameAlbum observes the new album membership", QString::number(trio.music->tracks.size()));
            trio.draw("overview");
            trio.hud->action("tab:history");
            const auto refreshedTexts = trio.draw("history", 1002);
            expect(trio.hud->tab == "history", "after switching tracks, the user can reopen the refreshed album tab", trio.hud->tab);
            const QString refreshedBlob = blobOf(refreshedTexts);
            const auto refreshedCounts = displayedTrackCounts(refreshedBlob);
            bool refreshedConsistent = refreshedCounts.size() > 0;
            for (int count : refreshedCounts) {
                refreshedConsistent &= count == 4;
            }
            expect(refreshedConsistent, "refreshed album count becomes four with no stale three-track summary", traceTexts(refreshedTexts));
            const qint64 addedDuration = richSong.value("duration").toInt();
            expect(mentionsTotalDuration(refreshedBlob, expectedMs + addedDuration), "refreshed album total includes the newly indexed duration and is not stale",
                   QStringLiteral("expectedSumMs=%1; durationLabel=%2").arg(expectedMs + addedDuration).arg(refreshedBlob.contains(QStringLiteral("总时长"))));
        }
        expect(trio.requests.isEmpty(), "local album aggregation and refresh make no network requests", QString::number(trio.requests.size()));
    }

    Rig full(glyphs, {{"rich24.flac", rich}});
    if (full.error.isEmpty() && full.indexed) {
        full.music->current = full.song(QStringLiteral("星河长夜"));
        full.music->sameAlbum();
        const qint64 richSongDuration = full.music->current.value("duration").toInt();
        const auto texts = full.draw("history", 1100);
        const QString blob = blobOf(texts);
        expect(blob.contains(QStringLiteral("是一张关于归途与潮声的概念专辑")) && blob.contains(QStringLiteral("感谢每一位同行者")),
               "full state: real multiline description is readable", traceTexts(texts));
        expect(blob.contains(QStringLiteral("总时长")) || blob.contains(QStringLiteral("专辑时长")), "full state: total duration remains labelled for one track", traceTexts(texts));
        expect(mentionsTotalDuration(blob, richSongDuration), "full state: one-track total duration is shown correctly", traceTexts(texts));
        const auto counts = displayedTrackCounts(blob);
        expect(counts.contains(1) && !counts.contains(0), "full state: one track count is one", traceTexts(texts));
        expect(blob.contains(QStringLiteral("版权")) && (blob.contains(QStringLiteral("星河音乐出版集团有限公司")) || blob.contains(QStringLiteral("保留所有权利"))),
               "full state: actual copyright is shown alongside description", traceTexts(texts));
        expect(!blob.contains(QStringLiteral("暂无专辑简介")), "full state: placeholder is absent when real description exists", traceTexts(texts));
    }

    const QByteArray descriptionOnlyBytes = flacWithComments(rich, {{"TITLE", QStringLiteral("只留简介")}, {"COPYRIGHT", QString()}});
    Rig descriptionOnly(glyphs, {{"description-only.flac", descriptionOnlyBytes}});
    if (descriptionOnly.error.isEmpty() && descriptionOnly.indexed) {
        descriptionOnly.music->current = descriptionOnly.song(QStringLiteral("只留简介"));
        descriptionOnly.music->sameAlbum();
        const auto texts = descriptionOnly.draw("history", 1200);
        const QString blob = blobOf(texts);
        expect(blob.contains(QStringLiteral("是一张关于归途与潮声的概念专辑")) && !blob.contains(QStringLiteral("暂无专辑简介")),
               "description-only state: actual description shows without requiring copyright", traceTexts(texts));
        expect(!blob.contains(QStringLiteral("星河音乐出版集团有限公司")) && !blob.contains(QStringLiteral("保留所有权利")),
               "description-only state: absent copyright is not fabricated or borrowed", traceTexts(texts));
        expect(mentionsTotalDuration(blob, 250) && (blob.contains(QStringLiteral("总时长")) || blob.contains(QStringLiteral("专辑时长"))),
               "description-only state: total count/duration stays visible without copyright", traceTexts(texts));
    }

    const QByteArray copyrightOnlyBytes = flacWithComments(rich, {{"TITLE", QStringLiteral("只留版权")}, {"DESCRIPTION", QString()}, {"COMMENT", QString()}});
    Rig copyrightOnly(glyphs, {{"copyright-only.flac", copyrightOnlyBytes}});
    if (copyrightOnly.error.isEmpty() && copyrightOnly.indexed) {
        copyrightOnly.music->current = copyrightOnly.song(QStringLiteral("只留版权"));
        copyrightOnly.music->sameAlbum();
        const auto texts = copyrightOnly.draw("history", 1300);
        const QString blob = blobOf(texts);
        expect(blob.contains(QStringLiteral("暂无专辑简介")), "copyright-only state: genuinely absent description keeps the honest empty state", traceTexts(texts));
        expect(blob.contains(QStringLiteral("版权")) && (blob.contains(QStringLiteral("星河音乐出版集团有限公司")) || blob.contains(QStringLiteral("保留所有权利"))),
               "copyright-only state: actual copyright remains visible even without description", traceTexts(texts));
        expect(mentionsTotalDuration(blob, 250) && displayedTrackCounts(blob).contains(1),
               "copyright-only state: count and duration do not disappear with missing description", traceTexts(texts));
    }

    Rig silent(glyphs, {{"missing.wav", infoWave("Missing Values", "Missing Album", 2000)},
                        {"missing-two.wav", infoWave("Missing Values Two", "Missing Album", 3000)}});
    if (silent.error.isEmpty() && silent.indexed) {
        silent.music->current = silent.song(QStringLiteral("Missing Values"));
        silent.music->sameAlbum();
        const auto texts = silent.draw("history", 1400);
        const QString blob = blobOf(texts);
        expect(blob.contains(QStringLiteral("暂无专辑简介")), "all-text-metadata-missing album keeps honest description empty state", traceTexts(texts));
        expect(mentionsTotalDuration(blob, 5000) && (blob.contains(QStringLiteral("总时长")) || blob.contains(QStringLiteral("专辑时长"))),
               "all-text-metadata-missing album still shows actual total count and duration", traceTexts(texts));
        bool countsOkay = countsAllEqual(blob, 2);
        expect(countsOkay, "metadata-missing album still reports two tracks consistently", traceTexts(texts));
        expect(!blob.contains(QStringLiteral("©")) && !blob.contains(QStringLiteral("℗")) && !blob.contains(QStringLiteral("保留所有权利")),
               "metadata-missing album shows no invented copyright", traceTexts(texts));
        const auto info = blobOf(silent.draw("overview", 1401));
        expect(!info.contains(QStringLiteral("相关信息有点少")) && info.contains(QStringLiteral("文件信息")), "file info of untagged WAV still uses real container properties instead of generic placeholder", info);
        expect(info.contains(QStringLiteral("16")) && info.contains(QStringLiteral("单声道")) && info.contains(QStringLiteral("8")) &&
               QRegularExpression(QStringLiteral("未知")).match(info).hasMatch(),
               "untagged WAV file info presents real PCM depth/mono/rate and marks unavailable text metadata unknown", info);
    }

    Rig note(glyphs, {{"comment-only.wav", localMetadataFixture("comment-only.wav")}});
    if (note.error.isEmpty() && note.indexed) {
        note.music->current = note.song(QStringLiteral("浅湾晨雾"));
        note.music->sameAlbum();
        const auto texts = note.draw("history", 1500);
        const QString blob = blobOf(texts);
        expect(blob.contains(QStringLiteral("这是一段来自内嵌备注的专辑介绍")) && !blob.contains(QStringLiteral("暂无专辑简介")),
               "comment-only album uses its embedded track comment as description fallback; real text is not blank", traceTexts(texts));
        expect(mentionsTotalDuration(blob, 300) && displayedTrackCounts(blob).contains(1), "comment-fallback album keeps true count/duration", traceTexts(texts));
    }
    finish();
}

bool countsAllEqual(const QString &blob, int expected) {
    const auto counts = displayedTrackCounts(blob);
    if (counts.isEmpty()) {
        return false;
    }
    for (int count : counts) {
        if (count != expected) {
            return false;
        }
    }
    return true;
}
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    const QString root = argc > 1 ? QString::fromLocal8Bit(argv[1]) : qEnvironmentVariable("RHINE_LOCAL_METADATA_ROOT");
    QTemporaryDir portable;
    if (root.isEmpty() || !portable.isValid() || !AppStorage::initializePortable(portable.path()).isEmpty()) {
        std::fprintf(stderr, "[local metadata SETUP FAILED] root/resources or isolated storage unavailable\n");
        return 2;
    }
    qputenv("RHINE_LOCAL_METADATA_ROOT", root.toUtf8());
    qInfo().noquote() << "[local metadata] isolated integration regression; resources=" << root << "storage=" << portable.path();
    Glyphs glyphs(root);
    try {
        checkEncodedFormats("embedded real FLAC/MP3/WAV");
        checkAliasesAndInvalid("aliases/invalid");
        checkCacheUpgrade();
        checkRealFormatHud(glyphs);
        checkCompactFileSummary(glyphs);
        checkAggregateAndFourStates(glyphs);
    } catch (const std::exception &error) {
        std::fprintf(stderr, "[local metadata FAIL][harness] uncaught exception: %s\n", error.what());
        ++failed;
    } catch (...) {
        std::fprintf(stderr, "[local metadata FAIL][harness] uncaught non-standard exception\n");
        ++failed;
    }
    std::fprintf(stderr, "[local metadata SUMMARY] passed=%d failed=%d checks=%d\n", passed, failed, passed + failed);
    if (failed == 0) {
        qInfo().noquote() << "Local metadata and album UI checks passed";
        return 0;
    }
    qCritical().noquote() << "Local metadata and album UI checks failed";
    return 1;
}
