#include "AppStorage.h"
#include "Glyphs.h"
#include "Host.h"
#include "MusicData.h"
#include "MusicLibrary.h"
#include "NativeHud.h"
#include "SettingsSchema.h"
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QSet>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
using namespace SettingsSchema;
int passed = 0;
int failed = 0;
void check(bool ok, const QString &name, const QString &detail = {}) {
    if (ok) {
        ++passed;
        std::fprintf(stderr, "PASS: %s\n", name.toUtf8().constData());
    } else {
        ++failed;
        std::fprintf(stderr, "FAIL: %s%s%s\n", name.toUtf8().constData(), detail.isEmpty() ? "" : " | ",
                     detail.toUtf8().constData());
    }
    std::fflush(stderr);
}
QString joined(const QStringList &values) { return QStringLiteral("[") + values.join(QStringLiteral(" | ")) + QStringLiteral("]"); }

struct Texts {
    QVector<QPair<QString, QJsonArray>> all;
    QStringList labels;
};
Texts texts(const NativeHud &hud) {
    Texts result;
    for (const auto &value : hud.commands) {
        const auto command = value.toArray();
        if (command.size() > 5 && command.at(0) == "text") {
            const auto label = command.at(1).toString();
            result.all.append({label, command});
            result.labels.append(label);
        }
    }
    return result;
}
bool anyContaining(const QStringList &labels, const QString &needle) {
    return std::any_of(labels.cbegin(), labels.cend(), [&](const QString &v) { return v.contains(needle, Qt::CaseInsensitive); });
}
bool anyHit(const QJsonArray &hits, const QString &action) {
    return std::any_of(hits.cbegin(), hits.cend(), [&](const QJsonValue &v) { return v.toObject().value("action").toString() == action; });
}
QSet<QString> hitActions(const QJsonArray &hits) {
    QSet<QString> result;
    for (const auto &v : hits) result.insert(v.toObject().value("action").toString());
    return result;
}
QJsonObject hitObject(const QJsonArray &hits, const QString &action) {
    for (const auto &v : hits) if (v.toObject().value("action").toString() == action) return v.toObject();
    return {};
}
QStringList footerLabels(const NativeHud &hud) {
    QStringList result;
    for (const auto &entry : texts(hud).all) {
        const auto &c = entry.second;
        if (c.at(2).toDouble() >= 55. && c.at(2).toDouble() <= 70. && c.at(3).toDouble() >= 800. && c.at(4).toDouble() >= 30.)
            result.append(entry.first);
    }
    return result;
}
QStringList overviewMarkerLabels(const NativeHud &hud) {
    QStringList result;
    for (const auto &label : texts(hud).labels) {
        const auto trimmed = label.trimmed();
        if (trimmed == QStringLiteral("ID") || trimmed == QStringLiteral("·") || trimmed == QStringLiteral("ID·") ||
            trimmed.startsWith(QStringLiteral("ID ·"), Qt::CaseInsensitive) || trimmed.startsWith(QStringLiteral("ID·"), Qt::CaseInsensitive) ||
            trimmed.startsWith(QStringLiteral("ID:"), Qt::CaseInsensitive) || trimmed.startsWith(QStringLiteral("ID："), Qt::CaseInsensitive))
            result.append(label);
    }
    return result;
}
QStringList rawIdCommands(const NativeHud &hud, const QStringList &identifiers) {
    QStringList result;
    for (const auto &entry : texts(hud).all) {
        bool match = anyContaining(QStringList{entry.first}, QStringLiteral("ID ·")) || anyContaining(QStringList{entry.first}, QStringLiteral("ID:"));
        for (const auto &id : identifiers) match = match || (!id.isEmpty() && entry.first.contains(id, Qt::CaseInsensitive));
        if (match) result.append(QString::fromUtf8(QJsonDocument(entry.second).toJson(QJsonDocument::Compact)));
    }
    return result;
}
QJsonArray detailFrame() { return QJsonArray{"detail", QJsonObject{{"mode", "detail"}, {"detail", 1.0}, {"selected", 0}}}; }
void drawDetail(NativeHud &hud, double time, bool glass = false) {
    hud.draw(QJsonObject{{"mode", "detail"}, {"detail", 1.0}, {"selected", 0}, {"glassCase", glass}}, 1920., time);
}

struct SongRig {
    Host host;
    MusicLibrary music;
    Glyphs glyphs;
    NativeHud hud;
    QJsonObject content;
    SongRig(const QString &root)
        : host(root, false), music(&host, {}), glyphs(root), hud(&host, &glyphs, &music, {}) {
        QFile file(QDir(root).filePath("slots.json"));
        if (file.open(QIODevice::ReadOnly)) content = QJsonDocument::fromJson(file.readAll()).object();
        hud.reduced = true;
    }
};

