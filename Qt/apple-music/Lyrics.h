#pragma once
#include <QJsonObject>

namespace AppleMusic::Song {
QJsonObject ttml(const QByteArray &bytes, const QString &catalogId);
QJsonObject lrc(const QString &synced, const QString &source, const QString &plain = {},
                const QString &translated = {});
}
