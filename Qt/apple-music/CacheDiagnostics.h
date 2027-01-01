#pragma once
#include <QJsonObject>

namespace AppleMusic {
// 仅在导出报告或绘制设置页时计算命中率。录制前的缓存命中不计入本次诊断。
inline QJsonObject cacheReport(const QJsonObject &current, const QJsonObject &baseline = {}) {
    QJsonObject result;
    for (const auto *group : {"lyrics", "metadata", "playlists"}) {
        const auto before = baseline.value(group).toObject();
        const auto now = current.value(group).toObject();
        QJsonObject values;
        for (const auto *key : {"memoryHits", "diskHits", "misses", "bypasses"}) {
            const auto n = now.value(key).toInteger();
            const auto b = before.value(key).toInteger();
            values[key] = n >= b ? n - b : n;
        }
        const auto hits = values["memoryHits"].toInteger() + values["diskHits"].toInteger();
        const auto total = hits + values["misses"].toInteger();
        values["hitRate"] = total ? QJsonValue(double(hits) / total) : QJsonValue::Null;
        result[group] = values;
    }
    return result;
}

inline QString cacheSummary(const QJsonObject &counters) {
    const auto report = cacheReport(counters);
    const auto rate = [&](const QString &group) {
        const auto value = report.value(group).toObject().value("hitRate");
        return value.isDouble() ? QString::number(qRound(value.toDouble() * 100)) + "%" : QStringLiteral("—");
    };
    return QStringLiteral("本次命中率  歌词 %1  元数据 %2  歌单 %3")
        .arg(rate("lyrics"), rate("metadata"), rate("playlists"));
}
}