QJsonObject song(const QString &id, const QString &title, const QString &artist, const QString &kind = "song") {
    auto value = MusicData::item(kind, id, title, artist);
    value["album"] = QStringLiteral("测试专辑");
    value["albumID"] = QStringLiteral("song-id-album");
    value["duration"] = 245000;
    return value;
}
QJsonObject archiveFrame() { return QJsonObject{{"mode", "archive"}, {"detail", 1.0}, {"selected", 0}}; }
void drawArchive(NativeHud &hud, double time) { hud.draw(archiveFrame(), 1920., time); }

void checkSchema() {
    const auto *d = SettingsSchema::find("song-id");
    check(d != nullptr, "schema exposes song-id");
    if (!d) return;
    check(d->id == "song-id" && d->binding.kind == BindingKind::Preference && d->binding.preferenceKey == "song-id" &&
              d->binding.actionPrefix == "setting:song-id:",
          "song-id uses the shared Preferences binding and unified setting action prefix");
    check(d->section == SettingsSchema::SectionId::Preferences && d->titleEn == "SONG ID" && d->titleZh == QStringLiteral("歌曲 ID"),
          "song-id is in Preferences with its bilingual product title");
    check(d->storage == StorageType::OnOff && d->defaultValue == "off", "song-id uses OnOff boolean storage and defaults to off");
    QStringList values;
    for (const auto &choice : d->choices) values.append(choice.value);
    std::sort(values.begin(), values.end());
    check(!d->choices.isEmpty() && values == QStringList({"off", "on"}), "song-id choices accept only off and on", joined(values));
    check(d->kind == SettingKind::Choice || d->kind == SettingKind::Switch, "song-id uses an existing settings control kind");
    check(d->description.contains(QStringLiteral("歌曲")) && d->description.contains(QStringLiteral("默认")) &&
              (d->description.contains(QStringLiteral("无需重启")) || d->description.contains(QStringLiteral("立即"))),
          "song-id describes its song-display scope, default and immediate effect", d->description);
    SettingsContext context;
    check(SettingsSchema::visible(*d, context) && SettingsSchema::enabled(*d, context), "song-id is visible and enabled without a desktop-only restriction");
    check(SettingsSchema::resolvedDefault(*d, context) == "off", "resolved default is off");
    const SettingsValue value = SettingsSchema::read(*d, context);
    check(value.valid && value.canonical == "off" && !value.boolean,
          "a profile without a stored song-id reads the valid boolean off default", value.raw);
    check(SettingsSchema::normalize(*d, context, "") == "off" && SettingsSchema::normalize(*d, context, "on") == "on" &&
              SettingsSchema::normalize(*d, context, "off") == "off" && SettingsSchema::normalize(*d, context, "banana") == "off",
          "normalization accepts explicit on, maps off/empty/unknown away from on");
    check(Host::isPreferenceKey("song-id") && !Host::isPreferenceKey("song-id-mobile") && !Host::isPreferenceKey("song_id"),
          "Host preference whitelist accepts exactly song-id");
}

