#pragma once
#include <QAudioFormat>
#include <QJsonArray>
#include <QObject>
#include <QStringList>
#include <QThread>
#include <functional>
#include <memory>

// 仅供音乐工作室使用。时间坐标为原曲毫秒，轨道文件可以是原曲的一个选区。
class RehearsalAudio : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(double positionMs READ positionMs NOTIFY positionChanged)
    Q_PROPERTY(double startMs READ startMs NOTIFY changed)
    Q_PROPERTY(double durationMs READ durationMs NOTIFY changed)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY changed)
    Q_PROPERTY(double rate READ rate WRITE setRate NOTIFY changed)
    Q_PROPERTY(QStringList inputs READ inputs NOTIFY changed)
    Q_PROPERTY(QStringList outputs READ outputs NOTIFY changed)
    Q_PROPERTY(int inputIndex READ inputIndex WRITE setInputIndex NOTIFY changed)
    Q_PROPERTY(int outputIndex READ outputIndex WRITE setOutputIndex NOTIFY changed)
    Q_PROPERTY(bool mic READ mic WRITE setMic NOTIFY changed)
    Q_PROPERTY(bool monitor READ monitor WRITE setMonitor NOTIFY changed)
    Q_PROPERTY(double monitorVolume READ monitorVolume WRITE setMonitorVolume NOTIFY changed)
    Q_PROPERTY(double latencyMs READ latencyMs WRITE setLatencyMs NOTIFY changed)
    Q_PROPERTY(bool calibrating READ calibrating NOTIFY changed)
    Q_PROPERTY(double micLevel READ micLevel NOTIFY micChanged)
    Q_PROPERTY(double pitchMidi READ pitchMidi NOTIFY micChanged)
  public:
    explicit RehearsalAudio(QObject *parent = nullptr);
    ~RehearsalAudio() override;
    // tracks 的每行含 id、audio（可选带补白的 WAV）、midi（无补白的试听 WAV）。
    bool load(const QString &original, const QJsonArray &tracks, double startMs, double durationMs,
              double leadInMs);
    void clear();
    // 用 id、gain 和 useMidi 指定本次参与混音的轨道。空列表为全部静音。
    void mix(bool original, const QJsonArray &tracks);
    // 返回播放头附近实际发声的声部 ID，含正在试听的 MIDI 子轨。
    QJsonArray activeTracks() const;
    bool loaded() const;
    bool playing() const;
    QString error() const;
    double positionMs() const;
    double startMs() const;
    double durationMs() const;
    double volume() const;
    void setVolume(double value);
    double rate() const;
    void setRate(double value);
    QStringList inputs() const;
    QStringList outputs() const;
    int inputIndex() const;
    int outputIndex() const;
    void setInputIndex(int index);
    void setOutputIndex(int index);
    bool mic() const;
    void setMic(bool enabled);
    bool monitor() const;
    void setMonitor(bool enabled);
    double monitorVolume() const;
    void setMonitorVolume(double value);
    double latencyMs() const;
    void setLatencyMs(double value);
    bool calibrating() const;
    double micLevel() const;
    double pitchMidi() const;

    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void seek(double ms);
    Q_INVOKABLE void loop(double aMs, double bMs);
    Q_INVOKABLE void calibrate();

  signals:
    void changed();
    void positionChanged();
    void micChanged();
    void pitch(double timeMs, double midi);
    void finished();

  private:
    struct Stream;
    struct Snapshot;
    QThread m_audioThread;
    Stream *m_stream;
    std::unique_ptr<Snapshot> d;
    int m_micRequest = 0;
    void command(const std::function<void()> &action);
    void apply(const Snapshot &snapshot);
    static QByteArray completeFrames(QByteArray &remainder, QByteArray bytes, int frameSize);
    static float chirp(double seconds);
    static double measuredLatency(const QVector<float> &signal, int sampleRate);
    QJsonArray audibleAtPosition(double positionMs) const;
    QByteArray render(const QAudioFormat &format, qint64 frame, int count);
    static double detectPitch(const float *samples, int count, int sampleRate);
    friend class RehearsalAudioRegression;
};
