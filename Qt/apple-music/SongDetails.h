#pragma once
#include <QJsonArray>
#include <QJsonObject>

namespace AppleMusic::Song {
QString wiki(const QJsonArray &blocks, const QString &source);
QJsonObject comments(const QJsonObject &page, bool replies, const QString &previous);
}