void checkPersistenceAndImmediate(const QString &root) {
    {
        SongRig rig(root);
        rig.music.current = song("sid-persist", QStringLiteral("持久化的星光"), QStringLiteral("测试歌手"));
        drawArchive(rig.hud, 100.);
        check(!anyContaining(texts(rig.hud).labels, "sid-persist") && !anyContaining(texts(rig.hud).labels, "SONG ID"),
              "old profile defaults to hidden archive on its first frame", joined(texts(rig.hud).labels));
        rig.hud.action("setting:song-id:on");
        check(rig.host.preference("song-id") == "on", "setting:song-id:on persists canonical on", rig.host.preference("song-id"));
        drawArchive(rig.hud, 100.1);
        check(anyContaining(texts(rig.hud).labels, "SONG ID: sid-persist / 测试歌手"),
              "enabling immediately restores the complete archive caption", joined(texts(rig.hud).labels));
        rig.hud.action("setting:song-id:off");
        check(rig.host.preference("song-id") == "off", "setting:song-id:off persists canonical off", rig.host.preference("song-id"));
        drawArchive(rig.hud, 100.2);
        const auto offLabels = texts(rig.hud).labels;
        check(!anyContaining(offLabels, "sid-persist") && !anyContaining(offLabels, "SONG ID") && anyContaining(offLabels, "测试歌手"),
              "disabling immediately hides the ID while keeping the artist", joined(offLabels));
    }
    {
        SongRig rig(root);
        const auto *d = SettingsSchema::find("song-id");
        const auto explicitOff = d ? SettingsSchema::read(*d, SettingsContext{&rig.host}) : SettingsValue{};
        check(rig.host.preference("song-id") == "off" && d && explicitOff.valid && explicitOff.canonical == "off" && !explicitOff.boolean,
              "a new Host restores explicit off as a valid false boolean", rig.host.preference("song-id"));
        rig.music.current = song("sid-off-reopen", QStringLiteral("重启关闭"), QStringLiteral("测试歌手"));
        drawArchive(rig.hud, 101.);
        check(!anyContaining(texts(rig.hud).labels, "sid-off-reopen") && !anyContaining(texts(rig.hud).labels, "SONG ID"),
              "reopened off profile stays hidden on the first frame");
        rig.hud.action("setting:song-id:on");
        check(rig.host.preference("song-id") == "on", "the real settings action enables the reopened profile", rig.host.preference("song-id"));
    }
    {
        SongRig rig(root);
        const auto *d = SettingsSchema::find("song-id");
        const auto savedOn = d ? SettingsSchema::read(*d, SettingsContext{&rig.host}) : SettingsValue{};
        check(rig.host.preference("song-id") == "on" && d && savedOn.valid && savedOn.canonical == "on" && savedOn.boolean,
              "a new Host restores explicit on as a valid true boolean", rig.host.preference("song-id"));
        rig.music.current = song("sid-on-reopen", QStringLiteral("重启开启"), QStringLiteral("测试歌手"));
        drawArchive(rig.hud, 102.);
        check(anyContaining(texts(rig.hud).labels, "SONG ID: sid-on-reopen / 测试歌手"),
              "reopened on profile shows its ID on the first frame without flashing the default");
        rig.host.setPreference("song-id", "banana");
        drawArchive(rig.hud, 102.1);
        const auto unknownValue = d ? SettingsSchema::read(*d, SettingsContext{&rig.host}) : SettingsValue{};
        check(d && unknownValue.valid && unknownValue.canonical == "off" && !unknownValue.boolean &&
                  !anyContaining(texts(rig.hud).labels, "sid-on-reopen") && !anyContaining(texts(rig.hud).labels, "SONG ID"),
              "an unknown stored value is read as off and never treated as on", rig.host.preference("song-id"));
        rig.host.setPreference("song-id", "off");
        drawArchive(rig.hud, 102.2);
    }
}

void checkArchive(const QString &root) {
    SongRig rig(root);
    rig.hud.action("setting:song-id:off");
    check(rig.host.preference("song-id") == "off", "archive fixture starts from explicit off");
    const QStringList kinds{"song", "album", "playlist", "artist"};
    for (const auto &kind : kinds) {
        const QString id = QStringLiteral("hidden-%1-817").arg(kind);
        const QString artist = QStringLiteral("独特歌手") + kind;
        const QString title = QStringLiteral("普通标题") + kind;
        rig.music.current = song(id, title, artist, kind);
        drawArchive(rig.hud, 110.);
        const auto hidden = texts(rig.hud);
        const bool fragmented = std::any_of(hidden.labels.cbegin(), hidden.labels.cend(), [](const QString &v) {
            const auto t = v.trimmed();
            return (t.size() > 1 && t.endsWith('/')) || t.contains(" ID:") || t.contains(" ID：") || t.contains("ID ·");
        });
        check(!anyContaining(hidden.labels, id) && !fragmented, QStringLiteral("off hides ID, caption and fragments for kind %1").arg(kind), joined(hidden.labels));
        check(hidden.labels.contains(title) && hidden.labels.contains(artist), QStringLiteral("off still draws title and complete short artist for kind %1").arg(kind), joined(hidden.labels));
        check(!hidden.labels.contains("") && anyHit(rig.hud.hits, "open") && anyHit(rig.hud.hits, "open"), QStringLiteral("off keeps open action and emits no empty text for kind %1").arg(kind));
    }
    rig.music.current = song("sid-empty-artist", QStringLiteral("无人署名"), "");
    drawArchive(rig.hud, 111.);
    const auto emptyLabels = texts(rig.hud).labels;
    check(!anyContaining(emptyLabels, "sid-empty-artist") && !emptyLabels.contains("") &&
              std::none_of(emptyLabels.cbegin(), emptyLabels.cend(), [](const QString &v) { const auto t = v.trimmed(); return (t.size() > 1 && t.endsWith('/')) || t.contains(" ID:"); }),
          "off with empty artist emits neither empty text nor slash/ID residue", joined(emptyLabels));
    drawArchive(rig.hud, 111.1);
    check(!anyContaining(texts(rig.hud).labels, "sid-empty-artist"), "empty artist stays hidden on subsequent frames");

    rig.hud.action("setting:song-id:on");
    check(rig.host.preference("song-id") == "on", "archive on fixture persisted");
    for (const auto &kind : kinds) {
        const QString id = QStringLiteral("hidden-%1-817").arg(kind);
        const QString artist = QStringLiteral("独特歌手") + kind;
        rig.music.current = song(id, QStringLiteral("普通标题") + kind, artist, kind);
        drawArchive(rig.hud, 112.);
        const auto shown = texts(rig.hud).labels;
        const auto caption = kind.toUpper() + " ID: " + id + " / " + artist;
        check(shown.contains(caption) && shown.contains(kind.toUpper()) && anyHit(rig.hud.hits, "open"),
              QStringLiteral("on restores the original caption, right-side kind and open action for %1").arg(kind), joined(shown));
    }
    rig.music.current = song("sid-empty-on", QStringLiteral("无人署名开启"), "");
    drawArchive(rig.hud, 113.);
    const auto onEmpty = texts(rig.hud).labels;
    check(anyContaining(onEmpty, "SONG ID: sid-empty-on") && !onEmpty.contains(""), "on with empty artist still displays the ID and emits no empty command", joined(onEmpty));

    rig.hud.reduced = false;
    rig.music.current = song("sid-long", QStringLiteral("普通标题"), QString::fromUtf8("很长的歌手名字").repeated(24));
    bool sawUseful = false;
    QStringList samples;
    for (double t = 120.; t <= 128.01; t += .35) {
        drawArchive(rig.hud, t);
        const auto labels = texts(rig.hud).labels;
        for (const auto &label : labels) {
            if (label.contains(QString::fromUtf8("很长的歌手名字")) || label.contains(QStringLiteral("…")) || label.contains("...")) {
                sawUseful = true;
                if (samples.size() < 3) samples.append(label);
            }
        }
    }
    rig.hud.reduced = true;
    rig.hud.action("setting:song-id:off");
    drawArchive(rig.hud, 128.2);
    check(sawUseful && !anyContaining(texts(rig.hud).labels, "sid-long") && !anyContaining(texts(rig.hud).labels, "SONG ID"),
          "long artist remains discoverable through rolling/adaptive output when on and hides ID when switched off", joined(samples));
}

