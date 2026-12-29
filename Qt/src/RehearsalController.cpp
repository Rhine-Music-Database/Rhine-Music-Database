#include "RehearsalController.h"
#include "RehearsalFiles.h"
#include "AppStorage.h"
#include "MusicPlayer.h"
#include "MvController.h"
#include <QAbstractFileIconProvider>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QDrag>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonDocument>
#include <QMimeData>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <QUuid>
#include <QWindow>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <utility>
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {
using namespace RehearsalFiles;
QString hash(const QString &value) {
    return QCryptographicHash::hash(value.toUtf8(), QCryptographicHash::Sha256).toHex();
}
QString endpoint() {
    return "rhine-pet-v1-" + hash(home()).left(16);
}
// Authenticate the peer before sending the handshake or accepting auto-band settings.
bool sameUser(const QLocalSocket &socket) {
#ifdef Q_OS_LINUX
    struct ucred peer {};
    socklen_t size = sizeof(peer);
    return getsockopt(int(socket.socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &peer, &size) == 0 &&
           size == sizeof(peer) && peer.uid == geteuid();
#elif defined(Q_OS_MACOS)
    uid_t uid;
    gid_t gid;
    return getpeereid(int(socket.socketDescriptor()), &uid, &gid) == 0 && uid == geteuid();
#else
    Q_UNUSED(socket)
    return true;
#endif
}
QSettings settings() {
    return QSettings(root() + "/player.ini", QSettings::IniFormat);
}
QJsonObject analysisSettings(const QVariantMap &values) {
    const auto o = QJsonObject::fromVariantMap(values);
    return {{"mode", o["mode"].toString("mix")},
            {"strings", o["mode"].toString("mix") == "mix" && o["strings"].toBool()},
            {"path", o["path"].toString()},
            {"start", o["start"].toDouble()},
            {"duration", o["duration"].toDouble()},
            {"voices", o["voices"].toInt(4)},
            {"sensitivity", o["sensitivity"].toDouble(.5)},
            {"bpm", o["bpm"].toDouble()},
            {"beat", o["beat"].toDouble(-1.)},
            {"device", o["device"].toString("auto")}};
}
QString inputStamp(const QJsonObject &options) {
    const auto file = QUrl(options["path"].toString());
    if (!file.isLocalFile()) {
        return {};
    }
    const QFileInfo info(file.toLocalFile());
    return QString::number(info.size()) + ":" + QString::number(info.lastModified().toMSecsSinceEpoch());
}
QString resultKey(const QString &song, const QString &model) {
    // The former cache/<song> keys have neither model nor device information.
    return "comparison/" + song + "/" + model;
}
QString exportName(const QString &title) {
    auto name = title.left(65).trimmed();
    name.replace(QRegularExpression(QStringLiteral("[^\\p{L}\\p{N} _.-]")), "_");
    return name.isEmpty() || name.startsWith('.') ? "Polytrack" : name;
}
bool exportableSession(const QString &manifest) {
    return manifestPath(manifest) == manifest && readObject(manifest)["cache"].toBool() &&
           !QFileInfo(manifest).dir().exists(".rhine-temporary");
}

// Start the native drag while the button is still down. Only wait for the
// background copy when the platform requests the actual file URL.
class TrackMimeData final : public QMimeData {
  public:
    TrackMimeData(const QUrl &url, QFuture<bool> copied) : m_copied(std::move(copied)) {
        setUrls({url});
    }

  protected:
    QVariant retrieveData(const QString &type, QMetaType preferred) const override {
        return m_copied.result() ? QMimeData::retrieveData(type, preferred) : QVariant{};
    }

  private:
    QFuture<bool> m_copied;
};

bool matchesModel(const QJsonObject &data, const QString &model, const QJsonObject &options) {
    if (options["mode"] != "mix") {
        return true;
    }
    // Previously cached mixes without a model label came from HTDemucs.
    const auto actual = data["model"].toString("demucs");
    return actual == model && options["strings"].toBool() == data["strings"].toBool() &&
           (options["device"] != "dml" || data["backendLabel"].toString().startsWith("DirectML"));
}
bool vocalId(const QString &id) {
    return id.startsWith("voice_") || id == "vocals";
}
QVariantList chordTimeline(const QJsonArray &chords, double duration) {
    // Chords are optional metadata on the excerpt clock. Never let a malformed
    // entry obscure a valid part of the timeline or make an old mix unplayable.
    QVariantList result;
    double previous = 0;
    for (const auto &item : chords) {
        const auto chord = item.toObject();
        const auto start = chord["startMs"].toDouble(-1);
        const auto end = chord["endMs"].toDouble(-1);
        const auto label = chord["label"].toString();
        const auto bar = chord["bar"].toInt(-1);
        if (start < previous || end <= start || end > duration + 1 || label.isEmpty() || label.size() > 16 ||
            bar < 0) {
            continue;
        }
        result.append(QVariantMap{{"startMs", start},
                                  {"endMs", end},
                                  {"label", label},
                                  {"bar", bar},
                                  {"confidence", std::clamp(chord["confidence"].toDouble(), 0., 1.)}});
        previous = end;
    }
    return result;
}
QString selectedLead(const QJsonObject &data, const QJsonObject &result, const QJsonArray &rows) {
    const auto exists = [&rows](const QString &id) {
        return vocalId(id) && std::any_of(rows.cbegin(), rows.cend(),
                                          [&id](const QJsonValue &row) { return row["id"] == id; });
    };
    const auto selection =
        settings().value("lead/" + data["fingerprint"].toString(), result["leadId"].toString()).toString();
    if (exists(selection)) {
        return selection;
    }
    const auto fallback = data["leadId"].toString();
    return exists(fallback) ? fallback : QString();
}
bool serviceWantsPlayback(const MusicPlayer &player) {
    // During a cold load or a buffer refill the service can intend to play
    // without producing samples yet. Respect a pause requested while loading.
    return player.loading ? player.isPreparingPlayback() : player.playIntent();
}
} // namespace

RehearsalController::RehearsalController(Host *host, MusicPlayer *player, MvController *mv)
    : m_player(player), m_mv(mv), m_source(host, player), m_queue(host, player), m_automatic(host, this) {
    connect(&m_engine, &RehearsalEngine::event, this, &RehearsalController::receive);
    connect(&m_queue, &RehearsalQueue::analysisRequested, this, [this](const QJsonObject &message) {
        if (message["type"] == "analysis.start") {
            m_automatic.cancelAnalysis();
        }
        m_engine.submit(message);
    });
    connect(&m_queue, &RehearsalQueue::changed, this, &RehearsalController::changed);
    m_band = AppStorage::settings().value("rehearsal/band", settings().value("band", true)).toBool();
    m_termsAccepted = AppStorage::settings().value("rehearsal/termsAccepted", false).toBool();
    m_modelId = AppStorage::settings().value("rehearsal/model").toString() == "roformer"
                    ? QStringLiteral("roformer")
                    : QStringLiteral("demucs");
    m_queue.setModelId(m_modelId);
    m_socket.setReadBufferSize(64 * 1024);
    connect(&m_socket, &QLocalSocket::connected, this, [this] {
        if (!sameUser(m_socket)) {
            m_socket.abort();
            return;
        }
        notifyBand({{"type", "hello"}, {"automatic", m_passive}, {"bandOnly", true}});
    });
    connect(&m_socket, &QLocalSocket::readyRead, this, &RehearsalController::readBandMessages);
    connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
        m_hello = false;
        m_automatic.setEnabled(false);
        emit changed();
    });
    m_clock.setInterval(150);
    connect(&m_clock, &QTimer::timeout, this, &RehearsalController::sync);
    connect(&m_audio, &RehearsalAudio::changed, this, &RehearsalController::sync);
    connect(&m_audio, &RehearsalAudio::positionChanged, this, &RehearsalController::updateLine);
    connect(&player->lyrics, &LyricsController::changed, this, [this] {
        if (ready() && m_opened) {
            rebuildLines();
        }
    });
    connect(&m_audio, &RehearsalAudio::pitch, this, [this](double at, double pitch) {
        if (!ready() || !m_audio.playing()) {
            return;
        }
        // Replacing the old take as the playhead advances also permits reviewing a paused line.
        auto it = std::lower_bound(m_trace.begin(), m_trace.end(), at, [](const QVariant &v, double t) {
            return v.toList().first().toDouble() < t;
        });
        if (it != m_trace.end() && it->toList().first().toDouble() < at + 15) {
            it = m_trace.erase(it);
        }
        m_trace.insert(it, QVariant(QVariantList{at, pitch}));
        if (m_trace.size() > 18000) {
            m_trace.removeFirst();
        }
        emit traceChanged();
    });
    connect(m_mv, &MvController::changed, this, [this] {
        m_automatic.windowChanged();
        if (m_stage && !m_mv->enabled()) {
            m_stage = false;
            emit changed();
        }
    });
    connect(player, &MusicPlayer::changed, this, [this] {
        if (!m_opened && m_results.isEmpty() && m_analysisOptions.isEmpty()) {
            return;
        }
        const auto key = songKey();
        if (m_results.isEmpty() ? (!m_analysisOptions.isEmpty() && m_key != key) : m_resultKey != key) {
            discardResults();
        }
        if (!m_opened) {
            return;
        }
        if (queueMix() != "off") {
            m_key = key;
            m_title = m_player->current.value("title").toString();
            m_cover = m_player->current.value("cover").toString();
            if (m_player->current.isEmpty()) {
                m_opened = false;
            }
            emit changed();
            return;
        }
        emit changed();
        if (m_key != key) {
            release(false);
            m_opened = false;
            emit changed();
            return;
        }
        if (ready()) {
            rebuildLines();
            // If a system transport key explicitly restarted the ordinary song, stop the mix.
            if (!serviceWantsPlayback(*m_player)) {
                m_pausedService = true;
            } else if (m_pausedService) {
                release(false);
                m_opened = false;
                emit changed();
            }
        }
    });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        m_automatic.setEnabled(false);
        finishAnalysisRepeat();
        m_queue.shutdown();
        m_socket.flush();
        release(false);
    });
}

