#include "WebSongInfo.h"
#include "WebMusic.h"
#include <QJsonDocument>
#include <QNetworkReply>
#include <QPointer>
#include <QTimer>
#include <QScopedValueRollback>
#include <array>
#include <utility>

namespace {
constexpr int MaxPayload = 2'000'000;
constexpr int MirrorCount = 4;
constexpr int LrclibStep = MirrorCount;
constexpr int NeteaseStep = MirrorCount + 1;
const QString RateLimit = QStringLiteral("网易云音乐请求受限，请稍后重试");
const QString NetworkError = QStringLiteral("音乐信息暂不可用，请重试");

bool limited(int status) {
    return status == 405 || status == 406 || status == 429;
}

QUrl urlWithQuery(const QString &base, const QUrlQuery &params) {
    QUrl url(base);
    auto query = params.query(QUrl::FullyEncoded);
    url.setQuery(query.replace('+', "%2B"), QUrl::StrictMode);
    return url;
}

QByteArray matchKey(const QJsonObject &track) {
    return QJsonDocument(track).toJson(QJsonDocument::Compact);
}

QJsonObject publicSong(const QJsonObject &song) {
    QJsonObject result;
    for (const auto *key : {"title", "artist", "album"}) {
        result[key] = song[key].toString().left(320);
    }
    result["duration"] = song["duration"].toInteger();
    QJsonArray artists;
    for (const auto &artist : song["artists"].toArray()) {
        const auto name = artist.toObject()["name"].toString().trimmed().left(320);
        if (!name.isEmpty()) {
            artists.append(QJsonObject{{"name", name}});
        }
        if (artists.size() == 10) {
            break;
        }
    }
    result["artists"] = artists;
    // 仅 AMLL 需要公开目录编号，资料库 ID、凭据和封面 URL 均不进入请求。
    result["catalogId"] = WebSongFormats::number(song["catalogId"]);
    return result;
}
}

WebSongInfo::WebSongInfo(Fetch fetch) : m_fetch(std::move(fetch)) {
    m_clock.start();
    m_wake.setSingleShot(true);
    connect(&m_wake, &QTimer::timeout, this, &WebSongInfo::drain);
}

WebSongInfo::~WebSongInfo() {
    clear();
}

bool WebSongInfo::supports(const QString &operation) {
    return operation == "lyrics" || operation == "wiki" || operation == "comments" ||
           operation == "commentReplies";
}

// SDK 目录和第三方歌曲信息使用同一个社区版缓存入口，但只有后者进入网易云队列。
void WebSongInfo::dispatch(WebMusic &music, CacheManager *manager, const QString &operation,
                           const QJsonObject &values, WebResponseCache::Reply reply) {
    const auto args = values["args"].toArray();
    const bool force = values["_bypassCache"].toBool() || (operation == "lyrics" && args.at(2).toBool());
    if (operation == "lyrics" && (force || !responses.pendingLyrics(music.verifiedProfile(), args))) {
        responses.cancelLyrics();
        cancelLyrics();
    }
    auto start = [this, web = QPointer(&music), manager, operation, args,
                  force](WebResponseCache::Reply deliver) {
        if (supports(operation)) {
            auto params = args;
            if (force && operation == "lyrics") {
                params = {args.at(0), args.at(1), true};
            }
            request(
                operation, params,
                [deliver](QJsonValue value, QString error) {
                    if (!error.isEmpty()) {
                        deliver(
                            {{"failureLayer", "upstream"}, {"failureReason", "upstream.invalid-response"}},
                            error);
                        return;
                    }
                    deliver({{"body", QJsonObject{{"code", 200}, {"value", value}}}}, {});
                },
                force);
            return;
        }
        if (!web) {
            deliver({}, QStringLiteral("请求已取消"));
            return;
        }
        web->request(
            operation, args,
            [owner = QPointer(this), manager, operation, deliver](QJsonObject result, QString error) {
                if (operation == "mutate" && owner) {
                    owner->responses.invalidateCatalog(manager);
                }
                deliver(result, error);
            });
    };
    responses.request(manager, music.verifiedProfile(), operation, args, force, std::move(start),
                      std::move(reply));
}

void WebSongInfo::forgetAccount(CacheManager *manager) {
    clear();
    responses.clearCatalog();
    if (manager) {
        manager->clear(WebResponseCache::Lyrics, [](QJsonObject) {});
        manager->clear(WebResponseCache::Metadata, [](QJsonObject) {});
    }
}

