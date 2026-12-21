#pragma once

#include <QFileInfo>
#include <QJsonObject>
#include <QString>
#include <QUrl>

namespace LocalPlaybackAccess {

enum class Issue { None, ProviderMismatch, InvalidSourceUrl, Missing, Unreadable };

/** 只检查本地曲目；原因保持为稳定枚举，不携带路径或歌名。 */
inline Issue inspect(const QJsonObject &track, const QString &activeProvider) {
    if (track.value(QStringLiteral("provider")).toString() != QStringLiteral("local")) {
        return Issue::None;
    }
    if (activeProvider != QStringLiteral("local")) {
        return Issue::ProviderMismatch;
    }
    const QUrl source(track.value(QStringLiteral("url")).toString());
    if (!source.isLocalFile() || source.toLocalFile().isEmpty()) {
        return Issue::InvalidSourceUrl;
    }
    const QFileInfo file(source.toLocalFile());
    if (!file.exists()) {
        return Issue::Missing;
    }
    if (!file.isFile() || !file.isReadable()) {
        return Issue::Unreadable;
    }
    return Issue::None;
}

inline QString failureReason(Issue issue) {
    switch (issue) {
    case Issue::ProviderMismatch:
        return QStringLiteral("provider_mismatch");
    case Issue::InvalidSourceUrl:
        return QStringLiteral("local_source_invalid_url");
    case Issue::Missing:
        return QStringLiteral("local_file_missing");
    case Issue::Unreadable:
        return QStringLiteral("local_file_unreadable");
    case Issue::None:
        break;
    }
    return {};
}

inline QString message(Issue issue) {
    switch (issue) {
    case Issue::ProviderMismatch:
        return QStringLiteral("当前音源不是本地音乐，请先切换到本地音乐后重试");
    case Issue::InvalidSourceUrl:
        return QStringLiteral("本地曲目的音频地址无效，请重新扫描音乐库");
    case Issue::Missing:
        return QStringLiteral("本地音频文件不存在，请检查文件位置或重新扫描");
    case Issue::Unreadable:
        return QStringLiteral("本地音频文件无法读取，请检查访问权限或重新扫描");
    case Issue::None:
        break;
    }
    return {};
}

inline QJsonObject failureDetails(Issue issue) {
    return QJsonObject{{"failureReason", failureReason(issue)}, {"localSource", true}};
}

inline QString telemetryCode(const QJsonObject &details) {
    const auto reason = details.value(QStringLiteral("failureReason")).toString();
    for (const auto issue :
         {Issue::ProviderMismatch, Issue::InvalidSourceUrl, Issue::Missing, Issue::Unreadable}) {
        if (reason == failureReason(issue)) {
            return reason;
        }
    }
    return failureReason(Issue::Unreadable);
}

} // namespace LocalPlaybackAccess