RehearsalController::~RehearsalController() {
    m_automatic.setEnabled(false);
    finishAnalysisRepeat();
    m_queue.shutdown();
    m_socket.disconnect(this);
    m_socket.abort();
    release(false);
    discardResults();
}

void RehearsalController::setPlayerWindow(QWindow *window) {
    if (m_playerWindow == window) {
        return;
    }
    if (m_playerWindow) {
        disconnect(m_playerWindow, nullptr, &m_automatic, nullptr);
    }
    m_playerWindow = window;
    if (window) {
        connect(window, &QWindow::xChanged, &m_automatic, &RehearsalBand::windowChanged);
        connect(window, &QWindow::yChanged, &m_automatic, &RehearsalBand::windowChanged);
        connect(window, &QWindow::widthChanged, &m_automatic, &RehearsalBand::windowChanged);
        connect(window, &QWindow::heightChanged, &m_automatic, &RehearsalBand::windowChanged);
        connect(window, &QWindow::visibilityChanged, &m_automatic, &RehearsalBand::windowChanged);
        connect(window, &QWindow::destroyed, &m_automatic, &RehearsalBand::windowChanged);
    }
    m_automatic.windowChanged();
}

QJsonObject RehearsalController::cachedBandActivity() const {
    // Consult completed full-song analyses without loading audio or changing the
    // current rehearsal selection. Online results never outlive their song.
    const auto song = songKey();
    auto result = m_resultKey == song ? m_results.value(m_modelId) : QJsonObject{};
    if (result.isEmpty() && m_player->current.value("provider") == "local") {
        result = QJsonDocument::fromJson(settings().value(resultKey(song, m_modelId)).toByteArray()).object();
    }
    const auto options = result.value("options").toObject();
    if (options["mode"] != "mix" || !options["path"].toString().isEmpty() ||
        options["start"].toDouble() != 0 || options["duration"].toDouble() != 0) {
        return {};
    }
    const auto data = readObject(manifestPath(result["manifest"].toString()));
    if (data["version"] != 1 || !matchesModel(data, m_modelId, options) || data["startMs"].toDouble() != 0 ||
        data["durationMs"].toDouble() <= 0) {
        return {};
    }
    return data["activity"].toObject();
}

void RehearsalController::discardResults() {
    for (const auto &result : std::as_const(m_results)) {
        const auto file = result["manifest"].toString();
        if (file != m_manifest) {
            clearTemporary(file);
        }
    }
    m_results.clear();
    m_resultKey.clear();
    m_analysisOptions = {};
}

