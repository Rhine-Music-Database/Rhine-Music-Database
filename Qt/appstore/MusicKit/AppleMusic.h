#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QVariantMap>
#include <functional>

namespace AppleMusic {
QJsonObject descriptor();
void request(const QString &operation, const QJsonArray &arguments, std::function<void(QJsonObject)> reply);
void observe(std::function<void()> notify);
QVariantMap state();
void setUpcoming(const QString &id, const QString &libraryId = {});
void control(const QString &action, double value);
bool authorized();
void reset();
}
