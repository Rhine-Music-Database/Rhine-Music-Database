#include "Catalog.h"
#include "CatalogRules.h"
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

namespace AppleMusic {
QJsonObject PageSequence::advance(QJsonObject page, int offset) {
    const auto count = page.value("rawCount").toInt();
    if (count <= 0 || page.value("incomplete").toBool()) {
        *this = {};
        return page;
    }
    if (offset <= 0 || offset != m_next) {
        m_total = 0;
    }
    // SDK 可能仅在首批报告总数，后面只提供 offset + rawCount 的下界。
    // 过滤占位符、去重和拆分自建/收藏歌单都会改变可见条数，不能据此结束翻页。
    m_next = qint64(offset) + count;
    m_total = qMax(m_total, page.value("total").toInteger());
    if (m_total > m_next) {
        page["total"] = m_total;
        page["more"] = true;
    }
    return page;
}

Catalog::Catalog(QString provider) : m_provider(std::move(provider)), m_web(m_provider == "apple.web") {
}

QJsonObject Catalog::resolveLink(const QString &link) const {
    if (link.size() > 2048) {
        return {};
    }
    const QUrl url(link, QUrl::TolerantMode);
    if (!url.isValid() || url.scheme() != "https" || url.host() != "music.apple.com" ||
        url.authority().contains('@') || url.port(443) != 443) {
        return {};
    }
    if (url.path(QUrl::FullyEncoded).contains("%2F", Qt::CaseInsensitive)) {
        return {};
    }
    const auto parts = url.path().split('/', Qt::SkipEmptyParts);
    static const QRegularExpression country(QStringLiteral("^[a-z]{2}$"));
    static const QRegularExpression generic(QStringLiteral("^[A-Za-z0-9._-]{1,256}\\z"));
    static const QRegularExpression catalog(QStringLiteral("^[0-9]{1,24}\\z"));
    static const QRegularExpression playlist(QStringLiteral("^pl\\.[a-zA-Z0-9_.-]{1,197}\\z"));
    int index = 0;
    if (!parts.isEmpty() && country.match(parts.first()).hasMatch()) {
        index = 1;
    } else if (m_web) {
        return {};
    }
    if (parts.size() < index + 2) {
        return {};
    }
    auto kind = parts[index];
    if (kind != "album" && kind != "artist" && kind != "song" && kind != "playlist") {
        return {};
    }
    auto id = parts.last();
    if (kind == "album") {
        const QUrlQuery query(url);
        if (query.hasQueryItem("i")) {
            kind = "song";
            id = query.queryItemValue("i", QUrl::FullyDecoded);
        }
    }
    if (id == "." || id == ".." || !generic.match(id).hasMatch() ||
        (m_web && !(kind == "playlist" ? playlist : catalog).match(id).hasMatch())) {
        return {};
    }
    return {{"kind", kind}, {"id", id}};
}

bool Catalog::favoritePlaylist(const QJsonObject &item) {
    if (item["kind"] != "playlist" || !item["id"].toString().startsWith("library-")) {
        return false;
    }
    const auto title = item["title"].toString().toUtf8();
    return rhineIsFavoritePlaylist(title.constData(), size_t(title.size()), item["canEdit"] == false,
                                   item["isPublic"] == false, item["hasCatalog"] == true,
                                   item["hasGlobalId"] == true);
}

QJsonObject Catalog::record(QJsonObject fields, const QJsonObject &reference) const {
    const auto kind = fields.value("kind").toString();
    const auto id = fields.value("id").toString();
    if (id.isEmpty() || kind.isEmpty()) {
        return {};
    }
    const auto library = id.startsWith("library-");
    if (kind == "song" && library) {
        // 仅过滤短小且无播放信息的导入占位符。时长未知、已关联目录或含播放参数的同名歌仍保留。
        if (fields.take("emptyImport").toBool() && fields.value("title") == "标题" &&
            fields.value("duration").toInteger(-1) >= 0 && fields.value("duration").toInteger() <= 1500) {
            return {};
        }
        if (m_web && fields.value("catalogId").toString().isEmpty()) {
            fields["description"] = "仅限资料库，未找到可播放的目录版本";
        }
    }
    if (kind == "playlist" && library) {
        // 只有列表和详情指向同一歌单时，才沿用列表中已确认的系统歌单标识。
        const bool favorite =
            favoritePlaylist(fields) ||
            (reference["kind"] == "playlist" && reference["id"] == id && reference["appleFavorites"] == true);
        fields.remove("canEdit");
        fields.remove("isPublic");
        fields.remove("hasCatalog");
        fields.remove("hasGlobalId");
        fields["appleFavorites"] = favorite;
        if (favorite) {
            fields["title"] = "喜爱歌曲";
        }
        if (m_web) {
            fields["owned"] = fields.value("canAddTracks").toBool();
        }
    }
    fields["provider"] = m_provider;
    fields["key"] = m_provider + ':' + kind + ':' + id;
    return fields;
}

QJsonArray Catalog::items(const QJsonArray &rows, QJsonArray *ids, const QString &owner) const {
    QJsonArray result;
    for (const auto &row : rows) {
        auto item = record(row.toObject());
        if (item.isEmpty() || (ids && item.value("kind") != "song")) {
            continue;
        }
        if (ids) {
            ids->append(item.value("id"));
        }
        if (m_web && !owner.isEmpty() && item.take("owned").toBool()) {
            item["creatorID"] = owner;
        }
        result.append(item);
    }
    return result;
}

QJsonValue Catalog::present(const QString &op, const QJsonArray &args, const QJsonValue &value,
                            const QString &profile) const {
    if (op == "detail") {
        const auto data = value.toArray();
        auto info = record(data.at(0).toObject(), args.at(0).toObject());
        if (info.isEmpty() || !data.at(1).isArray()) {
            return QJsonValue::Undefined;
        }
        QJsonArray ids;
        const auto tracks = items(data.at(1).toArray(), &ids);
        if (info.value("kind") == "album" || info.value("kind") == "playlist") {
            info["trackCount"] = tracks.size();
        }
        return QJsonArray{info, tracks, ids};
    }
    if (op == "songs") {
        return items(value.toArray());
    }
    if (op == "mutate" && value.toObject().contains("item")) {
        auto result = value.toObject();
        result["item"] = record(result.value("item").toObject());
        return result;
    }
    if (op == "search" || op == "discover" || op == "artistAlbums" || op == "trackPage" ||
        op == "userPlaylists" || op == "likedSongs" || op == "likedAlbums") {
        auto page = value.toObject();
        if (!page.value("items").isArray()) {
            return QJsonValue::Undefined;
        }
        page["items"] =
            items(page.value("items").toArray(), nullptr, op == "userPlaylists" ? profile : QString());
        // 页码始终依据服务端原始行数。空页即使 total 尚未更新，也不能无限重试。
        const auto count = page.value("rawCount").toInteger(-1);
        if (count >= 0) {
            int index = 1;
            if (op == "search") {
                index = 2;
            } else if (op.startsWith("liked") || (m_web && op == "userPlaylists")) {
                index = 0;
            }
            const auto offset = qMax(0, args.at(index).toInt());
            page["more"] = rhineHasMoreCatalogRows(offset, count, page.value("total").toInteger(),
                                                   page.value("more").toBool());
        }
        return page;
    }
    return value;
}
}
