#include "RehearsalBand.h"
#include "MusicPlayer.h"
#include "RehearsalController.h"
#include "RehearsalFiles.h"
#include <QDateTime>
#include <QJsonArray>
#include <QUrl>
#include <QUuid>
#include <utility>

using namespace RehearsalFiles;

namespace {
struct Part {
    const char *id;
    const char *label;
};
constexpr Part parts[] = {{"vocals", "人声"},  {"drums", "鼓"},      {"bass", "贝斯"},
                          {"piano", "钢琴"},   {"guitar", "吉他"},   {"other", "其他乐器"},
                          {"strings", "弦乐"}, {"violin", "小提琴"}, {"cello", "大提琴"}};

bool audible(const QString &id, const QString &mix) {
    return mix == "vocals" ? id == "vocals" : mix != "noDrums" || id != "drums";
}

// Activity is a sorted list of non-overlapping [start, end) ranges in ms.
bool activeAt(const QJsonArray &ranges, double position) {
    qsizetype lo = 0, hi = ranges.size();
    while (lo < hi) {
        const auto mid = (lo + hi) / 2;
        const auto span = ranges.at(mid).toArray();
        if (span.size() != 2) {
            return false;
        }
        if (position < span.at(0).toDouble()) {
            hi = mid;
        } else if (position >= span.at(1).toDouble()) {
            lo = mid + 1;
        } else {
            return true;
        }
    }
    return false;
}
} // namespace

RehearsalBand::RehearsalBand(Host *host, RehearsalController *room)
    : m_host(host), m_room(room), m_player(room->m_player) {
    m_refresh.setSingleShot(true);
    // Let a window move/resize and its accompanying visibility change settle
    // before emitting an update. Never restart the timer on every player tick.
    m_refresh.setInterval(15);
    connect(&m_refresh, &QTimer::timeout, this, [this] { refresh(); });
    m_clock.setInterval(150);
    connect(&m_clock, &QTimer::timeout, this, [this] { refresh(true); });
    // Coalesce related track/queue changes. Until opted in, only the first
    // actual playback and changes to the discovery marker need our attention.
    auto schedule = [this] {
        if (!m_refresh.isActive() && (m_enabled || ((m_probe || !m_watcher) && playing()))) {
            m_refresh.start();
        }
    };
    connect(m_player, &MusicPlayer::changed, this, schedule);
    connect(m_player, &MusicPlayer::loadingChanged, this, schedule);
    connect(m_room, &RehearsalController::changed, this, schedule);
    connect(host, &Host::invalidated, this, schedule);
    schedule();
}

void RehearsalBand::watch() {
    if (!m_watcher) {
        m_watcher = std::make_unique<QFileSystemWatcher>();
        connect(m_watcher.get(), &QFileSystemWatcher::directoryChanged, this, [this] { discover(false); });
        discover(true);
    }
}

void RehearsalBand::discover(bool initial) {
    // The desktop pet owns the marker. A missing or stale marker must never
    // launch it, poll the socket, or reconnect over a different player.
    const auto dir = QDir(root()).exists() ? root() : home();
    if (!m_watcher->directories().contains(dir)) {
        if (!m_watcher->directories().isEmpty()) {
            m_watcher->removePaths(m_watcher->directories());
        }
        m_watcher->addPath(dir);
    }
    const auto modified = [](const QString &name) -> qint64 {
        const QFileInfo marker(root() + '/' + name);
        return marker.isFile() && !marker.isSymLink() ? marker.lastModified().toMSecsSinceEpoch() : -1;
    };
    const auto ready = modified("band-ready");
    if (ready != m_readyMarker) {
        m_readyMarker = ready;
        if (!initial && ready >= 0 && m_room->m_opened && m_room->band()) {
            m_room->connectBand(false);
        }
    }
    const auto stamp = modified("auto-band");
    if (stamp != m_marker) {
        m_marker = stamp;
        m_probe = stamp >= 0 && !m_room->connected();
        if (m_probe && playing()) {
            m_refresh.start();
        }
    }
}

