#pragma once
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#ifdef Q_OS_DARWIN
#include <sys/resource.h>
#endif

namespace AppleProbe {
// 两个 macOS 测试进程分别记录峰值 RSS 和 CPU 时间。Darwin 的 ru_maxrss 单位为字节。
inline bool processUsage(const QString &edition) {
    const auto root = qEnvironmentVariable("RHINE_APPLE_P0_OUTPUT");
    if (root.isEmpty()) {
        return true;
    }
#ifdef Q_OS_DARWIN
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) != 0) {
        return false;
    }
    const auto micros = [](timeval t) { return qint64(t.tv_sec) * 1000000 + t.tv_usec; };
    const auto data = QJsonDocument(QJsonObject{{"peak_rss_bytes", qint64(usage.ru_maxrss)},
                                                {"user_us", micros(usage.ru_utime)},
                                                {"system_us", micros(usage.ru_stime)}})
                          .toJson();
    QFile report(root + "/" + edition + ".usage.json");
    return report.open(QIODevice::WriteOnly) && report.write(data) == data.size() && report.flush();
#else
    Q_UNUSED(edition)
    return false; // P0 的进程资源采样仅在 Darwin 上运行。
#endif
}

// 端到端为单次观测，包含 Qt 等待事件的开销，不能据此推断真实出声延迟。
inline bool elapsed(const QString &name, const QElapsedTimer &timer) {
    const auto root = qEnvironmentVariable("RHINE_APPLE_P0_OUTPUT");
    if (root.isEmpty()) {
        return true;
    }
    QFile report(root + "/" + name + ".ns");
    const auto data = QByteArray::number(timer.nsecsElapsed());
    return report.open(QIODevice::WriteOnly) && report.write(data) == data.size() && report.flush();
}

// 每组一个预热批次，时间单位为纳秒，保留原始分布。
template <typename Fn> bool measure(const QString &name, int batch, Fn operation) {
    const auto root = qEnvironmentVariable("RHINE_APPLE_P0_OUTPUT");
    if (root.isEmpty()) {
        return true;
    }
    QJsonArray samples;
    for (int sample = -1; sample < 101; ++sample) {
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < batch; ++i) {
            if (!operation()) {
                return false;
            }
        }
        const auto ns = timer.nsecsElapsed();
        if (sample >= 0) {
            samples.append(ns);
        }
    }
    QFile report(root + "/" + name + ".json");
    const auto data = QJsonDocument(QJsonObject{{"batch", batch}, {"ns", samples}}).toJson();
    return report.open(QIODevice::WriteOnly) && report.write(data) == data.size() && report.flush();
}
}