void RehearsalController::remember(const QJsonObject &result) {
    const auto previous = m_results.value(m_modelId)["manifest"].toString();
    if (!previous.isEmpty() && previous != m_manifest && previous != result["manifest"].toString()) {
        clearTemporary(previous);
    }
    m_results.insert(m_modelId, result);
}

bool RehearsalController::restoreResult(const QJsonObject &expected) {
    const auto key = resultKey(m_key, m_modelId);
    auto result = m_results.value(m_modelId);
    if (result.isEmpty()) {
        result = QJsonDocument::fromJson(settings().value(key).toByteArray()).object();
    }
    if (result.isEmpty()) {
        return false;
    }
    auto options = result["options"].toObject();
    // Older releases also cached excerpts and alternate recordings under the
    // playing song. An initial open must only resume the song itself.
    if (expected.isEmpty() && (options["mode"] != "mix" || !options["path"].toString().isEmpty() ||
                               options["start"].toDouble() != 0. || options["duration"].toDouble() != 0.)) {
        return false;
    }
    // The user can pin DirectML after an automatic run that already used it.
    // Only treat the two controls as equivalent for a verified DirectML result.
    if (!expected.isEmpty() && expected != options &&
        ((expected["device"] == "dml" && options["device"] == "auto") ||
         (expected["device"] == "auto" && options["device"] == "dml"))) {
        auto requested = options;
        requested["device"] = expected["device"];
        if (requested == expected &&
            readObject(manifestPath(result["manifest"].toString()))["backendLabel"].toString().startsWith(
                "DirectML")) {
            options = requested;
            result["options"] = options;
        }
    }
    if ((!expected.isEmpty() && expected != options) ||
        inputStamp(options) != result["inputStamp"].toString()) {
        return false;
    }
    if (!load(result, ready() && m_analysisOptions == options)) {
        m_results.remove(m_modelId);
        clearTemporary(result["manifest"].toString());
        settings().remove(key);
        m_status = QStringLiteral("缓存已失效，请重新拆谱");
        return false;
    }
    m_resultKey = m_key;
    remember(result);
    return true;
}

void RehearsalController::setTermsAccepted(bool accepted) {
    if (m_termsAccepted != accepted) {
        m_termsAccepted = accepted;
        AppStorage::settings().setValue("rehearsal/termsAccepted", accepted);
        emit changed();
    }
}

void RehearsalController::selectModel(const QString &model, const QVariantMap &values) {
    if (!m_opened || m_compact || m_busy || m_exporting || queueMix() != "off" ||
        (model != "demucs" && model != "roformer") || model == m_modelId) {
        return;
    }
    const auto expected = values.isEmpty() ? m_analysisOptions : analysisSettings(values);
    m_modelId = model;
    m_queue.setModelId(m_modelId);
    AppStorage::settings().setValue("rehearsal/model", model);
    m_status.clear();
    if (!restoreResult(expected)) {
        release(true);
        m_progress = 0;
        m_analysisOptions = expected;
        if (m_status.isEmpty()) {
            m_status = QStringLiteral("尚无此模型在当前设置下的结果，请开始拆谱");
        }
    }
    emit changed();
}

QString RehearsalController::songKey() const {
    const auto &item = m_player->current;
    QString identity = PlaybackQueue::identity(item) + ":" + item["fingerprint"].toString();
    if (item["provider"] == "local") {
        const QFileInfo file(QUrl(item["url"].toString()).toLocalFile());
        identity += ":" + file.absoluteFilePath() + ":" + QString::number(file.size()) + ":" +
                    QString::number(file.lastModified().toMSecsSinceEpoch());
    }
    return hash("polytrack-v4/" + identity);
}

void RehearsalController::resize(bool compact) {
    if (m_compact == compact) {
        return;
    }
    m_compact = compact;
    if (compact && !m_stage) {
        m_audio.setMic(false);
    }
    emit changed();
}

void RehearsalController::open() {
    if (m_compact || m_player->current.isEmpty() || m_opened) {
        return;
    }
    m_opened = true;
    m_key = songKey();
    if (m_key != m_resultKey) {
        discardResults();
    }
    m_title = m_player->current.value("title").toString();
    m_cover = m_player->current.value("cover").toString();
    if (!m_busy && queueMix() == "off") {
        m_status.clear();
        restoreResult(m_analysisOptions);
    }
    if (m_band) {
        connectBand(false);
    }
    emit changed();
}

QString RehearsalController::queueMix() const {
    return m_player->continuousMix;
}

bool RehearsalController::shuffle() const {
    return m_player->mode == "shuffle";
}

bool RehearsalController::queuePlaying() const {
    return serviceWantsPlayback(*m_player);
}

bool RehearsalController::queueWaiting() const {
    return m_player->mixTicket != 0;
}

double RehearsalController::queuePositionMs() const {
    return m_player->state["position"].toDouble();
}

double RehearsalController::queueDurationMs() const {
    return m_player->state["duration"].toDouble();
}

void RehearsalController::setQueueMix(const QString &mix) {
    if (mix == queueMix() || (mix != "off" && mix != "vocals" && mix != "noDrums") ||
        (mix != "off" && (!m_termsAccepted || queueMixLocked() || shuffle()))) {
        return;
    }
    // Set the service gate first so leaving a playing solo never restarts the original.
    m_player->setContinuousMix(mix);
    if (queueMix() != "off") {
        release(true);
    } else {
        m_queue.stop();
    }
    m_status.clear();
    emit changed();
}

void RehearsalController::toggleQueuePlayback() {
    if (queueMix() != "off") {
        m_player->toggle();
    }
}

void RehearsalController::nextQueueTrack() {
    if (queueMix() != "off") {
        m_player->next(1, false, !queuePlaying());
    }
}

void RehearsalController::close() {
    if (m_opened) {
        m_opened = false;
        release(true);
        emit changed();
    }
}

void RehearsalController::stopBand() {
    if (m_band && connected() && !m_sessionJob.isEmpty()) {
        notifyBand({{"type", "mix.changed"}, {"job", m_sessionJob}, {"enabled", false}});
    }
}

