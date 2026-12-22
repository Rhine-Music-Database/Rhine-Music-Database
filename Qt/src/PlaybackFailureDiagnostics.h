#pragma once

#include <QRegularExpression>
#include <QString>
#include <QStringView>
#include <array>

namespace RhinePlaybackDiagnostics {

// 层名来自发生失败的边界；原因只接受命名诊断或明确的 unknown，占位值由最终上报分类。
inline QString sanitizedPlaybackFailureLayer(QStringView value) {
    static const std::array<const char *, 6> layers{
        "upstream", "plugin", "provider", "bridge", "host", "unknown"};
    for (const auto *layer : layers) {
        if (value == QLatin1String(layer)) {
            return QString::fromLatin1(layer);
        }
    }
    return {};
}

inline QString sanitizedPlaybackFailureReason(QStringView value) {
    static const QRegularExpression allowed(QStringLiteral(R"(^[a-z0-9._-]{1,80}$)"));
    static const std::array<const char *, 7> reserved{
        "provider.error", "plugin.error", "bridge.error", "host.error", "upstream.error",
        "provider_request_failed", "provider_unknown"};
    const auto reason = value.toString();
    if (!allowed.match(reason).hasMatch()) {
        return {};
    }
    for (const auto *placeholder : reserved) {
        if (reason == QLatin1String(placeholder)) {
            return {};
        }
    }
    return reason;
}

}