void checkDetail(const QString &root) {
    SongRig rig(root);
    rig.hud.action("setting:song-id:off");
    const QString hexId = "0xAbCd2401";
    rig.music.current = song(hexId, QStringLiteral("档案歌曲"), QStringLiteral("档案歌手"));
    drawDetail(rig.hud, 200.);
    drawDetail(rig.hud, 200.1);
    const auto hiddenOffDetail = texts(rig.hud);
    QStringList rawIdCommands;
    for (const auto &entry : hiddenOffDetail.all) {
        if (entry.first.contains("0XABCD2401", Qt::CaseInsensitive) || entry.first.contains(hexId, Qt::CaseInsensitive))
            rawIdCommands.append(QString::fromUtf8(QJsonDocument(entry.second).toJson(QJsonDocument::Compact)));
    }
    const auto hiddenOverviewMarkers = overviewMarkerLabels(rig.hud);
    check(footerLabels(rig.hud).isEmpty() && rawIdCommands.isEmpty() && hiddenOverviewMarkers.isEmpty() && !rig.hud.animating(200.2),
          "detail off draws neither the overview ID nor footer decode noise, including transparent text commands, and is not animating on stable hidden frames",
          joined(footerLabels(rig.hud)) + QStringLiteral(" overviewMarkers=") + joined(hiddenOverviewMarkers) +
              QStringLiteral(" animating=") + (rig.hud.animating(200.2) ? "true" : "false") +
              QStringLiteral(" rawIdCommands=") + joined(rawIdCommands) + QStringLiteral(" texts=") + joined(hiddenOffDetail.labels));
    check(rig.hud.animating(0.) == false, "hidden detail does not report a stale reveal animation");

    rig.hud.reduced = false;
    drawDetail(rig.hud, 300., true);
    auto first = footerLabels(rig.hud);
    const bool firstWasHidden = first.isEmpty();
    check(firstWasHidden, "detail remains hidden before enabling animation on a non-reduced HUD", joined(first));
    rig.host.setPreference("song-id", "on");
    drawDetail(rig.hud, 310.);
    first = footerLabels(rig.hud);
    check(first.size() == 1 && first.first().size() == 10 && first.first() != "0XABCD2401" &&
              texts(rig.hud).labels.contains(QStringLiteral("ID · ") + hexId),
          "enabling shows the original overview ID immediately while the footer starts a fresh ten-grapheme reveal",
          joined(first) + QStringLiteral(" overview=") + (texts(rig.hud).labels.contains(QStringLiteral("ID · ") + hexId) ? "present" : "absent"));
    check(rig.hud.animating(310.01), "an enabled first ID reveal marks the HUD as animating");
    drawDetail(rig.hud, 310.15);
    const auto partial = footerLabels(rig.hud);
    check(partial.size() == 1 && partial.first() != first.first() && partial.first() != "0XABCD2401" && partial.first().startsWith("0X"),
          "normal ID reveal advances through mixed decoding glyphs", joined(partial));
    drawDetail(rig.hud, 312.);
    check(footerLabels(rig.hud) == QStringList{"0XABCD2401"} && !rig.hud.animating(312.01),
          "the enabled reveal settles on the existing uppercased ten-grapheme hex ID and releases animation");
    rig.hud.reduced = true;
    rig.music.current = song(QStringLiteral("abcde0123🎵-song"), QStringLiteral("特殊字素"), QStringLiteral("档案歌手"));
    drawDetail(rig.hud, 313.);
    check(footerLabels(rig.hud) == QStringList{QStringLiteral("abcde0123🎵")}, "reduced motion shows the first ten original graphemes without changing case or data", joined(footerLabels(rig.hud)));
    check(rig.music.current.value("id").toString() == QStringLiteral("abcde0123🎵-song"), "display normalization never mutates the real song ID");

    rig.music.current = song("0xabcdef02", QStringLiteral("中途关闭"), QStringLiteral("档案歌手"));
    rig.hud.reduced = false;
    drawDetail(rig.hud, 400.);
    const auto freshFirst = footerLabels(rig.hud);
    drawDetail(rig.hud, 400.15);
    const auto freshMid = footerLabels(rig.hud);
    check(freshFirst.size() == 1 && freshMid.size() == 1 && freshFirst != freshMid && freshMid != QStringList{"0XABCDEF02"},
          "a new track starts a visibly changing decode before any mid-reveal switch", joined(freshFirst) + " -> " + joined(freshMid));
    rig.hud.action("setting:song-id:off");
    check(rig.host.preference("song-id") == "off", "the real action turns detail off during decoding");
    drawDetail(rig.hud, 400.16);
    check(footerLabels(rig.hud).isEmpty() && !rig.hud.animating(400.17),
          "turning the setting off mid-reveal removes all glyphs and releases animating immediately", joined(footerLabels(rig.hud)));
    drawDetail(rig.hud, 401.);
    check(footerLabels(rig.hud).isEmpty() && !rig.hud.animating(401.01), "no old or resumed ID is drawn on later hidden frames");
    rig.hud.action("setting:song-id:on");
    drawDetail(rig.hud, 420.);
    const auto restarted = footerLabels(rig.hud);
    check(restarted.size() == 1 && restarted.first().size() == 10 && restarted.first() != "0XABCDEF02" && rig.hud.animating(420.01),
          "re-enabling mid-reveal starts a fresh decode rather than restoring stale progress", joined(restarted));
    drawDetail(rig.hud, 420.15);
    const auto restartedMid = footerLabels(rig.hud);
    check(!restartedMid.isEmpty() && restartedMid != restarted && restartedMid.first() != "0XABCDEF02" && restartedMid.first().startsWith("0X"),
          "the restarted decode visibly advances through mixed glyphs", joined(restarted) + " -> " + joined(restartedMid));
    drawDetail(rig.hud, 422.1);
    check(footerLabels(rig.hud) == QStringList{"0XABCDEF02"} && !rig.hud.animating(422.11),
          "the restarted decode completes normally", joined(footerLabels(rig.hud)));
    rig.hud.action("setting:song-id:off");
}