void WebSongInfo::clear() {
    responses.clearLyrics();
    ++m_generation;
    m_queue.clear();
    m_active.clear();
    m_wake.stop();
    m_lyricJob.reset();
    m_lyricId = 0;
    m_missing.clear();
    m_matches.clear();
    m_searches.clear();
    const auto pending = std::exchange(m_pending, {});
    for (auto *reply : m_network.findChildren<QNetworkReply *>()) {
        if (reply->isRunning()) {
            reply->abort();
        }
    }
    for (const auto &callback : pending) {
        callback({}, QStringLiteral("请求已取消"));
    }
}

/** 仅处理内置来源的公开元数据，不通过网页登录页或 Apple API 转发第三方请求。 */
void WebSongInfo::request(const QString &operation, const QJsonArray &args, Reply reply, bool refresh) {
    const auto input = args.at(0).toObject();
    if (operation == "lyrics") {
        cancelLyrics();
    }
    if (!supports(operation) || input["provider"] != WebMusic::Id || input["kind"] != "song" ||
        m_pending.size() >= 32) {
        reply({}, QStringLiteral("无法读取这首歌曲的信息"));
        return;
    }
    const auto id = ++m_serial;
    m_pending.insert(id, std::move(reply));
    const Reply done = [this, id](QJsonValue value, QString error) {
        if (id == m_lyricId) {
            m_lyricId = 0;
            m_lyricJob.reset();
        }
        if (auto callback = m_pending.take(id)) {
            callback(value, error);
        }
    };
    const auto track = publicSong(input);
    if (operation == "lyrics") {
        const auto source = args.at(1).toString("auto");
        if (!QStringList{"auto", "amll", "lrclib", "netease"}.contains(source)) {
            done({}, QStringLiteral("未知歌词来源"));
            return;
        }
        m_lyricId = id;
        m_lyricJob = std::make_shared<Activity>();
        lyrics(track, source, args.at(2).toBool(), 0, false, done);
        return;
    }
    if (operation != "wiki" && args.size() != 5) {
        done({}, QStringLiteral("评论参数无效"));
        return;
    }
    // 不在异步队列中保留原始曲目和账号参数。
    const QJsonArray page{args.at(2), args.at(3), args.at(4)};
    resolve(track, refresh, [this, operation, page, done](Result match, QString error) {
        if (!error.isEmpty()) {
            done({}, error);
            return;
        }
        details(match->ids.value(0), operation, page, done);
    });
}

void WebSongInfo::cancel(const Job &job) {
    if (!job) {
        return;
    }
    job->cancelled = true;
    m_active.remove(job.get());
    m_queue.removeIf([&](const NetworkTask &task) { return task.job == job; });
    if (job->reply && job->reply->isRunning()) {
        job->reply->abort();
    }
}

void WebSongInfo::cancelLyrics() {
    if (!m_lyricId) {
        return;
    }
    auto callback = m_pending.take(std::exchange(m_lyricId, 0));
    cancel(std::exchange(m_lyricJob, {}));
    // 搜索可能已被百科或评论接管。仅在没有其他使用方时中止网络传输。
    for (auto it = m_searches.begin(); it != m_searches.end();) {
        if (it.value()->lyricsOnly) {
            cancel(it.value()->job);
            it = m_searches.erase(it);
        } else {
            ++it;
        }
    }
    drain();
    if (callback) {
        callback({}, QStringLiteral("请求已取消"));
    }
}