void RehearsalController::release(bool restore) {
    m_clock.stop();
    if (!ready()) {
        return;
    }
    const auto position = m_audio.positionMs();
    const bool playing = m_audio.playing();
    m_pausedService = false;
    setStage(false);
    stopBand();
    m_mv->setRehearsalClock({});
    m_audio.clear();
    m_exportable = false;
    m_karaoke = false;
    m_backendLabel.clear();
    m_vocalState.clear();
    m_lead.clear();
    m_tracks = {};
    m_chords.clear();
    emit chordsChanged();
    m_trace.clear();
    m_lines.clear();
    m_document = {};
    m_rawLines = {};
    m_lineIndex = -1;
    m_sessionJob.clear();
    if (std::none_of(m_results.cbegin(), m_results.cend(),
                     [this](const auto &r) { return r["manifest"] == m_manifest; })) {
        clearTemporary(m_manifest);
    }
    m_manifest.clear();
    if (restore && songKey() == m_key) {
        const auto duration = m_player->state["duration"].toDouble();
        if (duration > 0) {
            m_player->seek(position / duration);
        }
        if (playing) {
            m_player->setPaused(false);
        }
    }
    emit tracksChanged();
    emit linesChanged();
    emit lineChanged();
    emit traceChanged();
}

void RehearsalController::connectBand(bool automatic) {
    m_automatic.watch();
    if (m_socket.state() == QLocalSocket::UnconnectedState) {
        m_passive = automatic;
        m_socket.connectToServer(endpoint());
    }
}

void RehearsalController::notifyBand(QJsonObject message) {
    const auto type = message["type"].toString();
    if (type != "hello" && (!connected() || (type != "mix.changed" && type != "playback.sync"))) {
        return;
    }
    if (m_socket.state() == QLocalSocket::ConnectedState && m_socket.bytesToWrite() < 64 * 1024) {
        if (type == "playback.sync") {
            message["stageScreen"] = m_mv->fullscreenScreen();
        }
        if (type != "hello" && m_playerWindow && m_playerWindow->isVisible() &&
            m_playerWindow->windowState() != Qt::WindowMinimized) {
            const auto rect = m_playerWindow->frameGeometry();
            if (rect.isValid()) {
                message["playerRect"] = QJsonObject{
                    {"x", rect.x()}, {"y", rect.y()}, {"width", rect.width()}, {"height", rect.height()}};
            }
        }
        message["v"] = 1;
        m_socket.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
    }
}

void RehearsalController::readBandMessages() {
    // The socket never supplies analysis results or playback commands. Require
    // an explicit notification-only handshake before sharing any band state.
    while (m_socket.canReadLine()) {
        const auto event = QJsonDocument::fromJson(m_socket.readLine()).object();
        if (event["v"] != 1) {
            continue;
        }
        if (event["type"] == "hello" && !connected()) {
            if (!event["bandOnly"].toBool()) {
                m_socket.abort();
                return;
            }
            m_hello = true;
            m_automatic.setEnabled(event["autoBand"].toBool());
            if (ready() && m_band) {
                route();
            }
            emit changed();
        } else if (event["type"] == "band.settings" && connected() && event["autoBand"].isBool()) {
            m_automatic.setEnabled(event["autoBand"].toBool());
        }
    }
    if (m_socket.bytesAvailable() >= m_socket.readBufferSize()) {
        m_socket.abort();
    }
}

void RehearsalController::receive(const QJsonObject &event) {
    const auto type = event["type"].toString();
    const auto job = event["job"].toString();
    if (job.isEmpty() || job != m_job || !m_busy) {
        if (!m_automatic.receive(event) && !m_queue.receive(event) && type == "analysis.ready") {
            // A cancelled job may already have handed off a complete session.
            // A duplicate notification must not remove a result still in use.
            const auto path = manifestPath(event["manifest"].toString());
            if (path != m_manifest && !m_queue.owns(path) &&
                std::none_of(m_results.cbegin(), m_results.cend(),
                             [&](const auto &result) { return result["manifest"] == path; })) {
                clearTemporary(path);
            }
        }
        return;
    }
    if (type == "analysis.progress") {
        m_status = event["stage"].toString();
        m_progress = std::clamp(event["progress"].toDouble(), 0., 1.);
    } else if (type == "analysis.error") {
        fail(event["message"].toString());
        return;
    } else if (type == "analysis.ready") {
        const auto path = manifestPath(event["manifest"].toString());
        if (path.isEmpty()) {
            fail(QStringLiteral("未收到有效的分轨文件"));
            return;
        }
        const auto data = readObject(path);
        const bool keep = !m_copy && data["cache"].toBool();
        m_busy = false;
        m_copy.reset();
        if (!matchesModel(data, m_modelId, m_jobOptions)) {
            clearTemporary(path);
            fail(QStringLiteral("分轨选项与选择不符，请检查分析组件"));
            return;
        }
        const QJsonObject result{{"manifest", path},
                                 {"leadId", event["leadId"]},
                                 {"options", m_jobOptions},
                                 {"inputStamp", inputStamp(m_jobOptions)}};
        if (keep) {
            settings().setValue(resultKey(m_jobKey, m_modelId),
                                QJsonDocument(result).toJson(QJsonDocument::Compact));
        }
        if (songKey() == m_jobKey) {
            if (m_resultKey != m_jobKey) {
                discardResults();
            }
            m_resultKey = m_jobKey;
            remember(result);
            m_analysisOptions = m_jobOptions;
        } else if (!keep) {
            clearTemporary(path);
        }
        if (m_opened && m_jobKey == m_key) {
            if (!load(result)) {
                m_results.remove(m_modelId);
                clearTemporary(path);
                settings().remove(resultKey(m_jobKey, m_modelId));
                fail(QStringLiteral("无法载入分轨文件，请重新开始拆谱"));
                return;
            }
        }
        m_progress = 1;
        m_status = QStringLiteral("拆谱完成");
        finishAnalysisRepeat();
    }
    emit changed();
}

void RehearsalController::fail(const QString &message) {
    m_copy.reset();
    m_status = message;
    m_busy = false;
    m_progress = 0;
    finishAnalysisRepeat();
    emit changed();
}

