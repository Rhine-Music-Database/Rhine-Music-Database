#pragma once
#include "ProviderRegistry.h"
#include <QUrl>
#include <algorithm>

// 播放、自动过渡及音乐工作室的原始请求和重定向均使用同一音源策略。
namespace PlaybackSourcePolicy {
inline bool allowsMediaEndpoint(const QUrl &url, bool alternative, const QJsonObject &media) {
    const auto host = url.host();
    const auto matchesHost = [&host](const QJsonArray &values) {
        for (const auto &value : values) {
            const auto pattern = value.toString();
            if (pattern == host || (pattern.startsWith("*.") && host.endsWith(pattern.mid(1)))) {
                return true;
            }
        }
        return false;
    };
    const bool trusted = matchesHost(media["hosts"].toArray());
    const bool alternateHost = alternative && matchesHost(media["alternativeHosts"].toArray());
    const bool httpAllowed =
        media["allowHttp"].toBool() || media["schemePolicy"].toString() == "http-or-https";
    const bool schemeAllowed = url.scheme() == "https" || (url.scheme() == "http" && httpAllowed);
    return (trusted || alternateHost) && schemeAllowed;
}

inline bool isTrialPlayback(const QJsonObject &audio) {
    const auto freeTrial = audio["freeTrialInfo"];
    return audio["trial"].toBool() || audio["preview"].toBool() || freeTrial.isObject() ||
           freeTrial.isArray() ||
           (freeTrial.isString() && !freeTrial.toString().isEmpty() && freeTrial.toString() != "null") ||
           (freeTrial.isBool() && freeTrial.toBool()) || (freeTrial.isDouble() && freeTrial.toDouble() != 0);
}

// 旧插件不返回此字段。仅按单曲播放结果判断，不要求插件声明分析能力。
inline bool analysisBlocked(const QJsonObject &audio) {
    const auto permission = audio.value("rehearsalAnalysis");
    return !permission.isUndefined() && !permission.toBool();
}

inline QString quality(const QString &provider, QString requested) {
    const auto options = ProviderRegistry::instance().qualityOptions(provider);
    const auto supported = std::any_of(options.begin(), options.end(), [&requested](const auto &option) {
        return option.first == requested;
    });
    if (!supported) {
        requested =
            options.isEmpty() ? ProviderRegistry::instance().defaultQuality(provider) : options.last().first;
    }
    if (provider == "siren" && requested.isEmpty()) {
        requested = "original";
    }
    return requested;
}
}
