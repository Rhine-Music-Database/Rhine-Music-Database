#include "RehearsalSource.h"
#include "AppleTransitionMedia.h"
#include "MusicPlayer.h"
#include "PlaybackConnection.h"
#include "PlaybackSourcePolicy.h"
#include "storage/AudioCacheStore.h"
#include <QFileInfo>
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QtConcurrentRun>
#include <utility>

namespace {
// 播放服务独占缓存索引。即使任务已取消或界面已销毁，迟到的命中也要归还。
struct ServiceFile {
    QPointer<PlaybackConnection> connection;
    QString lease;
    QString path;
    ~ServiceFile() {
        if (connection && !lease.isEmpty()) {
            connection->request("audioCache.releaseRehearsal", {{"lease", lease}},
                                [](QJsonObject, QString) {});
        }
    }
};
}

RehearsalSource::RehearsalSource(Host *host, MusicPlayer *player, QObject *parent)
    : QObject(parent), m_host(host), m_player(player), m_api(host) {
    connect(player, &MusicPlayer::changed, this, &RehearsalSource::checkCurrent);
    connect(host, &Host::invalidated, this, &RehearsalSource::checkCurrent);
}

RehearsalSource::~RehearsalSource() {
    cancel();
}

void RehearsalSource::cancel() {
    if (m_cancelled) {
        m_cancelled->store(true);
        m_cancelled.reset();
    }
    m_reply = {};
}

void RehearsalSource::complete(File file, QString error) {
    auto reply = std::move(m_reply);
    cancel();
    if (reply) {
        reply(std::move(file), std::move(error));
    }
}

void RehearsalSource::checkCurrent() {
    if (!m_cancelled) {
        return;
    }
    bool allowed = m_track == PlaybackQueue::identity(m_player->current);
    if (m_continuous && m_player->mode != "shuffle" && m_player->continuousMix != "off") {
        const auto &queue = m_player->queue;
        allowed |= m_track == PlaybackQueue::identity(queue.at(queue.nextIndex(m_player->mode)));
    }
    if (m_epoch != m_host->epoch || !allowed || m_player->trial || m_player->previewRequested ||
        (m_player->analysisBlocked && m_track == PlaybackQueue::identity(m_player->current)) ||
        (m_continuous && (m_player->mode == "shuffle" || m_player->continuousMix == "off"))) {
        complete({}, QStringLiteral("曲目或账号已变化，已停止准备音频"));
    }
}

void RehearsalSource::prepare(Reply callback) {
    start(m_player->current, false, std::move(callback));
}

void RehearsalSource::prepare(const QJsonObject &track, Reply callback) {
    start(track, true, std::move(callback));
}

void RehearsalSource::start(const QJsonObject &track, bool continuous, Reply callback) {
    cancel();
    m_continuous = continuous;
    const auto provider = track["provider"].toString();
    const auto id = track["id"].toString();
    if (m_player->trial || m_player->previewRequested || PlaybackSourcePolicy::isTrialPlayback(track)) {
        callback({}, QStringLiteral("试听片段无法拆谱，请切换到可完整播放的歌曲"));
        return;
    }
    const bool current = PlaybackQueue::identity(track) == PlaybackQueue::identity(m_player->current);
    if (provider.isEmpty() || provider == "local" || id.isEmpty() || (current && m_player->analysisBlocked) ||
        PlaybackSourcePolicy::analysisBlocked(track)) {
        callback({}, QStringLiteral("此歌曲无法用于排练，请切换到可完整播放的歌曲"));
        return;
    }
    const auto cancelled = std::make_shared<std::atomic_bool>(false);
    m_cancelled = cancelled;
    m_reply = std::move(callback);
    m_epoch = m_host->epoch;
    m_track = PlaybackQueue::identity(track);
    const bool alternative = m_player->alternative;
    const auto quality = PlaybackSourcePolicy::quality(provider, m_player->quality);
    const auto preferred = current && !m_player->actualQuality.isEmpty() ? m_player->actualQuality : quality;
    if (auto *connection = m_host->playbackConnection()) {
        const auto epoch = connection->snapshot()["accountEpoch"].toInt(-1);
        connection->request("audioCache.acquireRehearsal",
                            {{"provider", provider},
                             {"trackId", id},
                             {"quality", preferred},
                             {"alternative", alternative},
                             {"epoch", epoch}},
                            [source = QPointer(this), remote = QPointer(connection), cancelled, track,
                             quality, alternative, epoch](QJsonObject result, QString error) {
                                auto file = std::make_shared<ServiceFile>();
                                file->connection = remote;
                                file->lease = result["lease"].toString();
                                file->path = result["path"].toString();
                                if (!source || cancelled->load()) {
                                    return;
                                }
                                source->checkCurrent();
                                if (!source || cancelled->load()) {
                                    return;
                                }
                                if (!remote || remote->snapshot()["accountEpoch"].toInt(-1) != epoch) {
                                    source->complete({}, QStringLiteral("播放服务或账号已变化，请重试"));
                                    return;
                                }
                                const QFileInfo info(file->path);
                                if (error.isEmpty() && !file->lease.isEmpty() && info.isAbsolute() &&
                                    info.isFile() && info.isReadable() && !info.isSymLink() &&
                                    info.size() > 0) {
                                    source->complete(File(file, &file->path), {});
                                    return;
                                }
                                source->download(track, quality, alternative);
                            });
        return;
    }
    if (const auto store = m_host->audioCacheStore()) {
        if (auto pin = store->pinForAnalysis(provider, id, preferred, alternative)) {
            complete(File(pin, &pin->filePath()), {});
            return;
        }
    }
    download(track, quality, alternative);
}

void RehearsalSource::download(const QJsonObject &track, const QString &quality, bool alternative) {
    const auto cancelled = m_cancelled;
    const auto provider = track["provider"].toString();
    const auto &registry = ProviderRegistry::instance();
    const auto policy = registry.mediaPolicy(provider);
    const auto userAgent = registry.mediaUserAgent(provider);
    m_api.provider = provider;
    m_api.call(
        "playback", {track, quality, alternative},
        [this, cancelled, policy, userAgent, alternative](MusicReply result) {
            checkCurrent();
            if (cancelled->load()) {
                return;
            }
            const auto audio = result.value.toObject();
            const QUrl url(audio["url"].toString());
            const auto allows = [policy, alternative](const QUrl &candidate) {
                return candidate.isValid() && candidate.userInfo().isEmpty() &&
                       PlaybackSourcePolicy::allowsMediaEndpoint(candidate, alternative, policy);
            };
            if (!result.ok() || !allows(url) || PlaybackSourcePolicy::isTrialPlayback(audio) ||
                PlaybackSourcePolicy::analysisBlocked(audio)) {
                complete({}, QStringLiteral("无法获取允许分析的完整音频，请检查登录状态或播放本地歌曲"));
                return;
            }
            auto *watcher = new QFutureWatcher<File>(this);
            connect(watcher, &QFutureWatcher<File>::finished, this, [this, watcher, cancelled] {
                watcher->deleteLater();
                if (cancelled->load()) {
                    return;
                }
                checkCurrent();
                if (!cancelled->load()) {
                    const auto file = watcher->result();
                    complete(file, file ? QString() : QStringLiteral("音频准备失败，请重试或播放本地歌曲"));
                }
            });
            watcher->setFuture(QtConcurrent::run([url, allows, userAgent, cancelled] {
                QNetworkAccessManager network;
                return AppleTransitionMedia::copy(network, url, allows, 60000, *cancelled, userAgent);
            }));
        },
        [cancelled] { return !cancelled->load(); });
}