void RehearsalController::analyze(const QVariantMap &values) {
    if (!m_termsAccepted || !m_opened || m_compact || m_busy || m_exporting || queueMix() != "off") {
        return;
    }
    // A service-side mode change can precede the coalesced queue refresh.
    m_queue.stop();
    m_jobOptions = analysisSettings(values);
    auto options = m_jobOptions;
    if (options["mode"] == "mix") {
        options["model"] = m_modelId;
    }
    auto file = QUrl(options.take("path").toString());
    if (file.isEmpty() && m_player->current.value("provider") == "local") {
        file = QUrl(m_player->current.value("url").toString());
    }
    m_automatic.suspend();
    m_busy = true;
    m_jobKey = m_key;
    m_job = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_status = QStringLiteral("准备音频");
    m_progress = 0;
    emit changed();
    // Acquire repeat only once, after the input passes synchronous validation.
    // A later download completion must not undo a mode selected while waiting.
    const auto beginRepeat = [this, job = m_job] {
        if (m_busy && m_job == job && m_player->mode != "one" && queueMix() == "off" &&
            songKey() == m_jobKey) {
            m_repeatJob = job;
            m_player->setAnalysisRepeat(job, PlaybackQueue::identity(m_player->current));
        }
    };
    if (file.isLocalFile()) {
        const QFileInfo info(file.toLocalFile());
        if (!info.isReadable() || (options["mode"] == "stems" ? !info.isDir() : !info.isFile())) {
            fail(QStringLiteral("请选择可读取的音频或分轨文件夹"));
            return;
        }
        beginRepeat();
        submit(info.absoluteFilePath(), options);
    } else if (options["mode"] == "stems" || !file.isEmpty()) {
        fail(QStringLiteral("请选择本地文件或分轨文件夹"));
    } else {
        m_source.prepare([this, options](auto copy, const QString &error) {
            if (!copy) {
                fail(error);
                return;
            }
            m_copy = copy;
            submit(*copy, options);
        });
        // Trial tracks and unsupported providers fail synchronously. Otherwise
        // protect the current song through both URL resolution and download.
        beginRepeat();
    }
}

void RehearsalController::submit(const QString &path, QJsonObject options) {
    options["cache"] = !m_copy;
    const auto &lyrics = m_player->lyrics;
    m_status = QStringLiteral("准备拆谱");
    m_engine.submit(
        {{"type", "analysis.start"},
         {"job", m_job},
         {"path", path},
         {"title", m_title},
         {"options", options},
         {"lyrics", QJsonObject{{"document", lyrics.rawDocument()}, {"offsetMs", lyrics.offsetMs}}}});
    emit changed();
}

void RehearsalController::finishAnalysisRepeat() {
    if (!m_repeatJob.isEmpty()) {
        m_player->setAnalysisRepeat(std::exchange(m_repeatJob, QString()), {});
    }
}

void RehearsalController::cancel() {
    if (!m_busy) {
        return;
    }
    m_source.cancel();
    m_engine.submit({{"type", "analysis.cancel"}, {"job", std::exchange(m_job, QString())}});
    fail(QStringLiteral("已取消分析"));
}

bool RehearsalController::load(const QJsonObject &result, bool compare) {
    const QString path = manifestPath(result["manifest"].toString());
    const auto data = readObject(path);
    const auto options = result["options"].toObject();
    const auto rows = data["tracks"].toArray();
    if (data["version"].toInt() != 1 || rows.isEmpty() || rows.size() > 64 ||
        !matchesModel(data, m_modelId, options)) {
        return false;
    }
    const auto folder = QFileInfo(path).absolutePath();
    const auto absolute = [&folder](const QString &name) -> QString {
        const QFileInfo f(folder + '/' + name);
        const auto absolute = f.canonicalFilePath();
        return !name.isEmpty() && absolute.startsWith(folder + '/') && f.isFile() ? absolute : QString();
    };
    const auto lead = selectedLead(data, result, rows);
    // A/B switching preserves channel settings only where both models expose that part.
    QHash<QString, QJsonObject> previous;
    if (compare) {
        for (const auto &track : std::as_const(m_tracks)) {
            const auto row = track.toObject();
            previous.insert(row["id"].toString(), row);
        }
        // Voice numbers follow pitch order. A new harmony may move the melody
        // from voice_2 to voice_3, so transfer its mix once, without doubling it.
        if (!lead.isEmpty() && !m_lead.isEmpty() && lead != m_lead) {
            const auto melody = previous.take(m_lead);
            const auto harmony = previous.take(lead);
            previous.insert(lead, melody);
            previous.insert(m_lead, harmony);
        }
    }
    QJsonArray files, model;
    for (const auto &item : rows) {
        auto entry = item.toObject();
        const auto id = entry["id"].toString();
        const auto audio = absolute(entry["audio"].toString());
        const auto midi = absolute(entry["midi"].toString());
        if ((!entry["audio"].toString().isEmpty() && audio.isEmpty()) ||
            (!entry["midi"].toString().isEmpty() && midi.isEmpty())) {
            return false;
        }
        files.append(QJsonObject{{"id", id}, {"audio", audio}, {"midi", midi}});
        entry["audio"] = !audio.isEmpty();
        entry["midi"] = !midi.isEmpty();
        const auto old = previous.value(id);
        entry["useMidi"] = audio.isEmpty() || (!midi.isEmpty() && old["useMidi"].toBool());
        entry["solo"] = old["solo"].toBool();
        entry["mute"] = old["mute"].toBool();
        entry["gain"] = old["gain"].toDouble(1.);
        entry["vocal"] = vocalId(id);
        model.append(entry);
    }
    // A shared recording (piano/drums) and its synthesized children must never play twice.
    for (int i = 0; i < model.size(); ++i) {
        auto row = model[i].toObject();
        if (row["group"].toBool()) {
            const auto id = row["id"].toString();
            QJsonArray combined;
            for (const auto &child : rows) {
                if (child.toObject()["parentId"].toString() == id) {
                    for (const auto &note : child.toObject()["notes"].toArray()) {
                        combined.append(note);
                    }
                }
            }
            row["group"] = !combined.isEmpty();
            row["midi"] = !combined.isEmpty();
            row["useMidi"] = !combined.isEmpty() && previous.value(id)["useMidi"].toBool();
            row["notes"] = combined;
            model[i] = row;
        }
    }
    const auto pos = ready() ? m_audio.positionMs() : m_player->state["position"].toDouble();
    const bool playing = ready() ? m_audio.playing() : serviceWantsPlayback(*m_player);
    const auto rate = compare ? m_audio.rate() : 1.;
    const auto volume = compare ? m_audio.volume() : m_player->state["volume"].toDouble(.75);
    const auto previousA = m_a, previousB = m_b;
    const bool loop = compare && m_looping, original = compare && m_original;
    const bool karaoke = compare && m_karaoke, guide = compare && m_guide;
    const bool harmony = !compare || m_harmony;
    m_automatic.suspend();
    release(false);
    if (!m_audio.load(absolute(data["original"].toString()), files, data["startMs"].toDouble(),
                      data["durationMs"].toDouble(), data["leadInMs"].toDouble())) {
        return false;
    }
    m_tracks = model;
    m_chords = chordTimeline(data["chords"].toArray(), m_audio.durationMs());
    m_analysisOptions = options;
    m_backendLabel = data["backendLabel"].toString();
    m_vocalState = data["vocalState"].toString("uncertain");
    m_lead = lead;
    if (!m_lead.isEmpty()) {
        m_vocalState = "vocals";
    }
    m_manifest = path;
    m_exportable = data["cache"].toBool() && (m_player->current["provider"] == "local" ||
                                              QUrl(options["path"].toString()).isLocalFile());
    m_sessionJob = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_bpm = data["bpm"].toDouble(120.);
    m_a = m_audio.startMs();
    m_b = m_a + m_audio.durationMs();
    m_beat = m_a + data["beat0Ms"].toDouble();
    emit chordsChanged();
    m_original = original;
    m_looping = false;
    m_karaoke = karaoke;
    m_guide = guide;
    m_harmony = harmony;
    m_pausedService = !serviceWantsPlayback(*m_player);
    m_player->setPaused(true);
    m_audio.setVolume(volume);
    m_audio.setRate(rate);
    m_audio.seek(pos >= m_a && pos < m_b ? pos : m_a);
    if (compare && previousA >= m_a && previousB <= m_b && previousB > previousA) {
        selection(previousA, previousB, loop);
    }
    m_mv->setRehearsalClock(
        {[this] { return m_audio.positionMs(); }, [this] { return m_audio.startMs() + m_audio.durationMs(); },
         [this] { return m_audio.rate(); }, [this] { return m_audio.playing(); }, [this] { toggle(); },
         [this](double pos) { m_audio.seek(pos); }, [this] { return m_audio.startMs(); }});
    rebuildLines();
    route();
    m_clock.start();
    if (playing) {
        m_audio.play();
    }
    return true;
}