QJsonArray overviewTextCommand(const NativeHud &hud, const QString &label) {
    for (const auto &entry : texts(hud).all) if (entry.first == label) return entry.second;
    return {};
}
QString commandJson(const QJsonArray &command) {
    return QString::fromUtf8(QJsonDocument(command).toJson(QJsonDocument::Compact));
}
void checkDetailGlass(const QString &root) {
    SongRig rig(root);
    rig.hud.reduced = true;
    const QString hexId = QStringLiteral("0xAbCd2401");
    const QString finalId = QStringLiteral("0XABCD2401");
    const auto song = [](const QString &id) {
        return QJsonObject{{"provider", "siren"}, {"kind", "song"}, {"id", id}, {"title", QStringLiteral("玻璃概览测试")},
                           {"artist", QStringLiteral("档案歌手")}, {"album", QStringLiteral("测试专辑")}, {"duration", 245}};
    };
    rig.music.current = song(hexId);
    drawDetail(rig.hud, 200.);
    drawDetail(rig.hud, 200.1);
    rig.hud.themeMode = "dark";
    rig.hud.dark = true;
    rig.hud.glassBackend = NativeHud::GlassBackend::Frosted;
    drawDetail(rig.hud, 209., true);
    drawDetail(rig.hud, 209.1, true);
    const auto glassOff = texts(rig.hud);
    const auto hiddenRaw = rawIdCommands(rig.hud, {hexId, QStringLiteral("AbCd2401"), finalId});
    const auto hiddenMarkers = overviewMarkerLabels(rig.hud);
    const auto state = rig.hud.state();
    check(state.value("dark").toBool() && state.value("glassPage").toBool() && footerLabels(rig.hud).isEmpty() && hiddenRaw.isEmpty() && hiddenMarkers.isEmpty() && !rig.hud.animating(209.2),
          "real Frosted glass dark detail with frame glassCase=true: off hides both the original overview ID label and footer decode, including transparent or pseudo commands",
          QStringLiteral("dark=") + (state.value("dark").toBool() ? "true" : "false") + " glassPage=" + (state.value("glassPage").toBool() ? "true" : "false") +
              " markers=" + joined(hiddenMarkers) +
              " footer=" + joined(footerLabels(rig.hud)) + " rawIdCommands=" + joined(hiddenRaw) + " texts=" + joined(glassOff.labels));
    rig.hud.reduced = false;
    rig.hud.action("setting:song-id:on");
    drawDetail(rig.hud, 300., true);
    const auto first = footerLabels(rig.hud);
    const auto firstOverview = overviewTextCommand(rig.hud, QStringLiteral("ID · ") + hexId);
    const auto firstColors = firstOverview.isEmpty() ? QJsonArray{} : firstOverview.at(7).toArray();
    const double firstAlpha = firstColors.size() > 3 ? firstColors.at(3).toDouble() : -1.;
    check(first.size() == 1 && first.first().size() == 10 && first.first() != finalId && !firstOverview.isEmpty() &&
              firstAlpha > .3 && firstAlpha < .9 && rig.hud.animating(300.01),
          "glass on immediately restores the original overview ID in the themed translucent ink while starting a ten-grapheme footer reveal",
          "footer=" + joined(first) + " overview=" + commandJson(firstOverview) + " alpha=" + QString::number(firstAlpha) +
              " labels=" + joined(texts(rig.hud).labels));
    drawDetail(rig.hud, 300.15, true);
    const auto mid = footerLabels(rig.hud);
    const auto midOverview = overviewTextCommand(rig.hud, QStringLiteral("ID · ") + hexId);
    check(!mid.isEmpty() && mid.first() != finalId && mid != first && mid.first().startsWith("0X") && midOverview == firstOverview,
          "glass footer decode advances while the overview keeps the same visible original ID command", joined(first) + " -> " + joined(mid) + " overview=" + commandJson(midOverview));
    drawDetail(rig.hud, 302.1, true);
    const auto done = footerLabels(rig.hud);
    const auto doneOverview = overviewTextCommand(rig.hud, QStringLiteral("ID · ") + hexId);
    check(done == QStringList{finalId} && doneOverview == firstOverview && !rig.hud.animating(302.11),
          "glass reveal completes at the original uppercase footer ID with its overview unchanged and animation released",
          "footer=" + joined(done) + " overview=" + commandJson(doneOverview));
    rig.hud.action("setting:song-id:off");
    drawDetail(rig.hud, 312.1, true);
    const auto toggledOffRaw = rawIdCommands(rig.hud, {hexId, QStringLiteral("AbCd2401"), finalId});
    const auto toggledOffMarkers = overviewMarkerLabels(rig.hud);
    check(footerLabels(rig.hud).isEmpty() && toggledOffRaw.isEmpty() && toggledOffMarkers.isEmpty() && !rig.hud.animating(312.2),
          "glass mid-session off removes both markers immediately without leaving ID punctuation or a transparent text command",
          "footer=" + joined(footerLabels(rig.hud)) + " markers=" + joined(toggledOffMarkers) + " rawIdCommands=" + joined(toggledOffRaw));
    rig.hud.action("setting:song-id:on");
    drawDetail(rig.hud, 320., true);
    const auto restarted = footerLabels(rig.hud);
    const auto restartedOverview = overviewTextCommand(rig.hud, QStringLiteral("ID · ") + hexId);
    check(restarted.size() == 1 && restarted.first().size() == 10 && restarted.first() != finalId && restartedOverview == firstOverview && rig.hud.animating(320.01),
          "glass re-enable restores the original overview at once and starts a fresh reduced-length reveal",
          "footer=" + joined(restarted) + " overview=" + commandJson(restartedOverview));
    drawDetail(rig.hud, 322.1, true);
    check(footerLabels(rig.hud) == QStringList{finalId} && overviewTextCommand(rig.hud, QStringLiteral("ID · ") + hexId) == firstOverview && !rig.hud.animating(322.11),
          "glass second reveal completes with original ID content and no stale animation", joined(footerLabels(rig.hud)));
    rig.hud.action("setting:song-id:off");
}

