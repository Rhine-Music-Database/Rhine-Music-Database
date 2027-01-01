#include "PlaylistOut.h"
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QTextBoundaryFinder>
#ifdef Q_OS_DARWIN
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace AppleMusic::PlaylistOut {
namespace {
const auto Invalid = QStringLiteral("外部 Playlist Out 解析服务返回的数据格式异常，请稍后重试。");
const auto Unavailable = QStringLiteral("Playlist Out 未能解析歌单，请检查公开链接后重试。");

QString bundleValue(const char *name) {
#ifdef Q_OS_DARWIN
    if (auto bundle = CFBundleGetMainBundle()) {
        auto key = QString::fromLatin1(name).toCFString();
        const auto value = CFBundleGetValueForInfoDictionaryKey(bundle, key);
        CFRelease(key);
        if (value && CFGetTypeID(value) == CFStringGetTypeID()) {
            return QString::fromCFString(static_cast<CFStringRef>(value));
        }
    }
#else
    Q_UNUSED(name)
#endif
    return {};
}

QString identifier(const QJsonValue &v) {
    if (v.isString()) {
        return v.toString().trimmed();
    }
    return v.isDouble() ? QString::number(v.toInteger()) : QString();
}

QString fallback(const QString &primary, const QString &other) {
    return (primary.isEmpty() ? other : primary).trimmed();
}

QJsonArray aliases(const QJsonObject &item, QString title = {}) {
    QSet<QString> seen;
    QJsonArray result;
    for (const auto *field : {"alias", "alia", "transNames", "tns"}) {
        for (const auto &entry : item[field].toArray()) {
            const auto alias = entry.toString().trimmed();
            if (!alias.isEmpty() && alias != title && !seen.contains(alias)) {
                seen.insert(alias);
                result.append(alias);
            }
        }
    }
    return result;
}

QJsonObject track(const QJsonObject &row) {
    const auto title = fallback(row["title"].toString(), row["name"].toString());
    if (title.isEmpty()) {
        return {};
    }
    QStringList names;
    const auto add = [&](const QString &display) {
        static const QRegularExpression delimiter(QStringLiteral("[,，、/／&×;]"));
        for (const auto &name : display.split(delimiter, Qt::SkipEmptyParts)) {
            if (!name.trimmed().isEmpty()) {
                names.append(name.trimmed());
            }
        }
    };
    add(row["artist"].toString());
    if (names.isEmpty()) {
        add(row["artists"].toString());
    }
    const bool useArray = names.isEmpty();
    QJsonArray artistAliases;
    for (const auto &artist : row["artists"].toArray()) {
        if (artist.isObject()) {
            const auto item = artist.toObject();
            const auto name = item["name"].toString().trimmed();
            if (useArray && !name.isEmpty()) {
                names.append(name);
            }
            for (const auto &alias : aliases(item)) {
                artistAliases.append(alias);
            }
        } else if (useArray) {
            add(artist.toString());
        }
    }
    return {
        {"sourceId", identifier(row["id"])},
        {"title", title},
        {"artist", names.join(" / ")},
        {"artists", QJsonArray::fromStringList(names)},
        {"artistAliases", artistAliases},
        {"aliases", aliases(row, title)},
        {"album", fallback(row["album"].toString(), row["albumObj"].toObject()["name"].toString())},
        {"duration", qMax(0, row["durationMs"].toInt(row["duration"].toInt()))},
        {"isrc", fallback(row["isrc"].toString(), row["rawIds"].toObject()["isrc"].toString()).toUpper()}};
}
}

QNetworkRequest request(const QString &text, QString &error, QString version, QString endpoint) {
    error.clear();
    const auto query = text.trimmed();
    if (query.isEmpty()) {
        error = QStringLiteral("请先粘贴歌单分享链接或文案。");
        return {};
    }
    if (query.size() > 2048) {
        QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, query);
        for (int n = 0; graphemes.toNextBoundary() >= 0; ++n) {
            if (n >= 2048) {
                error = QStringLiteral("输入内容过长（超过 2048 字符），请只粘贴歌单分享链接。");
                return {};
            }
        }
    }
    if (endpoint.isNull()) {
        endpoint = bundleValue("RhinePlaylistOutEndpoint");
    }
    QUrl address(endpoint.trimmed(), QUrl::StrictMode);
    if (!address.isValid() || address.scheme() != "https" || address.host().isEmpty() ||
        !address.userInfo().isEmpty()) {
        address = QUrl("https://playlistout-api.lengxiqwq.com/api/v1/resolve");
    }
    address.setFragment({});
    address.setQuery("q=" + QString::fromLatin1(QUrl::toPercentEncoding(query)), QUrl::StrictMode);
    if (version.isNull()) {
        version = bundleValue("CFBundleShortVersionString");
    }
    version = version.trimmed();
    static const QRegularExpression validVersion(QStringLiteral("^[0-9A-Za-z][0-9A-Za-z._+-]{0,31}\\z"));
    const auto release = validVersion.match(version).hasMatch() ? version.toLatin1() : QByteArray("0.4.0");
    QNetworkRequest result(address);
    result.setTransferTimeout(25000);
    result.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    result.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    result.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    result.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    result.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    result.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    result.setRawHeader("Accept", "application/json, text/plain, */*");
    result.setRawHeader("User-Agent", "PlaylistOut-RhineMusicDatabase/" + release + " (mobile; ios)");
    result.setRawHeader("X-PlaylistOut-Client-Type", "plugin");
    result.setRawHeader("X-PlaylistOut-Client-Id", "rhine-music-database");
    result.setRawHeader("X-PlaylistOut-Client-Version", release);
    result.setRawHeader("X-PlaylistOut-Device-Class", "mobile");
    result.setRawHeader("X-PlaylistOut-Host", "ios");
    return result;
}

