#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QVariantMap>
#include <functional>

namespace AppleMusic {
QJsonObject descriptor();
void request(const QString &operation, const QJsonArray &arguments, std::function<void(QJsonObject)> reply);
void observe(std::function<void()> notify, std::function<void()> subscription = {});
QVariantMap state();
void setQueue(const QJsonArray &tracks, const QString &mode);
void setEncodedQueue(const QByteArray &tracks, const QString &mode);
void control(const QString &action, double value);
bool authorized();
void reset();
}
