#include "RehearsalSource.h"
#include "AppleTransitionMedia.h"
#include "MusicPlayer.h"
#include "PlaybackSourcePolicy.h"
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QtConcurrentRun>
#include <utility>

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
    const auto &registry = ProviderRegistry::instance();
    if (m_player->trial || m_player->previewRequested) {
        callback({}, QStringLiteral("试听片段无法拆谱，请切换到可完整播放的歌曲"));
        return;
    }
    if (provider.isEmpty() || provider == "local" || track["id"].toString().isEmpty() ||
        !registry.capability(provider, "rehearsalAnalysis", false)) {
        callback({}, QStringLiteral("该音源尚未开放分析，请更新音源插件或播放本地歌曲"));
        return;
    }
    const auto cancelled = std::make_shared<std::atomic_bool>(false);
    m_cancelled = cancelled;
    m_reply = std::move(callback);
    m_epoch = m_host->epoch;
    m_track = PlaybackQueue::identity(track);
    const auto policy = registry.mediaPolicy(provider);
    const auto userAgent = registry.mediaUserAgent(provider);
    const bool alternative = m_player->alternative;
    const auto quality = PlaybackSourcePolicy::quality(provider, m_player->quality);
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
            // 单曲可收紧来源授权。仅缺省时继承，显式 null 和非布尔值均不允许。
            const auto permission = audio.value("rehearsalAnalysis");
            if (!result.ok() || !allows(url) || PlaybackSourcePolicy::isTrialPlayback(audio) ||
                (!permission.isUndefined() && !permission.toBool())) {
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