// 解析服务响应中的错误原文可能包含用户的分享文案，不写日志或回传界面。
Playlist parse(const QByteArray &bytes, int status, int retryAfter, QString &error) {
    error.clear();
    if (bytes.size() > MaxBytes) {
        error = QStringLiteral("无法连接外部 Playlist Out 解析服务：响应体积超过限制");
    } else if (status == 429) {
        error =
            retryAfter > 0
                ? QStringLiteral("外部 Playlist Out 解析服务触发限流（约每分钟 6 次），请等待 %1 "
                                 "秒后重试（非播放器故障）。")
                      .arg(retryAfter)
                : QStringLiteral(
                      "外部 Playlist Out 解析服务触发限流（约每分钟 6 次），请稍后再试（非播放器故障）。");
    } else if (status >= 500 && status <= 599) {
        error = QStringLiteral("外部 Playlist Out 解析服务或源音乐平台暂时不可用（HTTP %1），请稍后重试。")
                    .arg(status);
    } else if (status <= 0) {
        error = QStringLiteral("无法连接外部 Playlist Out 解析服务，请检查网络后重试。");
    } else if (status < 200 || status >= 300) {
        error = Unavailable;
    }
    if (!error.isEmpty()) {
        return {};
    }
    const auto root = QJsonDocument::fromJson(bytes).object();
    if (root["success"] == false) {
        error = Unavailable;
        return {};
    }
    const auto data = root["data"].toObject(root);
    const auto payload = data["result"].toObject(data);
    const auto kind = data["kind"].toString();
    if (!kind.isEmpty() && kind != "playlist" && !payload.contains("tracks")) {
        error = Unavailable;
        return {};
    }
    if (!payload["tracks"].isArray()) {
        error = Invalid;
        return {};
    }
    Playlist list;
    for (const auto &row : payload["tracks"].toArray()) {
        if (!row.isObject()) {
            error = Invalid;
            return {};
        }
        const auto song = track(row.toObject());
        if (!song.isEmpty()) {
            list.tracks.append(song);
        }
    }
    if (list.tracks.isEmpty()) {
        error = QStringLiteral("未能从该链接解析出歌曲，请确认歌单已公开且包含曲目。");
        return {};
    }
    list.id = identifier(payload["id"]);
    list.name = fallback(payload["name"].toString(), payload["title"].toString());
    if (list.name.isEmpty()) {
        list.name = QStringLiteral("导入歌单");
    }
    list.platform = fallback(payload["platform"].toString(), data["platform"].toString());
    list.declared = payload["trackCount"].toInt(int(list.tracks.size()));
    list.truncated = payload["isPartial"].toBool() || list.declared > list.tracks.size();
    return list;
}
}
