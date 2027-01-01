#pragma once

#include "../../apple-music/CacheDiagnostics.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QVariantMap>

namespace WebMusicDiagnostics {
inline constexpr int Backend = 4;
#ifdef Q_OS_WIN
inline const QStringList Errors{"UNKNOWN",     "START", "HOST",    "STOP_TIMEOUT", "STOP_FAILED",
                                "PLAYBACK",    "DRM",   "NETWORK", "TIMEOUT",      "SUBSCRIPTION",
                                "UNAVAILABLE", "AUTH",  "DENIED",  "DEVELOPER",    "SESSION"};
inline constexpr auto WebEngine = "WebView2";
inline constexpr auto TransferEngine = "WebView2";
inline constexpr auto OutputPath = "MusicKit JS → WebView2 → Windows 系统输出";
#else
inline constexpr auto WebEngine = "WKWebView";
inline constexpr auto TransferEngine = "WebKit";
inline constexpr auto OutputPath = "MusicKit JS → WKWebView → macOS 系统输出";
#endif
enum class Phase { Idle, Starting, Playing, Buffering, Paused, Ended, Failed };

using AppleMusic::cacheReport;
using AppleMusic::cacheSummary;

inline Phase phase(const QVariantMap &state) {
    if (!state.value("error").toString().isEmpty()) {
        return Phase::Failed;
    }
    if (state.value("finished").toBool()) {
        return Phase::Ended;
    }
    if (state.value("buffering").toBool()) {
        return Phase::Buffering;
    }
    if (state.value("playing").toBool()) {
        return Phase::Playing;
    }
    if (state.value("requested").toBool()) {
        return Phase::Starting;
    }
    return state.contains("position") ? Phase::Paused : Phase::Idle;
}

// 只采集宿主回报的数值，不向报告写入歌曲、账户、错误文本或推测的输出格式。
inline QJsonObject snapshot(const QVariantMap &state) {
    QJsonObject result{{"outputBackend", Backend}, {"webMusicPhase", int(phase(state))}};
#ifdef Q_OS_WIN
    if (phase(state) == Phase::Failed) {
        const int code = Errors.indexOf(state.value("webMusicError").toString());
        result["webMusicError"] = qMax(code, 0);
    }
#endif
    for (const auto *key : {"playing", "requested", "seekable", "volume"}) {
        if (state.contains(key)) {
            result[key] = QJsonValue::fromVariant(state.value(key));
        }
    }
    if (state.contains("position")) {
        result["positionMs"] = state.value("position").toDouble();
    }
    if (state.value("duration").toDouble() > 0) {
        result["durationMs"] = state.value("duration").toDouble();
    }
    return result;
}

// 录制中可以切换来源。仅有 WebKit 事件时才关闭整份报告的底层采集能力标记。
inline void adaptReport(QJsonObject &report, const QJsonArray &events) {
    bool web = false;
    bool other = false;
    for (const auto &entry : events) {
        const auto backend = entry.toObject()["outputBackend"].toInt();
        web |= backend == Backend;
        other |= backend > 0 && backend != Backend;
    }
    if (!web) {
        return;
    }
    auto codes = report["codes"].toObject();
    codes["webMusicPhase"] = "0=idle,1=starting,2=playing,3=buffering,4=paused,5=ended,6=failed";
#ifdef Q_OS_WIN
    QStringList mapping;
    for (int i = 0; i < Errors.size(); ++i) {
        mapping.append(QString::number(i) + "=" + Errors.at(i));
    }
    codes["webMusicError"] = mapping.join(",");
#endif
    codes["outputBackend"] =
        codes["outputBackend"].toString() +
        QStringLiteral("; 4=MusicKit JS via %1 (no PCM, device format or media transfer metrics)")
            .arg(WebEngine);
    report["codes"] = codes;
    if (!other) {
        report["mediaHttpStatusAvailable"] = false;
        report["mediaTransferBytesAvailable"] = false;
        report["outputClientFormatAvailable"] = false;
        report["upstreamHttpCoverage"] =
            QStringLiteral("MusicKit JS media requests are managed by %1").arg(TransferEngine);
    }
}

inline QString details(const QVariantMap &audio) {
    static const QStringList labels{"空闲", "正在启动", "播放中", "正在缓冲", "已暂停", "已结束", "播放失败"};
    const auto time = [&](const char *key) {
        return audio.contains(key) ? QString::number(audio.value(key).toLongLong()) + " ms"
                                   : QStringLiteral("—");
    };
    return QStringLiteral("音频输出链路 · %1\n"
                          "%4\n"
                          "进度 / 时长  %2 / %3\n"
                          "音频格式与设备采样率  SDK 未提供")
        .arg(labels.value(audio.value("webMusicPhase").toInt(), QStringLiteral("未知")), time("positionMs"),
             time("durationMs"), QString::fromUtf8(OutputPath));
}
}