void RehearsalController::rebuildLines() {
    const auto &lyrics = m_player->lyrics;
    const auto &document = lyrics.document();
    const double offset = document["offsetMs"].toDouble() + lyrics.offsetMs;
    const auto rawLines = lyrics.rawDocument()["lines"].toArray();
    if (document == m_document && rawLines == m_rawLines && offset == m_offset) {
        return;
    }
    m_offset = offset;
    m_document = document;
    m_rawLines = rawLines;
    m_lines.clear();
    const auto rows = document["timing"] == "none" ? QJsonArray{} : document["lines"].toArray();
    static const QRegularExpression placeholder(
        QStringLiteral("^(?:纯音乐(?:，?请欣赏)?|此歌曲为没有填词的纯音乐(?:，?请欣赏)?|暂无歌词|无歌词|"
                       "instrumental|no lyrics(?: available)?)[。.!！\\s]*$"),
        QRegularExpression::CaseInsensitiveOption);
    const auto begin = m_audio.startMs();
    const auto end = begin + m_audio.durationMs();
    for (int i = 0; i < rows.size(); ++i) {
        auto line = rows[i].toObject();
        const auto start = line["startMs"].toDouble() - offset;
        const auto next = i + 1 < rows.size() ? rows[i + 1].toObject()["startMs"].toDouble() - offset : end;
        auto finish = line["endMs"].toDouble(next + offset) - offset;
        if (finish <= start) {
            finish = next;
        }
        const auto text = rawLines.at(i).toObject()["text"].toString().trimmed();
        if (!line["startMs"].isDouble() || finish <= start || finish <= begin || start >= end ||
            text.isEmpty() || placeholder.match(text).hasMatch()) {
            continue;
        }
        line["startMs"] = std::max(begin, start);
        line["endMs"] = std::min(end, finish);
        auto words = line["words"].toArray();
        for (int n = 0; n < words.size(); ++n) {
            auto word = words[n].toObject();
            word["startMs"] = word["startMs"].toDouble() - offset;
            word["endMs"] = word["endMs"].toDouble(finish + offset) - offset;
            words[n] = word;
        }
        line["words"] = words;
        m_lines.append(line.toVariantMap());
    }
    emit linesChanged();
    updateLine();
}

void RehearsalController::updateLine() {
    const auto it = std::upper_bound(
        m_lines.cbegin(), m_lines.cend(), m_audio.positionMs(),
        [](double t, const QVariant &entry) { return t < entry.toMap().value("startMs").toDouble(); });
    const int index = int(it - m_lines.cbegin()) - 1;
    if (m_lineIndex != index) {
        m_lineIndex = index;
        emit lineChanged();
    }
}

void RehearsalController::toggle() {
    if (m_audio.playing()) {
        m_audio.pause();
    } else if (ready()) {
        m_audio.play();
    }
}

void RehearsalController::source(const QString &mode) {
    m_original = mode == "original";
    for (int i = 0; i < m_tracks.size(); ++i) {
        auto row = m_tracks[i].toObject();
        if (mode == "reset") {
            row["mute"] = row["solo"] = false;
            row["gain"] = 1.;
        }
        if (!m_original) {
            row["useMidi"] = !row["audio"].toBool() || (mode == "midi" && row["midi"].toBool());
            if (mode == "stems" && !row["parentId"].toString().isEmpty()) {
                row["solo"] = false;
            }
        }
        m_tracks[i] = row;
    }
    route();
}

