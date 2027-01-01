#pragma once
#include "AppleSource.h"
#include <QJsonArray>
#include <QObject>
#include <functional>

namespace AppleMusic::Mutation {
using Reply = std::function<void(QJsonObject)>;
using Send = std::function<void(QString, QJsonArray, Reply)>;

// SDK 只执行明确的一次操作。确认收藏只重读状态，不能重放已受理的写入。
void run(QObject *context, SourceMode source, const QJsonArray &args, Send send, Reply reply);
}