struct Capture {
    Texts texts;
    QJsonArray hits;
};
Capture capture(const NativeHud &hud) { return {texts(hud), hud.hits}; }
QJsonArray findText(const Texts &all, const QString &label) {
    for (const auto &entry : all.all) if (entry.first == label) return entry.second;
    return {};
}
QJsonArray findPrefix(const Texts &all, const QString &prefix) {
    for (const auto &entry : all.all) if (entry.first.startsWith(prefix)) return entry.second;
    return {};
}
struct Box {
    double left = 0, top = 0, right = 0, bottom = 0;
};
Box textBox(const QJsonArray &c, Glyphs &glyphs) {
    const double x = c.at(2).toDouble(), y = c.at(3).toDouble(), size = c.at(4).toDouble();
    return {x, y, x + glyphs.width(c.at(1).toString(), size, c.at(5).toString()), y + size};
}
bool overlaps(const Box &a, const Box &b) {
    constexpr double tolerance = .05;
    return a.left < b.right - tolerance && b.left < a.right - tolerance && a.top < b.bottom - tolerance && b.top < a.bottom - tolerance;
}
Box hitBox(const QJsonObject &h) {
    return {h.value("x").toDouble(), h.value("y").toDouble(), h.value("x").toDouble() + h.value("width").toDouble(),
            h.value("y").toDouble() + h.value("height").toDouble()};
}
QString boxText(const Box &b) {
    return QStringLiteral("x=%1..%2 y=%3..%4").arg(b.left, 0, 'f', 2).arg(b.right, 0, 'f', 2).arg(b.top, 0, 'f', 2).arg(b.bottom, 0, 'f', 2);
}