void RehearsalController::track(const QString &id, const QString &action, double value) {
    for (int i = 0; i < m_tracks.size(); ++i) {
        auto row = m_tracks[i].toObject();
        if (row["id"].toString() != id) {
            continue;
        }
        if (action == "lead" || action == "sing") {
            if (row["vocal"].toBool()) {
                m_lead = id;
                m_vocalState = "vocals";
                if (m_results.contains(m_modelId)) {
                    m_results[m_modelId]["leadId"] = id;
                }
                if (QFileInfo(m_manifest).dir().dirName().size() == 64) {
                    settings().setValue("lead/" + QFileInfo(m_manifest).dir().dirName(), id);
                }
                if (action == "sing") {
                    setKaraoke(true);
                }
                route();
            }
            return;
        }
        m_original = false;
        if (action == "solo" || action == "mute") {
            row[action] = !row[action].toBool();
            if (row[action].toBool()) {
                row[action == "mute" ? "solo" : "mute"] = false;
            }
        } else if (action == "gain" && std::isfinite(value)) {
            row["gain"] = std::clamp(value, 0., 1.);
        } else if (action == "source" && row["audio"].toBool() && row["midi"].toBool()) {
            row["useMidi"] = !row["useMidi"].toBool();
            if (row["group"].toBool() && !row["useMidi"].toBool()) {
                for (int j = 0; j < m_tracks.size(); ++j) {
                    auto child = m_tracks[j].toObject();
                    if (child["parentId"].toString() == id) {
                        child["solo"] = false;
                        m_tracks[j] = child;
                    }
                }
            }
        }
        m_tracks[i] = row;
        const auto parent = row["parentId"].toString();
        if (!parent.isEmpty()) {
            for (int p = 0; p < m_tracks.size(); ++p) {
                auto group = m_tracks[p].toObject();
                if (group["id"].toString() == parent) {
                    group["useMidi"] = true;
                    if (row["solo"].toBool()) {
                        group["mute"] = false;
                        group["solo"] = false;
                    }
                    m_tracks[p] = group;
                    break;
                }
            }
        }
        route();
        return;
    }
}

void RehearsalController::setKaraoke(bool value) {
    if (!ready() || m_karaoke == value) {
        return;
    }
    m_karaoke = value;
    if (value) {
        m_original = false;
    } else {
        setStage(false);
        m_audio.setMic(false);
    }
    route();
}
void RehearsalController::setBand(bool value) {
    if (!value) {
        stopBand();
    }
    m_band = value;
    AppStorage::settings().setValue("rehearsal/band", value);
    if (value && !connected()) {
        connectBand(false);
    }
    route();
}
void RehearsalController::setGuide(bool value) {
    m_guide = value;
    route();
}
void RehearsalController::setHarmony(bool value) {
    m_harmony = value;
    route();
}
void RehearsalController::setStage(bool value) {
    if (value == m_stage || (value && (!ready() || m_compact))) {
        return;
    }
    if (value) {
        setKaraoke(true);
        m_wasMv = m_mv->enabled();
        m_wasWallpaper = m_mv->wallpaper();
        m_mv->openWindow();
        m_stage = m_mv->enabled();
    } else {
        m_stage = false;
        if (!m_wasMv) {
            m_mv->setEnabled(false);
        }
        if (m_wasWallpaper) {
            m_mv->setWallpaper(true);
        }
        if (m_compact) {
            m_audio.setMic(false);
        }
    }
    emit changed();
}

void RehearsalController::selection(double start, double end, bool loop) {
    if (ready() && std::isfinite(start) && std::isfinite(end)) {
        const double first = m_audio.startMs(), last = first + m_audio.durationMs();
        m_a = std::clamp(std::min(start, end), first, last);
        m_b = std::clamp(std::max(start, end), first, last);
        if (m_b - m_a < 20) {
            m_a = first;
            m_b = last;
        }
        m_looping = loop;
        m_audio.loop(m_a, loop ? m_b : m_a);
        emit changed();
    }
}

void RehearsalController::sentence(int delta, bool loop) {
    if (m_lines.isEmpty()) {
        return;
    }
    const int index = std::clamp(m_lineIndex + delta, 0, int(m_lines.size()) - 1);
    const auto line = m_lines[index].toMap();
    selection(line["startMs"].toDouble(), line["endMs"].toDouble(), loop);
    m_audio.seek(m_a);
    m_audio.play();
}

void RehearsalController::route() {
    QHash<QString, QJsonObject> groups;
    bool solo = false;
    for (const auto &item : m_tracks) {
        const auto row = item.toObject();
        if (row["group"].toBool()) {
            groups.insert(row["id"].toString(), row);
        }
        solo |= row["solo"].toBool();
    }
    QJsonArray mix;
    for (const auto &item : m_tracks) {
        const auto row = item.toObject();
        const auto id = row["id"].toString();
        const auto parent = groups.value(row["parentId"].toString());
        bool audible = !row["mute"].toBool() && !parent["mute"].toBool() &&
                       (m_karaoke || !solo || row["solo"].toBool() || parent["solo"].toBool());
        if (m_karaoke && !m_lead.isEmpty() && row["vocal"].toBool()) {
            audible = (id == m_lead) ? m_guide : m_harmony;
        }
        bool midi = row["useMidi"].toBool();
        if (!parent.isEmpty()) {
            audible &= parent["useMidi"].toBool();
        } else if (row["group"].toBool()) {
            audible &= !midi;
            midi = false;
        }
        const double gain = audible ? row["gain"].toDouble() * parent["gain"].toDouble(1.) : 0.;
        mix.append(QJsonObject{{"id", id},
                               {"gain", m_original ? (parent.isEmpty() ? 1. : 0.) : gain},
                               {"label", row["label"]},
                               {"useMidi", midi && !m_original},
                               {"solo", !m_original && !m_karaoke && row["solo"].toBool()}});
    }
    m_audio.mix(m_original, mix);
    if (connected() && ready() && m_band) {
        if (m_lead.isEmpty() && m_vocalState != "vocals") {
            for (int i = mix.size() - 1; i >= 0; --i) {
                if (m_tracks[i].toObject()["vocal"].toBool()) {
                    mix.removeAt(i);
                }
            }
        }
        notifyBand({{"type", "mix.changed"},
                    {"job", m_sessionJob},
                    {"enabled", true},
                    {"leadId", m_lead},
                    {"tracks", mix}});
        sync();
    }
    emit tracksChanged();
    emit changed();
}

void RehearsalController::sync() {
    if (ready() && connected() && m_band && !m_sessionJob.isEmpty()) {
        notifyBand({{"type", "playback.sync"},
                    {"job", m_sessionJob},
                    {"positionMs", m_audio.positionMs()},
                    {"playing", m_audio.playing()},
                    {"muted", m_audio.volume() <= 0},
                    {"rate", m_audio.rate()},
                    {"bpm", m_bpm},
                    {"beat0Ms", m_beat},
                    {"active", m_audio.activeTracks()}});
    }
}

