#include "ImportJob.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTimer>
#include <algorithm>

namespace AppleMusic {
namespace {
QString codeOf(const QJsonObject &track) {
    return track["isrc"].toString().trimmed().toUpper();
}

QJsonObject findId(const QJsonArray &items, const QString &id) {
    if (!id.isEmpty()) {
        for (const auto &item : items) {
            if (item.toObject()["id"] == id) {
                return item.toObject();
            }
        }
    }
    return {};
}

constexpr int ParallelSearches = 3;
constexpr qsizetype IsrcBatch = 25;
}

ImportJob::ImportJob(QJsonObject options, PlaylistImport::Dispatch dispatch, PlaylistImport::Reply update)
    : m_options(std::move(options)), m_favorites(m_options["target"] == "favorites"),
      m_target(m_favorites ? "favorites" : "newPlaylist"), m_manual(m_options.contains("catalogId")),
      m_dispatch(std::move(dispatch)), m_update(std::move(update)) {
}

/**
 * 手动补录复用写入流程。批量导入先在独立线程解析公开歌单，再按原顺序匹配录音。
 * 所有平台请求都交给当前账号的适配器，取消后不再提交下一批。
 */
void ImportJob::start(PlaylistImport::Load load) {
    if (m_interrupted.load()) {
        return;
    }
    m_name = m_options["playlistName"].toString().trimmed();
    if (m_manual) {
        const auto id = m_options["catalogId"].toString();
        static const QRegularExpression valid(QStringLiteral("^[0-9]{1,24}\\z"));
        if (!valid.match(id).hasMatch()) {
            fail(QStringLiteral("歌曲编号无效。"));
            return;
        }
        if (m_name.isEmpty()) {
            m_name = QStringLiteral("导入歌单");
        }
        m_playlist = m_options["playlistID"].toString();
        m_tracks.append(QJsonObject{{"id", id}, {"title", m_options["title"].toString(id)}});
        prepareWrite();
        return;
    }

    QString error;
    const auto request = PlaylistOut::request(m_options["shareText"].toString(), error);
    if (!error.isEmpty()) {
        fail(error);
        return;
    }
    if (load) {
        parsed(load(request), 200, 0);
        return;
    }
    // 独立的匿名连接只接收分享文案，限制实际解压后的字节数，任务销毁时一并取消。
    auto *network = new QNetworkAccessManager(this);
    auto *reply = network->get(request);
    reply->setReadBufferSize(PlaylistOut::MaxBytes + 1);
    connect(reply, &QNetworkReply::metaDataChanged, this, [reply] {
        if (reply->header(QNetworkRequest::ContentLengthHeader).toLongLong() > PlaylistOut::MaxBytes) {
            reply->abort();
        }
    });
    connect(reply, &QIODevice::readyRead, this, [reply] {
        if (reply->bytesAvailable() > PlaylistOut::MaxBytes) {
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, network] {
        network->deleteLater();
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto retry = reply->rawHeader("Retry-After").trimmed().toInt();
        if (reply->error() != QNetworkReply::NoError && status < 400) {
            fail(QStringLiteral("无法连接外部 Playlist Out 解析服务，请检查网络或响应体积后重试。"));
            return;
        }
        parsed(reply->readAll(), status, retry);
    });
}

void ImportJob::parsed(const QByteArray &data, int status, int retryAfter) {
    QString error;
    m_list = PlaylistOut::parse(data, status, retryAfter, error);
    if (!error.isEmpty()) {
        fail(error);
        return;
    }
    if (m_name.isEmpty()) {
        m_name = m_list.name;
    }
    progress(QStringLiteral("正在整理与去重"), 0, m_list.tracks.size(), m_list.name);
    QSet<QString> ids;
    QSet<QString> records;
    QSet<QString> codes;
    for (const auto &value : std::as_const(m_list.tracks)) {
        if (m_interrupted.load()) {
            return;
        }
        const auto source = value.toObject();
        const auto id = source["sourceId"].toString();
        const auto fingerprint =
            Song::fingerprint(source) + '|' + QString::number(source["duration"].toInteger() / 4000);
        if ((!id.isEmpty() && ids.contains(id)) || records.contains(fingerprint)) {
            ++m_duplicates;
            continue;
        }
        ids.insert(id);
        records.insert(fingerprint);
        m_sources.append(source);
        const auto code = codeOf(source);
        if (!code.isEmpty() && !codes.contains(code)) {
            codes.insert(code);
            m_codes.append(code);
        }
    }
    m_matches.resize(m_sources.size());
    preload(0);
}

void ImportJob::preload(qsizetype offset) {
    if (offset >= m_codes.size()) {
        match();
        return;
    }
    const auto chunk = m_codes.mid(offset, IsrcBatch);
    command("isrc", {{"codes", QJsonArray::fromStringList(chunk)}}, [this, offset, chunk](QJsonObject body) {
        if (body["code"] == 200 && body["value"].isArray()) {
            const auto rows = body["value"].toArray();
            for (const auto &row : rows) {
                const auto code = codeOf(row.toObject());
                if (chunk.contains(code)) {
                    m_isrc[code].append(row);
                }
            }
        } else if (chunk.size() > 1) {
            for (const auto &code : chunk) {
                m_retryISRC.insert(code);
            }
        }
        preload(offset + chunk.size());
    });
}

void ImportJob::match() {
    if (m_finished == m_sources.size()) {
        collect();
        return;
    }
    while (m_matching < ParallelSearches && m_next < m_sources.size()) {
        ++m_matching;
        const qsizetype index = m_next++;
        const auto code = codeOf(m_sources.at(index));
        if (m_retryISRC.contains(code)) {
            command("isrc", {{"codes", QJsonArray{code}}},
                    [this, index](QJsonObject body) { lookup(index, body.value("value").toArray()); });
        } else {
            lookup(index, m_isrc.value(code));
        }
    }
}

void ImportJob::lookup(qsizetype index, const QJsonArray &rows) {
    const auto &source = m_sources.at(index);
    if (!rows.isEmpty()) {
        const auto exact = findId(rows, Song::exactRecording(source, rows));
        if (!exact.isEmpty()) {
            accept(index, exact);
            return;
        }
    }
    auto state = std::make_shared<Search>();
    state->index = index;
    state->queries = Song::catalogQueries(source);
    search(state);
}

void ImportJob::search(const std::shared_ptr<Search> &state) {
    if (state->queries.isEmpty()) {
        const auto result = Song::selectRecording(m_sources.at(state->index), state->candidates);
        accept(state->index, findId(state->candidates, result.id), result.reason);
        return;
    }
    const auto query = state->queries.takeFirst();
    command("search", {{"term", query.term}}, [this, state, query](QJsonObject body) {
        if (body["code"] == 200) {
            for (const auto &entry : body["value"].toArray()) {
                auto row = entry.toObject();
                const auto id = row.value("id").toString();
                if (!id.isEmpty() && !state->seen.contains(id)) {
                    state->seen.insert(id);
                    row["artistQuery"] = query.includesArtist;
                    state->candidates.append(row);
                }
            }
            const auto result = Song::selectRecording(m_sources.at(state->index), state->candidates);
            if (result.highConfidence() || state->queries.isEmpty()) {
                accept(state->index, findId(state->candidates, result.id), result.reason);
                return;
            }
        }
        search(state);
    });
}

void ImportJob::accept(qsizetype index, QJsonObject candidate, const QString &reason) {
    const auto &source = m_sources.at(index);
    if (candidate.isEmpty()) {
        candidate = {{"reason", reason}, {"title", source["title"]}, {"artist", source["artist"]}};
    } else {
        ++m_matched;
    }
    m_matches[index] = std::move(candidate);
    ++m_finished;
    progress(QStringLiteral("正在匹配 Apple Music 曲库"), m_finished, m_sources.size(),
             source["title"].toString());
    // 即使全部命中 ISRC，也要定期把控制权交还给事件循环处理取消。
    QTimer::singleShot(0, this, [this] {
        --m_matching;
        if (m_matching == 0 || m_next < m_sources.size()) {
            match();
        }
    });
}

bool ImportJob::Index::insert(const QJsonObject &item, bool all) {
    const auto id = item["id"].toString();
    const auto code = codeOf(item);
    const auto fingerprint = Song::fingerprint(item);
    const bool duplicate = ids.contains(id) || (!code.isEmpty() && codes.contains(code)) ||
                           (!fingerprint.isEmpty() && recordings.contains(fingerprint));
    if (!duplicate || all) {
        ids.insert(id);
        if (!code.isEmpty()) {
            codes.insert(code);
        }
        if (!fingerprint.isEmpty()) {
            recordings.insert(fingerprint);
        }
    }
    return !duplicate;
}

void ImportJob::collect() {
    Index selected;
    for (const auto &row : std::as_const(m_matches)) {
        if (m_interrupted.load()) {
            return;
        }
        if (row.contains("reason")) {
            m_unmatched.append(row);
        } else if (selected.insert(row)) {
            m_tracks.append(row);
        } else {
            ++m_duplicates;
        }
    }
    m_matched = m_tracks.size();
    if (m_favorites && !m_tracks.isEmpty()) {
        progress(QStringLiteral("正在核对目标去重"), 0, m_tracks.size(), m_list.name);
        favorites(0);
    } else {
        prepareWrite();
    }
}
}
