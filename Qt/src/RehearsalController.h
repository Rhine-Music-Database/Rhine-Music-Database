#pragma once
#include "RehearsalAudio.h"
#include "RehearsalBand.h"
#include "RehearsalEngine.h"
#include "RehearsalQueue.h"
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalSocket>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <functional>

class Host;
class MusicPlayer;
class MvController;
class QDrag;
class QWindow;

// Analysis and playback stay in the player. The optional desktop band only
// receives the seating chart and playback clock.
class RehearsalController : public QObject {
    Q_OBJECT
    Q_PROPERTY(RehearsalAudio *audio READ audio CONSTANT)
    Q_PROPERTY(RehearsalEngine *engine READ engine CONSTANT)
    Q_PROPERTY(bool opened MEMBER m_opened NOTIFY changed FINAL)
    Q_PROPERTY(bool compact MEMBER m_compact NOTIFY changed FINAL)
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(bool busy MEMBER m_busy NOTIFY changed FINAL)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool canExport READ canExport NOTIFY changed)
    Q_PROPERTY(QString modelId READ modelId NOTIFY changed)
    Q_PROPERTY(bool termsAccepted READ termsAccepted WRITE setTermsAccepted NOTIFY changed)
    Q_PROPERTY(QString songIdentity READ songIdentity NOTIFY changed)
    Q_PROPERTY(QString backendLabel READ backendLabel NOTIFY changed)
    Q_PROPERTY(QVariantMap analysisOptions READ analysisOptions NOTIFY changed)
    Q_PROPERTY(QString queueMix READ queueMix WRITE setQueueMix NOTIFY changed)
    Q_PROPERTY(bool shuffle READ shuffle NOTIFY changed)
    Q_PROPERTY(QString queueStatus READ queueStatus NOTIFY changed)
    Q_PROPERTY(double queueProgress READ queueProgress NOTIFY changed)
    Q_PROPERTY(bool queueBusy READ queueBusy NOTIFY changed)
    Q_PROPERTY(bool queueFailed READ queueFailed NOTIFY changed)
    Q_PROPERTY(bool queuePlaying READ queuePlaying NOTIFY changed)
    Q_PROPERTY(bool queueWaiting READ queueWaiting NOTIFY changed)
    Q_PROPERTY(double queuePositionMs READ queuePositionMs NOTIFY changed)
    Q_PROPERTY(double queueDurationMs READ queueDurationMs NOTIFY changed)
    Q_PROPERTY(bool original MEMBER m_original NOTIFY changed FINAL)
    Q_PROPERTY(bool looping MEMBER m_looping NOTIFY changed FINAL)
    Q_PROPERTY(bool karaoke READ karaoke WRITE setKaraoke NOTIFY changed)
    Q_PROPERTY(bool band READ band WRITE setBand NOTIFY changed)
    Q_PROPERTY(bool guide READ guide WRITE setGuide NOTIFY changed)
    Q_PROPERTY(bool harmony READ harmony WRITE setHarmony NOTIFY changed)
    Q_PROPERTY(bool stage READ stage WRITE setStage NOTIFY changed)
    Q_PROPERTY(QString title MEMBER m_title NOTIFY changed FINAL)
    Q_PROPERTY(QString status MEMBER m_status NOTIFY changed FINAL)
    Q_PROPERTY(QString cover MEMBER m_cover NOTIFY changed FINAL)
    Q_PROPERTY(QString leadId MEMBER m_lead NOTIFY changed FINAL)
    Q_PROPERTY(QString vocalState MEMBER m_vocalState NOTIFY changed FINAL)
    Q_PROPERTY(double progress MEMBER m_progress NOTIFY changed FINAL)
    Q_PROPERTY(double bpm MEMBER m_bpm NOTIFY changed FINAL)
    Q_PROPERTY(double beat0Ms MEMBER m_beat NOTIFY changed FINAL)
    Q_PROPERTY(double aMs MEMBER m_a NOTIFY changed FINAL)
    Q_PROPERTY(double bMs MEMBER m_b NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList tracks READ tracks NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList chords MEMBER m_chords NOTIFY chordsChanged FINAL)
    Q_PROPERTY(QVariantList lines MEMBER m_lines NOTIFY linesChanged FINAL)
    Q_PROPERTY(int lineIndex MEMBER m_lineIndex NOTIFY lineChanged FINAL)
    Q_PROPERTY(QVariantList trace MEMBER m_trace NOTIFY traceChanged FINAL)
  public:
    RehearsalController(Host *host, MusicPlayer *player, MvController *mv);
    ~RehearsalController() override;
    void setPlayerWindow(QWindow *window);
    void resize(bool compact);
    void open();
    Q_INVOKABLE void close();
    QString queueMix() const;
    void setQueueMix(const QString &mix);
    bool queueMixLocked() const {
        return m_busy || m_exporting;
    }
    bool shuffle() const;
    QString queueStatus() const {
        return m_queue.status();
    }
    double queueProgress() const {
        return m_queue.progress();
    }
    bool queueBusy() const {
        return m_queue.busy();
    }
    bool queueFailed() const {
        return m_queue.failed();
    }
    bool queuePlaying() const;
    bool queueWaiting() const;
    double queuePositionMs() const;
    double queueDurationMs() const;
    Q_INVOKABLE void retryQueue() {
        m_queue.retry();
    }
    Q_INVOKABLE void toggleQueuePlayback();
    Q_INVOKABLE void nextQueueTrack();
    QString modelId() const {
        return m_modelId;
    }
    bool termsAccepted() const {
        return m_termsAccepted;
    }
    void setTermsAccepted(bool accepted);
    QString songIdentity() const {
        return m_key;
    }
    QString backendLabel() const {
        return m_backendLabel;
    }
    QVariantMap analysisOptions() const {
        return (m_busy && m_jobKey == m_key ? m_jobOptions : m_analysisOptions).toVariantMap();
    }
    Q_INVOKABLE void selectModel(const QString &model, const QVariantMap &options = {});
    Q_INVOKABLE void analyze(const QVariantMap &options);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void exportTo(const QUrl &folder, bool midiOnly);
    Q_INVOKABLE void exportTrack(const QUrl &folder, const QString &id, bool midi);
    Q_INVOKABLE void dragTrack(const QString &id);
    Q_INVOKABLE void source(const QString &mode);
    Q_INVOKABLE void track(const QString &id, const QString &action, double value = 0);
    Q_INVOKABLE void selection(double start, double end, bool loop);
    Q_INVOKABLE void sentence(int delta, bool loop);
    Q_INVOKABLE void toggle();
    RehearsalAudio *audio() {
        return &m_audio;
    }
    RehearsalEngine *engine() {
        return &m_engine;
    }
    bool ready() const {
        return m_audio.loaded();
    }
    bool canExport() const {
        return ready() && m_exportable && !m_busy && !m_exporting;
    }
    bool connected() const {
        return m_hello;
    }
    bool karaoke() const {
        return m_karaoke;
    }
    bool stage() const {
        return m_stage;
    }
    bool guide() const {
        return m_guide;
    }
    bool band() const {
        return m_band;
    }
    bool harmony() const {
        return m_harmony;
    }
    void setKaraoke(bool value);
    void setStage(bool value);
    void setGuide(bool value);
    void setHarmony(bool value);
    void setBand(bool value);
    QVariantList tracks() const {
        return m_tracks.toVariantList();
    }

  signals:
    void changed();
    void tracksChanged();
    void chordsChanged();
    void linesChanged();
    void lineChanged();
    void traceChanged();

  private:
#ifdef RHINE_REHEARSAL_TEST
    friend struct RehearsalTestSource;
#endif
    friend class RehearsalBand;
    QJsonObject cachedBandActivity() const;
    void connectBand(bool automatic);
    void readBandMessages();
    void receive(const QJsonObject &event);
    void notifyBand(QJsonObject message);
    void submit(const QString &path, QJsonObject options);
    struct ExportFile {
        QString source, name, suffix;
        bool copyTo(const QString &target) const;
    };
    ExportFile trackFile(const QString &id, bool midi) const;
    void startTrackDrag(const QString &id, std::function<Qt::DropAction(QDrag *)> execute);
    void runExport(const QString &target, std::function<bool()> save);
    void finishAnalysisRepeat();
    void fail(const QString &message);
    void release(bool restore);
    void discardResults();
    void remember(const QJsonObject &result);
    bool restoreResult(const QJsonObject &expected = {});
    bool load(const QJsonObject &result, bool compare = false);
    void rebuildLines();
    void updateLine();
    void route();
    void sync();
    void stopBand();
    QString songKey() const;
    MusicPlayer *m_player;
    MvController *m_mv;
    RehearsalSource m_source;
    RehearsalQueue m_queue;
    RehearsalAudio m_audio;
    QLocalSocket m_socket;
    QTimer m_clock;
    std::shared_ptr<const QString> m_copy;
    QJsonObject m_document;
    QJsonArray m_rawLines;
    QJsonArray m_tracks;
    QVariantList m_lines, m_trace, m_chords;
    QString m_title, m_cover, m_key, m_job, m_jobKey, m_manifest, m_status, m_lead;
    QString m_sessionJob, m_resultKey, m_repeatJob;
    QString m_modelId, m_backendLabel;
    bool m_termsAccepted = false;
    QHash<QString, QJsonObject> m_results;
    QJsonObject m_analysisOptions, m_jobOptions;
    QString m_vocalState;
    bool m_opened = false, m_compact = false, m_hello = false, m_busy = false, m_original = false;
    bool m_looping = false, m_karaoke = false, m_band = true, m_guide = false, m_harmony = true;
    bool m_stage = false, m_wasMv = false, m_wasWallpaper = false, m_passive = false;
    bool m_pausedService = false, m_exportable = false, m_exporting = false, m_dragging = false;
    double m_progress = 0, m_bpm = 120, m_beat = 0, m_a = 0, m_b = 0, m_offset = 0;
    int m_lineIndex = -1;
    QPointer<QWindow> m_playerWindow;
    RehearsalEngine m_engine;
    RehearsalBand m_automatic;
};