void RehearsalBand::setEnabled(bool enabled) {
    m_enabled = enabled;
    m_probe = false;
    if (enabled) {
        m_refresh.start();
    } else {
        m_refresh.stop();
        suspend();
        m_key.clear();
        m_activity = {};
    }
}

void RehearsalBand::windowChanged() {
    // While playing the next clock tick will include the new geometry. A
    // paused session has no polling timer, so coalesce window changes instead.
    if (!m_session.isEmpty() && !m_clock.isActive()) {
        m_lastPosition = -1;
        m_refresh.start();
    }
}

void RehearsalBand::cancelAnalysis() {
    if (m_source) {
        m_source->cancel();
    }
    if (!m_job.isEmpty()) {
        // A progress snapshot covers only the decoded prefix. It must never be
        // considered a reusable, whole-song result after preemption.
        m_activity = {};
        const auto job = std::exchange(m_job, QString());
        // The worker may already have handed off a temporary result.
        m_cancelled.prepend(job);
        if (m_cancelled.size() > 16) {
            m_cancelled.removeLast();
        }
        m_room->m_engine.submit({{"type", "analysis.cancel"}, {"job", job}});
    }
    m_copy.reset();
}

void RehearsalBand::suspend() {
    m_clock.stop();
    cancelAnalysis();
    if (!m_session.isEmpty() && m_room->connected()) {
        m_room->notifyBand(
            {{"type", "mix.changed"}, {"job", m_session}, {"automatic", true}, {"enabled", false}});
    }
    m_session.clear();
    m_lastPosition = -1;
}

bool RehearsalBand::playing() const {
    const auto &state = m_player->state;
    return state["playing"].toBool() && !state["buffering"].toBool() && !m_player->loading &&
           !m_player->failed && !m_player->mixTicket;
}

QString RehearsalBand::currentKey() const {
    const auto &track = m_player->current;
    auto key =
        m_room->modelId() + '/' + PlaybackQueue::identity(track) + '/' + track["fingerprint"].toString();
    if (track["provider"] == "local") {
        return key + '/' + track["url"].toString();
    }
    return key + '/' + QString::number(m_host->epoch) + '/' + m_player->quality +
           (m_player->alternative ? "/alternate" : "/direct");
}

void RehearsalBand::refresh(bool tick) {
    const bool moving = playing();
    if (moving) {
        watch();
    }
    if (m_probe && moving) {
        m_probe = false;
        m_room->connectBand(true);
    }
    if (!m_enabled || !m_room->connected()) {
        return;
    }
    if (m_player->current.isEmpty() || m_player->trial || m_player->previewRequested || m_player->failed) {
        suspend();
        m_key.clear();
        m_activity = {};
        return;
    }
    const auto key = currentKey();
    const auto mix = m_room->queueMix();
    if (key != m_key || mix != m_mix || m_room->ready() || m_room->m_busy) {
        suspend();
        if (key != m_key) {
            m_activity = {};
        }
        m_key = key;
        m_mix = mix;
        if (m_room->ready() || m_room->m_busy) {
            return;
        }
    }
    // Never analyse a paused cold start, a buffering replacement, or a future
    // queue item. In continuous mode use the recording that was actually loaded.
    if (m_session.isEmpty()) {
        if (!moving) {
            return;
        }
        m_session = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (m_mix != "off") {
            m_activity = m_room->m_queue.currentActivity();
        } else if (const auto cached = m_room->cachedBandActivity(); !cached.isEmpty()) {
            m_activity = cached;
        }
        announce();
        if (m_mix == "off" && m_activity.isEmpty()) {
            prepare();
        }
    }
    if (tick || moving != m_clock.isActive() ||
        m_lastMuted != (m_player->state["volume"].toDouble(1.) <= 0) ||
        (!moving && m_lastPosition != m_player->state["position"].toDouble())) {
        sync(moving);
    }
    if (moving && !m_clock.isActive()) {
        m_clock.start();
    } else if (!moving) {
        m_clock.stop();
    }
}

