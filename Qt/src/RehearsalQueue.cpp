#include "RehearsalQueue.h"
#include "MusicPlayer.h"
#include "RehearsalFiles.h"
#include <QDateTime>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <utility>

using namespace RehearsalFiles;

RehearsalQueue::RehearsalQueue(Host *host, MusicPlayer *player)
    : m_host(host), m_player(player), m_source(host, player) {
    // Coalesce queue/index/track changes. During selection the index can change
    // before the track, and a provider callback can itself publish a snapshot.
    m_refresh.setSingleShot(true);
    connect(&m_refresh, &QTimer::timeout, this, &RehearsalQueue::refresh);
    auto schedule = [this] {
        if (!m_shutdown && (m_player->continuousMix != "off" || busy() || !m_status.isEmpty())) {
            m_refresh.start();
        }
    };
    connect(player, &MusicPlayer::changed, this, schedule);
    connect(host, &Host::invalidated, this, schedule);
    schedule();
}

void RehearsalQueue::setModelId(const QString &model) {
    // The room allows changes only while both continuous presets are off.
    // Clear now even when the delayed "off" refresh has not run yet.
    if (m_modelId != model) {
        clear();
        m_modelId = model;
    }
}

QJsonObject RehearsalQueue::currentActivity() const {
    return m_results.value(key(m_player->current)).activity;
}

QString RehearsalQueue::key(const QJsonObject &track) const {
    if (track.isEmpty()) {
        return {};
    }
    auto id = m_modelId + '/' + PlaybackQueue::identity(track) + '/' + track["fingerprint"].toString();
    if (track["provider"] == "local") {
        const QFileInfo source(QUrl(track["url"].toString()).toLocalFile());
        return id + '/' + source.absoluteFilePath() + '/' + QString::number(source.size()) + '/' +
               QString::number(source.lastModified().toMSecsSinceEpoch());
    }
    return id + '/' + QString::number(m_host->epoch) + '/' + m_player->quality +
           (m_player->alternative ? "/alternate" : "/direct");
}

void RehearsalQueue::finish(bool cancel) {
    const auto job = std::exchange(m_job, QString());
    if (std::exchange(m_submitted, false) && cancel) {
        emit analysisRequested({{"type", "analysis.cancel"}, {"job", job}});
    }
    m_source.cancel();
    m_copy.reset();
    m_jobKey.clear();
    m_stage.clear();
    m_jobProgress = 0;
}

void RehearsalQueue::clear() {
    finish(true);
    for (const auto &result : std::as_const(m_results)) {
        // The service keeps the active WAV open across an interface restart.
        if (!m_shutdown || !m_host->playbackConnection() || result.manifest != m_player->mixManifest) {
            clearTemporary(result.manifest);
        }
    }
    m_results.clear();
    m_error.clear();
    m_errorKey.clear();
}

void RehearsalQueue::stop() {
    m_refresh.stop();
    clear();
    updateStatus({}, 0);
}

void RehearsalQueue::shutdown() {
    if (m_shutdown) {
        return;
    }
    m_shutdown = true;
    m_refresh.stop();
    if (!m_host->playbackConnection() && !m_player->mixManifest.isEmpty()) {
        m_host->mediaControl("stop");
    }
    clear();
}

bool RehearsalQueue::owns(const QString &manifest) const {
    return manifest == m_player->mixManifest ||
           std::any_of(m_results.cbegin(), m_results.cend(),
                       [&](const auto &result) { return manifest == result.manifest; });
}

void RehearsalQueue::updateStatus(const QString &message, double progress) {
    if (message != m_status || m_progress != progress) {
        m_status = message;
        m_progress = progress;
        emit changed();
    }
}

void RehearsalQueue::refresh() {
    const auto mix = m_player->continuousMix;
    const auto current = m_player->current;
    if (mix == "off" || m_player->mode == "shuffle" || current.isEmpty()) {
        clear();
        updateStatus({}, 0);
        return;
    }
    if (m_player->trial || m_player->previewRequested) {
        clear();
        updateStatus(QStringLiteral("试听片段无法分轨，请切回原声或播放完整歌曲"), 0);
        return;
    }
    const auto &queue = m_player->queue;
    const auto next = queue.at(queue.nextIndex(m_player->mode));
    const auto here = key(current);
    const auto ahead = key(next);
    // A replacement GUI has no in-memory results. Revalidate the service's
    // active session so switching presets need not rerun the separator.
    if (m_results.isEmpty() && !m_player->mixManifest.isEmpty()) {
        const auto session = manifestPath(m_player->mixManifest);
        if (!session.isEmpty()) {
            remember(here, session);
        }
    }
    for (auto it = m_results.begin(); it != m_results.end();) {
        // A source preference can change the cache key without stopping playback.
        const bool inUse = !m_player->mixTicket && it->manifest == m_player->mixManifest;
        if (it.key() == here || it.key() == ahead || inUse) {
            ++it;
        } else {
            clearTemporary(it->manifest);
            it = m_results.erase(it);
        }
    }

    // A prefetched job becomes the current job without cancelling or restarting.
    // Never deliver a future song just because it finished early.
    const auto ticket = m_player->mixTicket;
    const bool waiting = ticket != 0 || m_player->failed;
    const auto target = waiting ? here : (ahead == here ? QString() : ahead);
    const auto track = waiting ? current : next;
    const auto label = (waiting ? QStringLiteral("当前曲 · ") : QStringLiteral("下一首 · ")) +
                       track["title"].toString() + QStringLiteral("  ");
    // A preset switch may reuse the current recording while the next one is in flight.
    if (busy() && m_jobKey != target && !(ticket && m_jobKey == ahead && m_results.contains(here))) {
        finish(true);
    }
    if (m_errorKey != target && m_errorKey != ahead) {
        m_error.clear();
        m_errorKey.clear();
    }
    if (m_player->failed) {
        finish(true);
        m_errorKey = here;
        m_error = m_player->status.isEmpty() ? QStringLiteral("载入分轨失败") : m_player->status;
    }
    if (!target.isEmpty() && m_errorKey == target) {
        updateStatus(label + m_error, 0);
        return;
    }
    if (ticket && m_results.contains(here)) {
        const auto dir = QFileInfo(m_results[here].manifest).dir();
        const auto path = continuousFile(dir.filePath(mix + ".wav"), mix);
        if (!path.isEmpty()) {
            m_player->provideContinuousMix(ticket, path);
            if (m_player->mixTicket == ticket) {
                finish(true);
                m_errorKey = here;
                m_error = QStringLiteral("分轨载入失败，请重试或切回原声");
                updateStatus(label + m_error, 0);
            }
            return;
        }
        clearTemporary(m_results.take(here).manifest);
        if (busy() && m_jobKey != here) {
            finish(true);
        }
    }
    const auto note = mix == "vocals" && m_results.value(here).instrumental
                          ? QStringLiteral("当前曲未检测到人声，清唱可能无声。")
                          : QString();
    if (target.isEmpty()) {
        updateStatus(note + (ahead == here ? QStringLiteral("当前曲已就绪，循环时复用分轨")
                                           : QStringLiteral("当前曲已就绪，已到队尾")),
                     1);
        return;
    }
    if (m_results.contains(target)) {
        updateStatus(note + label + QStringLiteral("已就绪"), 1);
        return;
    }
    if (!busy()) {
        start(track, target);
    }
    if (busy()) {
        updateStatus(note + label + m_stage, m_jobProgress);
    }
}

