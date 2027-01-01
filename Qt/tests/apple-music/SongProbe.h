#pragma once
#include "Probe.h"
#include "../../apple-music/Lyrics.h"
#include "../../apple-music/Recording.h"

namespace AppleProbe {
inline QStringList recordings(const QJsonObject &track, const QJsonArray &songs) {
    AppleMusic::Song::RecordingMatches matches;
    matches.append(track, songs);
    return matches.ids();
}

inline bool captureSong(const QString &root, const QString &fixture, const QString &edition) {
    using namespace AppleMusic::Song;
    if (root.isEmpty()) {
        return true;
    }
    QFile input(fixture);
    if (!input.open(QIODevice::ReadOnly)) {
        return false;
    }
    const auto data = QJsonDocument::fromJson(input.readAll()).object();
    const auto text = data["lrc"].toString();
    const auto translation = data["translation"].toString();
    const auto xml = data["ttml"].toString().toUtf8();
    const auto source = data["recording"].toObject();
    const auto candidates = data["candidates"].toArray();
    QJsonArray matches;
    for (const auto &row : candidates) {
        matches.append(!recordings(source, {row}).isEmpty());
    }
    const auto lines = [&] { return lrc(text, "netease", {}, translation); };
    QJsonObject result{{"matches", matches}, {"lrc", lines()}, {"ttml", ttml(xml, "9001")}};
    const auto bytes = QJsonDocument(result).toJson();
    QFile file(root + "/" + edition + ".song.json");
    if (!(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush())) {
        return false;
    }
    if (!(measure(edition + ".lrc", 20, [&] { return lines()["timing"] == "line"; }))) {
        return false;
    }
    if (!(measure(edition + ".ttml", 20, [&] { return ttml(xml, "9001")["timing"] == "word"; }))) {
        return false;
    }
    return measure(edition + ".match", 5,
                   [&] { return recordings(source, {candidates.first()}) == QStringList{"1"}; });
}
}