void RehearsalController::runExport(const QString &target, std::function<bool()> save) {
    if (!ready() || m_busy || m_exporting) {
        return;
    }
    if (!m_exportable) {
        m_status = QStringLiteral("在线音频仅供音乐工作室临时使用。导出请使用本地文件。");
        emit changed();
        return;
    }
    m_exporting = true;
    m_status = QStringLiteral("正在导出…");
    emit changed();
    auto *watcher = new QFutureWatcher<bool>(this);
    connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, target, session = m_sessionJob] {
        m_exporting = false;
        if (session == m_sessionJob) {
            m_status = watcher->result() ? QStringLiteral("已导出至 ") + target
                                         : QStringLiteral("导出失败，请检查分轨文件和目标目录");
        }
        watcher->deleteLater();
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run(
        [manifest = m_manifest, save = std::move(save)] { return exportableSession(manifest) && save(); }));
}

bool RehearsalController::ExportFile::copyTo(const QString &target) const {
    const QFileInfo file(source);
    return file.isFile() && !file.isSymLink() && file.canonicalFilePath() == source && file.size() > 0 &&
           QFile::copy(source, target);
}

RehearsalController::ExportFile RehearsalController::trackFile(const QString &id, bool midi) const {
    static const QRegularExpression part(QStringLiteral("^[a-zA-Z0-9_]{1,64}\\z"));
    if (!part.match(id).hasMatch()) {
        return {};
    }
    const auto track = std::find_if(m_tracks.cbegin(), m_tracks.cend(),
                                    [&id](const QJsonValue &row) { return row["id"] == id; });
    const auto row = track == m_tracks.cend() ? QJsonObject{} : (*track).toObject();
    // Group MIDI is played by its children. Only a transcribed part has its own .mid file.
    if (!row[midi ? "midi" : "audio"].toBool() || (midi && row["group"].toBool())) {
        return {};
    }
    const auto suffix = midi ? QStringLiteral(".mid") : QStringLiteral(".wav");
    const auto base = QFileInfo(m_manifest).absolutePath();
    // The manifest's "midi" field is a rendered WAV preview, never the MIDI file.
    const auto source = base + (midi ? "/parts/" : "/audio/") + id + suffix;
    return {source, exportName(m_title) + "-" + id, suffix};
}

void RehearsalController::exportTrack(const QUrl &folder, const QString &id, bool midi) {
    const auto file = trackFile(id, midi);
    if (!folder.isLocalFile() || file.source.isEmpty()) {
        return;
    }
    const QDir output(folder.toLocalFile());
    auto target = output.filePath(file.name + file.suffix);
    if (QFileInfo::exists(target)) {
        const auto stamp = QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss-zzz");
        target = output.filePath(file.name + "-" + stamp + file.suffix);
    }
    runExport(target, [file, target] {
        QTemporaryDir staging(target + ".XXXXXX");
        const auto copy = staging.filePath("track");
        return staging.isValid() && file.copyTo(copy) && QFile::rename(copy, target);
    });
}

void RehearsalController::dragTrack(const QString &id) {
    startTrackDrag(id, [](QDrag *drag) { return drag->exec(Qt::CopyAction); });
}

void RehearsalController::startTrackDrag(const QString &id, std::function<Qt::DropAction(QDrag *)> execute) {
    auto *window = m_playerWindow ? m_playerWindow.data() : QGuiApplication::focusWindow();
    if (!window || !m_opened || m_dragging || !canExport()) {
        return;
    }
    const auto file = trackFile(id, false);
    if (file.source.isEmpty() || !QFileInfo::exists(file.source)) {
        return;
    }
    auto staging = std::make_shared<QTemporaryDir>();
    if (!staging->isValid()) {
        m_status = QStringLiteral("无法创建临时导出目录");
        emit changed();
        return;
    }
    const auto name = file.name + file.suffix;
    const auto copied = QtConcurrent::run([manifest = m_manifest, staging, file, name] {
        return exportableSession(manifest) && file.copyTo(staging->filePath(name));
    });
    auto *drag = new QDrag(window);
    // Give the native drag an icon without asking the clipboard for the file before it is ready.
    drag->setPixmap(QAbstractFileIconProvider().icon(QAbstractFileIconProvider::File).pixmap(32));
    drag->setMimeData(new TrackMimeData(QUrl::fromLocalFile(staging->filePath(name)), copied));
    // The drag runs a nested event loop which may close the studio or the player.
    const auto session = m_sessionJob;
    QPointer<RehearsalController> guard(this);
    m_dragging = true;
    if (execute(drag) == Qt::CopyAction) {
        // File managers may read the URL asynchronously after the drop.
        QTimer::singleShot(120000, QCoreApplication::instance(), [staging] {});
    }
    if (!guard) {
        return;
    }
    m_dragging = false;
    if (session == m_sessionJob && copied.isFinished() && !copied.result()) {
        m_status = QStringLiteral("导出失败，请检查分轨文件和临时目录");
        emit changed();
    }
}

void RehearsalController::exportTo(const QUrl &folder, bool midiOnly) {
    if (!folder.isLocalFile()) {
        return;
    }
    const auto base = QFileInfo(m_manifest).absolutePath();
    const auto target = QDir(folder.toLocalFile())
                            .filePath(exportName(m_title) + "-Polytrack-" +
                                      QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss-zzz"));
    runExport(target, [base, target, midiOnly, manifest = m_manifest, title = m_title] {
        if (!midiOnly && !RehearsalEngine::ensurePreview(manifest, title)) {
            return false;
        }
        // Publish only complete exports. Failure removes just our private staging directory.
        QTemporaryDir staging(target + ".XXXXXX");
        QDir dir;
        if (!staging.isValid()) {
            return false;
        }
        QStringList names{"arrangement.mid"};
        if (!midiOnly) {
            names << "notes.csv" << "summary.json" << "listen.html";
        }
        for (const auto &subdir : {QStringLiteral("parts"), QStringLiteral("audio")}) {
            if (subdir == "audio" && midiOnly) {
                continue;
            }
            if (!dir.mkdir(staging.filePath(subdir))) {
                return false;
            }
            const auto entries =
                QDir(base + "/" + subdir)
                    .entryList({subdir == "parts" ? "*.mid" : "*.wav"}, QDir::Files | QDir::NoSymLinks);
            for (const auto &entry : entries) {
                names << subdir + "/" + entry;
            }
        }
        for (const auto &name : names) {
            const QFileInfo file(base + "/" + name);
            if (!file.canonicalFilePath().startsWith(base + "/") ||
                !QFile::copy(file.absoluteFilePath(), staging.filePath(name))) {
                return false;
            }
        }
        if (!dir.rename(staging.path(), target)) {
            return false;
        }
        staging.setAutoRemove(false);
        return true;
    });
}