struct CompactDiagnostics {
    Capture off;
    Capture on;
};
CompactDiagnostics runCompact(const QString &root, bool glass, const QString &tag, const QString &title,
                              const QString &artist, const QString &id, bool darkRhine = false) {
    SongRig rig(root);
    auto track = song(id, title, artist);
    rig.music.current = track;
    rig.music.player.current = track;
    rig.hud.action("setting:song-id:off");
    constexpr double stageWidth = 393. * 1080. / 852.;
    auto draw = [&](double t) { rig.hud.draw(QJsonObject{{"mode", "detail"}, {"detail", 1.0}, {"selected", 0}, {"glassCase", glass}}, stageWidth, t); };
    draw(500.);
    draw(500.1);
    double baseTime = 500.2;
    if (glass || darkRhine) {
        rig.hud.themeMode = "dark";
        rig.hud.dark = true;
        if (glass) rig.hud.glassBackend = NativeHud::GlassBackend::Apple;
        draw(509.);
        draw(509.1);
        baseTime = 509.2;
    }
    const auto off = capture(rig.hud);
    check(rig.hud.state().value("compactLayout").toBool() && std::abs(rig.glyphs.textScale() - 1.) < .001,
          tag + ": uses the real compact layout at its actual applied glyph scale", QString::number(rig.glyphs.textScale()));
    check(!anyContaining(off.texts.labels, id) && !anyContaining(off.texts.labels, "SONG ID") &&
              !anyContaining(off.texts.labels, QStringLiteral("歌曲 ID")), tag + ": off draws no song ID or dedicated ID label", joined(off.texts.labels));
    check(off.texts.labels.contains(artist) && anyHit(off.hits, "player:toggle") && anyHit(off.hits, "player:prev") &&
              anyHit(off.hits, "player:next") && anyHit(off.hits, "back"),
          tag + ": off keeps artist and ordinary playback controls", joined(off.texts.labels));
    {
        const QStringList titleLines = rig.glyphs.wrap(title, 310, 30, "demibold");
        const bool titleShown = !titleLines.isEmpty() &&
                                std::all_of(titleLines.cbegin(), titleLines.cend(), [&](const QString &line) {
                                    return off.texts.labels.contains(line);
                                });
        check(titleShown && off.texts.labels.contains(QStringLiteral("歌词")) &&
                  off.texts.labels.contains(QStringLiteral("队列")),
              tag + ": compact song page keeps title and lyrics/queue controls", joined(titleLines) + QStringLiteral(" in ") + joined(off.texts.labels));
        if (!glass) check(off.texts.labels.contains(QStringLiteral("测试专辑")) && off.texts.labels.contains(QStringLiteral("已暂停")),
                          "compact ordinary off keeps album and paused metadata", joined(off.texts.labels));
    }
    rig.hud.action("setting:song-id:on");
    draw(501.);
    const auto on = capture(rig.hud);
    const QString expected = "SONG ID: " + id;
    const auto idCommand = findText(on.texts, expected);
    check(rig.host.preference("song-id") == "on" && !idCommand.isEmpty(),
          tag + ": on draws the dedicated plain-text SONG ID label with the real ID", joined(on.texts.labels));
    check(hitActions(on.hits) == hitActions(off.hits), tag + ": on adds no hit route and keeps all off hit actions");
    check(on.texts.labels.contains(artist) && anyHit(on.hits, "player:toggle") && anyHit(on.hits, "player:prev") &&
              anyHit(on.hits, "player:next") && anyHit(on.hits, "back"),
          tag + ": on retains artist, transport and back controls", joined(on.texts.labels));
    if (!idCommand.isEmpty()) {
        const auto titleCommand = findText(on.texts, rig.glyphs.wrap(title, 310, 30, "demibold").value(0));
        const auto artistCommand = findText(on.texts, artist);
        const double idSize = idCommand.at(4).toDouble();
        const double idTop = idCommand.at(3).toDouble();
        check(!titleCommand.isEmpty() && !artistCommand.isEmpty() && titleCommand.at(4).toDouble() > idSize && artistCommand.at(4).toDouble() >= idSize &&
                  idSize >= 7. && idSize < 30.,
              tag + ": ID is a restrained readable style below the title, not louder than the artist or body text", QString::number(idSize));
        const Box idRect = textBox(idCommand, rig.glyphs);
        check(idRect.left >= -.05 && idRect.right <= stageWidth + .05 && idRect.top >= 0. && idRect.bottom <= 1080.,
              tag + ": on ID fits fully inside the compact stage", boxText(idRect));
        QStringList collisions;
        for (const auto &entry : on.texts.all) {
            if (entry.second == idCommand) continue;
            const Box other = textBox(entry.second, rig.glyphs);
            if (overlaps(idRect, other)) collisions.append(entry.first);
        }
        check(collisions.isEmpty(), tag + ": on ID does not overlap title, artist, metadata, times or any other text", joined(collisions));
        QStringList hitCollisions;
        for (const auto &v : on.hits) {
            const auto h = v.toObject();
            if (overlaps(idRect, hitBox(h))) hitCollisions.append(h.value("action").toString());
        }
        check(hitCollisions.isEmpty(), tag + ": on ID does not intrude on transport, favorite, back or other hit targets", joined(hitCollisions));
        const auto oldId = rig.music.current.value("id").toString();
        check(oldId == id && on.texts.labels.filter("SONG ID").size() == 1, tag + ": exactly one dedicated ID is shown without changing the song data");
    }
    {
        const QString longId = "id-" + QString("0123456789ABCDEF").repeated(6);
        rig.music.current = song(longId, title, artist);
        rig.music.player.current = rig.music.current;
        draw(502.);
        const auto longCommand = findPrefix(texts(rig.hud), "SONG ID:");
        const QString longShown = longCommand.size() > 1 ? longCommand.at(1).toString() : QString();
        const bool ellipsis = longShown.contains(QStringLiteral("…")) || longShown.contains("...");
        check(!longCommand.isEmpty() && ellipsis && longShown != "SONG ID: " + longId && longCommand.size() > 5,
              tag + ": an overlong ID is visibly ellipsized instead of overflowing", longShown);
        if (longCommand.size() > 5) {
            const Box box = textBox(longCommand, rig.glyphs);
            check(box.left >= -.05 && box.right <= stageWidth + .05 && box.top >= 0. && box.bottom <= 1080.,
                  tag + ": ellipsized ID stays within stage bounds", boxText(box));
        }
        rig.music.current = track;
        rig.music.player.current = track;
    }
    rig.hud.action("setting:song-id:off");
    draw(503.);
    const auto restored = capture(rig.hud);
    check(rig.host.preference("song-id") == "off" && restored.texts.all == off.texts.all && restored.hits == off.hits,
          tag + ": on->off restores exactly the off text commands, positions, styles and hit geometry");
    return {off, on};
}

} // namespace

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    if (app.arguments().size() < 2) return 2;
    const QString root = app.arguments().at(1);
    QTemporaryDir storage;
    if (!storage.isValid() || !AppStorage::initializePortable(storage.path()).isEmpty()) return 2;
    checkSchema();
    checkPersistenceAndImmediate(root);
    checkArchive(root);
    checkDetail(root);
    checkDetailGlass(root);
    const QString title = QStringLiteral("紧凑页的星光");
    const QString artist = QStringLiteral("紧凑歌手");
    const QString ordinaryShort = "compact ordinary";
    const QString glassShort = "compact glass";
    const auto ordinary = runCompact(root, false, ordinaryShort, title, artist, "sid-compact-7");
    const auto darkRhine = runCompact(root, false, "compact dark Rhine control", title, artist, "sid-compact-7", true);
    const auto glass = runCompact(root, true, glassShort, title, artist, "sid-glass-7");
    check(ordinary.off.texts.all != glass.off.texts.all && darkRhine.off.texts.all != glass.off.texts.all && darkRhine.on.texts.all != glass.on.texts.all,
          "compact glass is distinct from both light Rhine and the dark Rhine control with the same themeMode/dark fields, proving frame glassCase=true selects the real Glass theme");
    const QString longTitle = QStringLiteral("漫长星光穿过安静长街照亮每个归途行人");
    const auto ordinaryLong = runCompact(root, false, "compact ordinary long title", longTitle, artist, "song-ScaleID-17");
    const auto glassLong = runCompact(root, true, "compact glass long title", longTitle, artist, "song-GlassID-17");
    check(ordinaryLong.off.texts.all != glassLong.off.texts.all, "long-title compact glass uses its real distinct layout rather than the ordinary fallback");
    std::fprintf(stderr, "Song ID visibility checks: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