void RehearsalBand::prepare() {
    const auto &track = m_player->current;
    if (track["provider"] == "local") {
        const QUrl url(track["url"].toString());
        const QFileInfo file(url.toLocalFile());
        if (url.isLocalFile() && file.isFile() && file.isReadable()) {
            submit(file.absoluteFilePath());
        }
        return;
    }
    if (!m_source) {
        m_source = std::make_unique<RehearsalSource>(m_host, m_room->m_player);
    }
    m_source->prepare([this](auto copy, const QString &) {
        if (copy && currentKey() == m_key && m_room->queueMix() == "off") {
            m_copy = copy;
            submit(*copy);
        }
    });
}

void RehearsalBand::submit(const QString &path) {
    m_job = m_session;
    m_room->m_engine.submit({{"type", "analysis.start"},
                             {"job", m_job},
                             {"path", path},
                             {"title", m_player->current["title"]},
                             {"options", QJsonObject{{"mode", "mix"},
                                                     {"model", m_room->modelId()},
                                                     {"purpose", "band"},
                                                     {"cache", false},
                                                     {"background", true}}}});
}

bool RehearsalBand::receive(const QJsonObject &event) {
    const auto job = event["job"].toString();
    if (job.isEmpty() || (job != m_job && !m_cancelled.contains(job))) {
        return false;
    }
    const bool applicable = job == m_job && currentKey() == m_key && m_room->queueMix() == "off" &&
                            !m_player->trial && !m_player->previewRequested && !m_player->failed;
    if (event["type"] == "analysis.progress" && applicable && event["activity"].isObject()) {
        m_activity = event["activity"].toObject();
        sync(playing());
        return true;
    }
    if (event["type"] != "analysis.ready" && event["type"] != "analysis.error") {
        return true;
    }
    const bool current = job == m_job;
    m_cancelled.removeOne(job);
    if (current) {
        m_copy.reset();
        m_job.clear();
        m_activity = {};
    }
    if (event["type"] == "analysis.ready") {
        const auto path = manifestPath(event["manifest"].toString());
        const auto data = readObject(path);
        if (data["purpose"] == "band" && !data["cache"].toBool()) {
            clearTemporary(path);
            if (applicable && data["version"] == 1 && data["model"] == m_room->modelId() &&
                data["durationMs"].toDouble() > 0 && data["startMs"].toDouble() == 0) {
                m_activity = data["activity"].toObject();
                announce();
            }
        }
    }
    if (applicable) {
        sync(playing());
    }
    return true;
}

void RehearsalBand::announce() {
    QJsonArray tracks;
    for (const auto &part : parts) {
        const auto id = QString::fromUtf8(part.id);
        if ((id == "strings" || id == "violin" || id == "cello") && !m_activity.contains(id)) {
            continue;
        }
        tracks.append(QJsonObject{
            {"id", id}, {"label", QString::fromUtf8(part.label)}, {"gain", audible(id, m_mix) ? 1 : 0}});
    }
    m_room->notifyBand({{"type", "mix.changed"},
                        {"job", m_session},
                        {"enabled", true},
                        {"automatic", true},
                        {"leadId", "vocals"},
                        {"tracks", tracks}});
}

void RehearsalBand::sync(bool moving) {
    m_lastPosition = m_player->state["position"].toDouble();
    m_lastMuted = m_player->state["volume"].toDouble(1.) <= 0;
    QJsonArray active;
    if (moving && !m_lastMuted) {
        for (auto it = m_activity.constBegin(); it != m_activity.constEnd(); ++it) {
            const QString id = it.key().startsWith("voice_") ? QStringLiteral("vocals") : it.key();
            if (audible(id, m_mix) && !active.contains(id) &&
                activeAt(it.value().toArray(), m_lastPosition)) {
                active.append(id);
            }
        }
    }
    m_room->notifyBand({{"type", "playback.sync"},
                        {"job", m_session},
                        {"positionMs", m_lastPosition},
                        {"playing", moving},
                        {"muted", m_lastMuted},
                        {"rate", m_player->state["rate"].toDouble(1.)},
                        {"active", active}});
}