void WebSongInfo::get(const QUrl &url, Received done, const Job &job) {
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    request.setRawHeader("User-Agent", "RhineMusicDatabase/1.0");
    int timeout = 4000;
    if (url.host() == "lrclib.net") {
        request.setRawHeader("Lrclib-App-Id", "tbscLXHBp1yhs6r_OBTKFeu1dsk8mHD9Hr4fHjv6tO4");
        timeout = 9000;
    } else if (url.host() == "music.163.com") {
        request.setRawHeader("Referer", "https://music.163.com/");
        timeout = 8000;
    }
    const auto deliver = [owner = QPointer(this), generation = m_generation, job,
                          done = std::move(done)](int status, const QByteArray &bytes) {
        if (owner && generation == owner->m_generation && !job->cancelled) {
            if (bytes.size() > MaxPayload) {
                done(0, {});
            } else {
                done(status, bytes);
            }
        }
    };
    if (m_fetch) {
        m_fetch(request, deliver);
        return;
    }
    auto *reply = m_network.get(request);
    job->reply = reply;
    reply->setReadBufferSize(MaxPayload + 1);
    QTimer::singleShot(timeout, reply, [reply] {
        if (reply->isRunning()) {
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > MaxPayload ||
            reply->header(QNetworkRequest::ContentLengthHeader).toLongLong() > MaxPayload) {
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [reply, deliver] {
        reply->deleteLater();
        int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 200 && reply->error() != QNetworkReply::NoError) {
            status = 0;
        }
        deliver(status, status == 200 ? reply->readAll() : QByteArray());
    });
}

void WebSongInfo::netease(const QString &path, const QUrlQuery &query, Reply done, Job job) {
    m_queue.enqueue({urlWithQuery("https://music.163.com/api/" + path, query),
                     job ? job : std::make_shared<Activity>(), std::move(done)});
    drain();
}

// 所有网易云端点共用同一窗口。允许首屏并行，限制持续切歌或翻页的突发流量。
void WebSongInfo::drain() {
    if (m_draining) {
        return;
    }
    QScopedValueRollback guard(m_draining, true);
    while (!m_queue.isEmpty()) {
        if (!m_limited.hasExpired()) {
            m_queue.dequeue().done({}, RateLimit);
            continue;
        }
        if (m_active.size() >= 3) {
            return;
        }
        const auto now = m_clock.elapsed();
        while (!m_starts.isEmpty() && now - m_starts.head() >= 1000) {
            m_starts.dequeue();
        }
        if (m_starts.size() >= 12) {
            m_wake.start(int(1000 - (now - m_starts.head())));
            return;
        }
        const auto task = m_queue.dequeue();
        m_starts.enqueue(now);
        m_active.insert(task.job.get());
        get(
            task.url,
            [this, task](int status, const QByteArray &bytes) {
                m_active.remove(task.job.get());
                const auto body = QJsonDocument::fromJson(bytes).object();
                const auto code = body["code"].toInt(200);
                if (limited(status) || limited(code)) {
                    m_limited = QDeadlineTimer(60000);
                    task.done({}, RateLimit);
                } else if (status != 200 || code != 200 || body.isEmpty()) {
                    task.done({}, NetworkError);
                } else {
                    task.done(body, {});
                }
                drain();
            },
            task.job);
    }
}

// 只短暂记住明确的无匹配结果，断网、解析失败和限流不写入负缓存。
void WebSongInfo::resolve(const QJsonObject &track, bool refresh, Matched done, bool forLyrics) {
    const auto key = matchKey(track);
    if (refresh) {
        m_matches.remove(key);
        m_missing.remove(key);
    }
    if (m_missing.contains(key) && !m_missing.value(key).hasExpired()) {
        done(std::make_shared<Match>(), {});
        return;
    }
    if (m_matches.contains(key)) {
        done(m_matches.value(key), {});
        return;
    }
    if (auto active = m_searches.value(key)) {
        active->lyricsOnly &= forLyrics;
        active->waiting.append(std::move(done));
        return;
    }
    auto lookup = std::make_shared<Lookup>();
    lookup->lyricsOnly = forLyrics;
    lookup->track = track;
    lookup->queries = WebSongFormats::queries(track);
    lookup->waiting.append(std::move(done));
    m_searches.insert(key, lookup);
    search(key, lookup);
}

void WebSongInfo::search(const QByteArray &key, const Search &lookup) {
    if (lookup->queries.isEmpty() || lookup->candidates.confident() || lookup->failure == RateLimit) {
        const auto match = std::make_shared<Match>(Match{lookup->candidates.ids(), lookup->queries});
        if (!match->ids.isEmpty() && lookup->failure != RateLimit) {
            lookup->failure.clear();
        }
        // 歌词缺失后的补查不能替换百科和评论所使用的原录音。
        if (lookup->excluded.isEmpty()) {
            m_searches.remove(key);
            if (!match->ids.isEmpty() && lookup->failure.isEmpty()) {
                if (m_matches.size() >= 128) {
                    m_matches.clear();
                }
                m_matches.insert(key, match);
            } else if (lookup->failure.isEmpty()) {
                if (m_missing.size() >= 128) {
                    m_missing.clear();
                }
                m_missing.insert(key, QDeadlineTimer(60000));
            }
        }
        const auto generation = m_generation;
        QPointer owner(this);
        for (const auto &done : std::as_const(lookup->waiting)) {
            if (!owner || owner->m_generation != generation) {
                break;
            }
            done(match, lookup->failure);
        }
        return;
    }
    const QUrlQuery query{
        {"s", lookup->queries.takeFirst()}, {"type", "1"}, {"limit", "30"}, {"offset", "0"}};
    netease(
        "search/get/web", query,
        [this, key, lookup](QJsonValue body, QString error) {
            const auto result = body.toObject()["result"].toObject();
            if (!error.isEmpty()) {
                lookup->failure = error;
            } else if (!result["songs"].isArray() && result["songCount"].toInt(-1) != 0) {
                lookup->failure = NetworkError;
            } else {
                lookup->candidates.append(lookup->track, result["songs"].toArray(), lookup->excluded);
            }
            search(key, lookup);
        },
        lookup->job);
}

/** 自动按 AMLL 镜像、LRCLIB、网易云顺序查找。手选来源时只访问对应服务。 */
void WebSongInfo::lyrics(const QJsonObject &track, const QString &source, bool refresh, int step, bool failed,
                         Reply done) {
    static const std::array<QString, MirrorCount> roots{
        "https://amlldb.bikonoo.com", "https://amll.mirror.dimeta.top/api/db",
        "https://amll-ttml-db.gbclstudio.cn", "https://raw.githubusercontent.com/amll-dev/amll-ttml-db/main"};
    const auto catalog = track["catalogId"].toString();
    if ((source == "auto" || source == "amll") && step < MirrorCount && !catalog.isEmpty()) {
        const QUrl url(roots[step] + "/am-lyrics/" + catalog + ".ttml");
        get(
            url,
            [this, track, catalog, source, refresh, step, failed, done](int status, const QByteArray &bytes) {
                if (status == 200) {
                    const auto doc = WebSongFormats::ttml(bytes, catalog);
                    if (!doc.isEmpty()) {
                        done(doc, {});
                        return;
                    }
                }
                const bool error = status != 404 || (failed && step + 1 < MirrorCount);
                lyrics(track, source, refresh, step + 1, error, done);
            },
            m_lyricJob);
        return;
    }
    const auto title = track["title"].toString().trimmed();
    const auto artist = track["artist"].toString().trimmed();
    if ((source == "auto" || source == "lrclib") && step <= LrclibStep && !title.isEmpty() &&
        !artist.isEmpty() && title.size() <= 300 && artist.size() <= 300) {
        const QUrlQuery query{{"track_name", title}, {"artist_name", artist}};
        get(
            urlWithQuery("https://lrclib.net/api/search", query),
            [this, track, source, refresh, failed, done](int status, const QByteArray &bytes) {
                const auto rows = QJsonDocument::fromJson(bytes);
                if (status == 200 && rows.isArray()) {
                    const auto doc = WebSongFormats::bestLyrics(track, rows.array());
                    if (!doc.isEmpty()) {
                        done(doc, {});
                        return;
                    }
                }
                const bool error = status != 404 && (status != 200 || !rows.isArray());
                lyrics(track, source, refresh, NeteaseStep, failed || error, done);
            },
            m_lyricJob);
        return;
    }
    if (source != "auto" && source != "netease") {
        done(QJsonObject{}, failed ? NetworkError : QString());
        return;
    }
    resolve(
        track, refresh,
        [this, track, failed, done, id = m_lyricId](Result match, QString error) {
            if (id != m_lyricId) {
                return;
            }
            if (!error.isEmpty()) {
                done({}, error);
                return;
            }
            matchedLyrics(track, match, failed, done);
        },
        true);
}

void WebSongInfo::matchedLyrics(const QJsonObject &track, const Result &match, bool failed, Reply done) {
    const auto key = matchKey(track);
    const Reply finish = [this, key, match, done](QJsonValue doc, QString error) {
        // 只撤销本次命中的缓存，不覆盖用户刷新后找到的新结果。
        if (doc.toObject().isEmpty() && m_matches.value(key) == match) {
            m_matches.remove(key);
        }
        done(doc, error);
    };
    networkLyrics(match->ids, failed, [this, key, track, match, finish](QJsonValue doc, QString error) {
        if (!doc.toObject().isEmpty() || error == RateLimit || match->remainingQueries.isEmpty()) {
            finish(doc, error);
            return;
        }
        // 单曲或合辑可能未收录同步歌词。只用剩余查询补查一次，并跳过已试过的编号。
        auto extra = std::make_shared<Lookup>();
        extra->job = m_lyricJob;
        extra->track = track;
        extra->queries = match->remainingQueries;
        extra->excluded = match->ids;
        extra->waiting.append([this, failed = !error.isEmpty(), finish](Result more, QString failure) {
            if (!failure.isEmpty()) {
                finish({}, failure);
                return;
            }
            networkLyrics(more->ids, failed, finish);
        });
        search(key, extra);
    });
}

void WebSongInfo::networkLyrics(QStringList ids, bool failed, Reply done) {
    if (ids.isEmpty()) {
        done(QJsonObject{}, failed ? NetworkError : QString());
        return;
    }
    const auto id = ids.takeFirst();
    netease(
        "song/lyric", {{"id", id}, {"lv", "-1"}, {"kv", "-1"}, {"tv", "-1"}},
        [this, ids, id, failed, done](QJsonValue value, QString error) {
            if (error == RateLimit) {
                done({}, error);
                return;
            }
            const auto body = value.toObject();
            if (error.isEmpty() && !body["nolyric"].toBool() && !body["uncollected"].toBool()) {
                auto doc = WebSongFormats::lrc(body["lrc"].toObject()["lyric"].toString(), "netease", {},
                                               body["tlyric"].toObject()["lyric"].toString());
                if (!doc.isEmpty()) {
                    doc["sourceTrackId"] = id;
                    done(doc, {});
                    return;
                }
            }
            networkLyrics(ids, failed || !error.isEmpty(), done);
        },
        m_lyricJob);
}

void WebSongInfo::details(const QString &id, const QString &operation, const QJsonArray &args, Reply done) {
    if (operation == "wiki") {
        if (id.isEmpty()) {
            done(WebSongFormats::wiki({}), {});
            return;
        }
        netease("song/play/about/block/page", {{"songId", id}}, [done](QJsonValue body, QString error) {
            const auto blocks = body.toObject()["data"].toObject()["blocks"];
            if (!blocks.isArray() && error.isEmpty()) {
                error = NetworkError;
            }
            done(WebSongFormats::wiki(blocks.toArray()), error);
        });
        return;
    }
    const bool replies = operation == "commentReplies";
    if (id.isEmpty()) {
        done(WebSongFormats::comments({}, replies, {}), {});
        return;
    }
    const auto previous = args.at(replies ? 1 : 2).toString();
    const auto thread = "R_SO_4_" + id;
    QString path;
    QUrlQuery query;
    if (replies) {
        const auto parent = WebSongFormats::number(args.at(0));
        const auto time = WebSongFormats::number(args.at(1));
        if (parent.isEmpty()) {
            done({}, QStringLiteral("评论编号无效"));
            return;
        }
        path = "resource/comment/floor/get";
        query = QUrlQuery{{"threadId", thread},
                          {"parentCommentId", parent},
                          {"limit", "20"},
                          {"time", time.isEmpty() ? "-1" : time}};
    } else {
        const auto page = args.at(1).toInt(-1);
        if (page < 0 || page > 100000 || previous.size() > 512) {
            done({}, QStringLiteral("评论页码无效"));
            return;
        }
        const bool hot = args.at(0) == "hot";
        const auto initial = hot ? "normalHot#0" : "0";
        path = "v2/resource/comments";
        query = QUrlQuery{{"threadId", thread},
                          {"pageNo", QString::number(page + 1)},
                          {"pageSize", "20"},
                          {"showInner", "true"},
                          {"sortType", hot ? "2" : "3"},
                          {"cursor", previous.isEmpty() ? initial : previous}};
    }
    netease(path, query, [replies, previous, done](QJsonValue body, QString error) {
        const auto page = body.toObject()["data"].toObject();
        if (!page["comments"].isArray() && error.isEmpty()) {
            error = NetworkError;
        }
        done(WebSongFormats::comments(page, replies, previous), error);
    });
}
