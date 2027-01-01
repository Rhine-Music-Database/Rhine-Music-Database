#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkRequest>

namespace AppleMusic::PlaylistOut {
inline constexpr int MaxBytes = 10'000'000;
struct Playlist {
    QString id;
    QString name;
    QString platform;
    QJsonArray tracks;
    int declared = 0;
    bool truncated = false;
};
QNetworkRequest request(const QString &text, QString &error, QString version = {}, QString endpoint = {});
Playlist parse(const QByteArray &bytes, int status, int retryAfter, QString &error);
}