void RehearsalQueue::start(const QJsonObject &track, const QString &id) {
    m_job = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_jobKey = id;
    m_stage = QStringLiteral("准备音频");
    const auto title = track["title"].toString();
    if (track["provider"] == "local") {
        const QUrl url(track["url"].toString());
        const QFileInfo file(url.toLocalFile());
        if (!url.isLocalFile() || !file.isFile() || !file.isReadable()) {
            fail(QStringLiteral("无法读取本地音频"));
            return;
        }
        submit(file.absoluteFilePath(), title);
        return;
    }
    m_source.prepare(track, [this, title](auto copy, const QString &error) {
        if (!copy) {
            fail(error);
            return;
        }
        m_copy = copy;
        submit(*copy, title);
    });
}

void RehearsalQueue::submit(const QString &path, const QString &title) {
    m_stage = QStringLiteral("正在分轨");
    m_submitted = true;
    emit analysisRequested({{"type", "analysis.start"},
                            {"job", m_job},
                            {"path", path},
                            {"title", title},
                            {"options", QJsonObject{{"mode", "mix"},
                                                    {"model", m_modelId},
                                                    {"purpose", "continuous"},
                                                    {"cache", false},
                                                    {"background", m_jobKey != key(m_player->current)}}}});
    m_refresh.start();
}

void RehearsalQueue::fail(const QString &message) {
    m_error = message.isEmpty() ? QStringLiteral("分轨失败，请重试") : message;
    m_errorKey = m_jobKey;
    finish(false);
    m_refresh.start();
}

void RehearsalQueue::retry() {
    if (!failed() || m_player->continuousMix == "off" || m_player->mode == "shuffle") {
        return;
    }
    const auto failedManifest = m_results.take(m_errorKey).manifest;
    m_errorKey.clear();
    m_error.clear();
    if (m_player->failed) {
        m_player->setContinuousMix(m_player->continuousMix);
    }
    clearTemporary(failedManifest);
    m_refresh.start();
}

QString RehearsalQueue::remember(const QString &id, const QString &path) {
    const auto data = readObject(path);
    const auto dir = QFileInfo(path).dir();
    if (data["model"].toString("demucs") != m_modelId) {
        return QStringLiteral("分轨模型与选择不符，请检查分析组件");
    }
    if (data["version"] != 1 || data["purpose"] != "continuous" || data["cache"].toBool(true) ||
        data["startMs"].toDouble(-1) != 0 || data["leadInMs"].toDouble(-1) != 0 ||
        data["durationMs"].toDouble() <= 0 ||
        continuousFile(dir.filePath("vocals.wav"), "vocals").isEmpty() ||
        continuousFile(dir.filePath("noDrums.wav"), "noDrums").isEmpty()) {
        return QStringLiteral("连续分轨结果无效，请重试");
    }
    m_results.insert(id, {path, data["vocalState"] == "instrumental", data["activity"].toObject()});
    return {};
}

bool RehearsalQueue::receive(const QJsonObject &event) {
    if (!m_submitted || event["job"] != m_job) {
        return false;
    }
    const auto type = event["type"].toString();
    if (type == "analysis.progress") {
        m_stage = event["stage"].toString();
        m_jobProgress = std::clamp(event["progress"].toDouble(), 0., 1.);
    } else if (type == "analysis.error") {
        fail(event["message"].toString());
        return true;
    } else if (type == "analysis.ready") {
        const auto path = manifestPath(event["manifest"].toString());
        const auto error = remember(m_jobKey, path);
        if (!error.isEmpty()) {
            clearTemporary(path);
            fail(error);
            return true;
        }
        finish(false);
    } else {
        return true;
    }
    m_refresh.start();
    return true;
}
