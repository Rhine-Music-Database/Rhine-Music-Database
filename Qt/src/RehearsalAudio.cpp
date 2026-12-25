#include "RehearsalAudio.h"
#include <QAudioSink>
#include <QAudioSource>
#include <QBuffer>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonObject>
#include <QMediaDevices>
#include <QTimer>
#include <QtEndian>
#ifdef Q_OS_MACOS
#include <QPermissions>
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <numbers>
#include <utility>
#include <vector>

namespace {
// 文件映射避免将整曲的十几条分轨全部解压到内存中。QFile 负责解除映射。
struct Recording {
    QFile file;
    const uchar *data = nullptr;
    qint64 frames = 0;
    int bytes = 0, channels = 0, sampleRate = 0;
    double offset = 0.;

    bool open(const QString &path, double padMs) {
        file.setFileName(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return false;
        }
        auto header = file.read(12);
        if (header.size() != 12 || !header.startsWith("RIFF") || !header.endsWith("WAVE")) {
            return false;
        }
        const auto size = file.size();
        while (file.pos() + 8 <= size) {
            const auto chunk = file.read(8);
            if (chunk.size() != 8) {
                return false;
            }
            const qint64 length = qFromLittleEndian<quint32>(chunk.constData() + 4);
            const auto next = file.pos() + length;
            if (next > size) {
                return false;
            }
            if (chunk.startsWith("fmt ") && length >= 16) {
                const auto fmt = file.read(16);
                if (fmt.size() != 16 || qFromLittleEndian<quint16>(fmt.constData()) != 1) {
                    return false;
                }
                channels = qFromLittleEndian<quint16>(fmt.constData() + 2);
                sampleRate = int(qFromLittleEndian<quint32>(fmt.constData() + 4));
                const int bits = qFromLittleEndian<quint16>(fmt.constData() + 14);
                if (channels < 1 || channels > 2 || sampleRate < 8000 || sampleRate > 192000 ||
                    (bits != 16 && bits != 24)) {
                    return false;
                }
                bytes = bits / 8;
            } else if (chunk.startsWith("data") && bytes > 0) {
                frames = length / (channels * bytes);
                if (frames == 0 || length % (channels * bytes)) {
                    return false;
                }
                offset = std::round(padMs * sampleRate / 1000.);
                data = file.map(file.pos(), length);
                return data && frames > offset;
            }
            if (!file.seek(next + (length & 1))) {
                return false;
            }
        }
        return false;
    }

    float sample(qint64 frame, int channel) const {
        const uchar *p = data + (frame * channels + (channels == 1 ? 0 : channel)) * bytes;
        if (bytes == 2) {
            return qFromLittleEndian<qint16>(p) / 32768.f;
        }
        return (qFromLittleEndian<qint16>(p + 1) * 256 + p[0]) / 8388608.f;
    }

    double power(double beginMs, double endMs) const {
        const auto first = qint64(offset + beginMs * sampleRate / 1000.);
        const auto last = std::min(frames, qint64(offset + endMs * sampleRate / 1000.));
        if (last <= first) {
            return 0.;
        }
        // Retain both channels even for a wide or opposite-phase stereo stem.
        double sum = 0;
        for (auto i = first; i < last; ++i) {
            for (int channel = 0; channel < channels; ++channel) {
                const auto value = sample(i, channel);
                sum += value * value;
            }
        }
        return sum / ((last - first) * channels);
    }

    void add(double ms, float gain, float &left, float &right) const {
        const double x = offset + ms * sampleRate / 1000.;
        if (x < 0 || x >= frames) {
            return;
        }
        const qint64 a = qint64(x), b = std::min(a + 1, frames - 1);
        const float fraction = float(x - a);
        left += gain * std::lerp(sample(a, 0), sample(b, 0), fraction);
        right += gain * std::lerp(sample(a, 1), sample(b, 1), fraction);
    }
};

struct Track {
    std::unique_ptr<Recording> audio, midi;
};
struct Channel {
    const Recording *recording;
    float gain;
    QString id;
};

template <typename T> void put(char *p, T v) {
    std::memcpy(p, &v, sizeof(v));
}

void encode(char *p, float v, QAudioFormat::SampleFormat format) {
    v = std::clamp(v, -1.f, 1.f);
    switch (format) {
    case QAudioFormat::Float:
        put(p, v);
        break;
    case QAudioFormat::Int16:
        put(p, qint16(v * 32767));
        break;
    case QAudioFormat::Int32:
        put(p, qint32(double(v) * 2147483647.));
        break;
    case QAudioFormat::UInt8:
        put(p, quint8(128 + v * 127));
        break;
    default:
        break;
    }
}

QStringList descriptions(const QList<QAudioDevice> &devices) {
    QStringList names;
    for (const auto &device : devices) {
        names.append(device.description());
    }
    return names;
}

struct AudioState {
    QTimer timer;
    QMediaDevices devices;
    QList<QAudioDevice> inputs, outputs;
    int input = -1, output = -1;
    std::unique_ptr<Recording> original;
    QHash<QString, std::shared_ptr<Track>> tracks;
    std::vector<Channel> channels;
    double start = 0, duration = 0, base = 0, position = 0, speed = 1, volume = .8;
    double a = 0, b = 0;
    QString error;
    std::unique_ptr<QAudioSink> sink;
    QIODevice *writer = nullptr;
    QByteArray pending;
    qint64 queuedFrames = 0;
    std::unique_ptr<QAudioSource> source;
    QIODevice *reader = nullptr;
    QByteArray captureRemainder;
    bool monitor = false;
    double monitorVolume = .4, latency = 0, level = 0, pitch = -1;
    QVector<float> voice, feedback;
    QBuffer calibrationTone;
    QElapsedTimer calibrationTimer;
    QVector<float> measurement;
    std::unique_ptr<QAudioSink> calibrationSink;
    int accumulated = 0, sinceEstimate = 0;
    double feedbackIndex = 0, sum = 0;

    void flushVoice() {
        voice.clear();
        feedback.clear();
        accumulated = sinceEstimate = 0;
        feedbackIndex = sum = level = 0;
        pitch = -1;
    }
};
}

// QML reads only copies. A queued mixer update can arrive after an explicit
// pause, seek or track change, so always publish in stream sequence order.
struct RehearsalAudio::Snapshot {
    struct Controls {
        bool loaded = false, playing = false, mic = false, monitor = false, calibrating = false;
        int input = -1, output = -1;
        double start = 0, duration = 0, speed = 1, volume = .8, monitorVolume = .4, latency = 0;
        QString error;
        QStringList inputs, outputs;
        bool operator==(const Controls &) const = default;
    } controls;
    quint64 sequence = 0;
    double position = 0, level = 0, pitch = -1, pitchTime = -1;
    bool ended = false;
};

struct RehearsalAudio::Stream : QObject {
    std::unique_ptr<AudioState> d;
    QStringList inputNames, outputNames;
    quint64 sequence = 0;
    bool dirty = false, ended = false;
    double pitchTime = -1;

    void start(RehearsalAudio *owner) {
        // These QObjects, including each QAudioSource/Sink and its QIODevice,
        // are created, driven and released on this thread.
        d = std::make_unique<AudioState>();
        d->timer.setInterval(5);
        d->timer.setTimerType(Qt::PreciseTimer);
        connect(&d->timer, &QTimer::timeout, this, [this, owner] {
            tick();
            publish(owner);
        });
        const auto devicesChanged = [this, owner] {
            refreshDevices();
            publish(owner);
        };
        connect(&d->devices, &QMediaDevices::audioInputsChanged, this, devicesChanged);
        connect(&d->devices, &QMediaDevices::audioOutputsChanged, this, devicesChanged);
    }

    Snapshot snapshot() {
        dirty = false;
        return {{loaded(), playing(), mic(), d->monitor, calibrating(), d->input, d->output, d->start,
                 d->duration, d->speed, d->volume, d->monitorVolume, d->latency, d->error, inputNames,
                 outputNames},
                ++sequence,
                d->position,
                d->level,
                d->pitch,
                std::exchange(pitchTime, -1.),
                std::exchange(ended, false)};
    }

    void publish(RehearsalAudio *owner) {
        if (dirty) {
            QMetaObject::invokeMethod(
                owner, [owner, next = snapshot()] { owner->apply(next); }, Qt::QueuedConnection);
        }
    }

    bool loaded() const {
        return bool(d->original);
    }
    bool playing() const {
        return bool(d->sink);
    }
    bool mic() const {
        return bool(d->source);
    }
    bool calibrating() const {
        return bool(d->calibrationSink);
    }
    void refreshDevices();
    bool load(const QString &, const QJsonArray &, double, double, double);
    void clear();
    void mix(bool, const QJsonArray &);
    void setVolume(double);
    void setRate(double);
    void setInputIndex(int);
    void setOutputIndex(int);
    void setMic(bool);
    void setMonitor(bool);
    void setMonitorVolume(double);
    void setLatencyMs(double);
    void play();
    void pause();
    void seek(double);
    void loop(double, double);
    void calibrate();
    void tick();
    void capture();
    void stopCalibration();
    void stopOutput();
    void startOutput();
    QJsonArray audibleAtPosition(double) const;
    double songTime(double) const;
    QByteArray render(const QAudioFormat &, qint64, int);
};

RehearsalAudio::RehearsalAudio(QObject *parent)
    : QObject(parent), m_stream(new Stream), d(std::make_unique<Snapshot>()) {
    m_stream->moveToThread(&m_audioThread);
    connect(&m_audioThread, &QThread::started, m_stream, [this] { m_stream->start(this); });
    connect(&m_audioThread, &QThread::finished, m_stream, &QObject::deleteLater);
    m_audioThread.setObjectName(QStringLiteral("RhineRehearsalAudio"));
    m_audioThread.start();
}

RehearsalAudio::~RehearsalAudio() {
    m_audioThread.quit();
    m_audioThread.wait();
}

void RehearsalAudio::apply(const Snapshot &next) {
    if (next.sequence <= d->sequence) {
        return;
    }
    const bool stateChanged = next.controls != d->controls;
    const bool positionMoved = next.position != d->position;
    const bool micUpdated = next.level != d->level || next.pitch != d->pitch;
    *d = next;
    if (stateChanged) {
        emit changed();
    }
    if (positionMoved) {
        emit positionChanged();
    }
    if (micUpdated) {
        emit micChanged();
    }
    if (next.pitchTime >= 0 && d->sequence == next.sequence) {
        emit pitch(next.pitchTime, next.pitch);
    }
    if (next.ended && d->sequence == next.sequence) {
        emit finished();
    }
}

// Commands are synchronous so callers can immediately inspect a load result
// or delete closed WAV files. The audio thread never waits for the GUI.
void RehearsalAudio::command(const std::function<void()> &action) {
    Snapshot next;
    QMetaObject::invokeMethod(
        m_stream,
        [&] {
            action();
            next = m_stream->snapshot();
        },
        Qt::BlockingQueuedConnection);
    apply(next);
}

bool RehearsalAudio::load(const QString &original, const QJsonArray &tracks, double start, double duration,
                          double leadIn) {
    ++m_micRequest;
    bool result = false;
    command([&] { result = m_stream->load(original, tracks, start, duration, leadIn); });
    return result;
}
void RehearsalAudio::clear() {
    ++m_micRequest;
    command([&] { m_stream->clear(); });
}
void RehearsalAudio::mix(bool original, const QJsonArray &tracks) {
    command([&] { m_stream->mix(original, tracks); });
}
void RehearsalAudio::setMic(bool enabled) {
    ++m_micRequest;
    if (enabled && (!loaded() || mic())) {
        return;
    }
#ifdef Q_OS_MACOS
    if (enabled) {
        QMicrophonePermission permission;
        const auto status = qApp->checkPermission(permission);
        if (status == Qt::PermissionStatus::Undetermined) {
            qApp->requestPermission(permission, this, [this, request = m_micRequest](const QPermission &) {
                if (m_micRequest == request) {
                    setMic(true);
                }
            });
            return;
        }
        if (status == Qt::PermissionStatus::Denied) {
            command([&] { m_stream->d->error = QStringLiteral("请在系统设置中允许 RHINE 使用麦克风"); });
            return;
        }
    }
#endif
    command([&] { m_stream->setMic(enabled); });
}
void RehearsalAudio::setRate(double value) {
    command([&] { m_stream->setRate(value); });
}
void RehearsalAudio::setVolume(double value) {
    command([&] { m_stream->setVolume(value); });
}
void RehearsalAudio::setInputIndex(int index) {
    command([&] { m_stream->setInputIndex(index); });
}
void RehearsalAudio::setOutputIndex(int index) {
    command([&] { m_stream->setOutputIndex(index); });
}
void RehearsalAudio::setMonitor(bool enabled) {
    command([&] { m_stream->setMonitor(enabled); });
}
void RehearsalAudio::setMonitorVolume(double value) {
    command([&] { m_stream->setMonitorVolume(value); });
}
void RehearsalAudio::setLatencyMs(double value) {
    command([&] { m_stream->setLatencyMs(value); });
}
void RehearsalAudio::play() {
    command([&] { m_stream->play(); });
}
void RehearsalAudio::pause() {
    command([&] { m_stream->pause(); });
}
void RehearsalAudio::seek(double ms) {
    command([&] { m_stream->seek(ms); });
}
void RehearsalAudio::loop(double a, double b) {
    command([&] { m_stream->loop(a, b); });
}
void RehearsalAudio::calibrate() {
    command([&] { m_stream->calibrate(); });
}

QJsonArray RehearsalAudio::activeTracks() const {
    return playing() ? audibleAtPosition(positionMs()) : QJsonArray{};
}
QJsonArray RehearsalAudio::audibleAtPosition(double ms) const {
    QJsonArray result;
    QMetaObject::invokeMethod(
        m_stream, [&] { result = m_stream->audibleAtPosition(ms); }, Qt::BlockingQueuedConnection);
    return result;
}
QByteArray RehearsalAudio::render(const QAudioFormat &format, qint64 frame, int count) {
    QByteArray result;
    command([&] { result = m_stream->render(format, frame, count); });
    return result;
}

QByteArray RehearsalAudio::completeFrames(QByteArray &remainder, QByteArray bytes, int frameSize) {
    if (!remainder.isEmpty()) {
        bytes.prepend(remainder);
    }
    const auto tail = bytes.size() % frameSize;
    remainder = bytes.right(tail);
    bytes.chop(tail);
    return bytes;
}

bool RehearsalAudio::loaded() const {
    return d->controls.loaded;
}
bool RehearsalAudio::playing() const {
    return d->controls.playing;
}
QString RehearsalAudio::error() const {
    return d->controls.error;
}
double RehearsalAudio::positionMs() const {
    return d->position;
}
double RehearsalAudio::startMs() const {
    return d->controls.start;
}
double RehearsalAudio::durationMs() const {
    return d->controls.duration;
}
double RehearsalAudio::volume() const {
    return d->controls.volume;
}
double RehearsalAudio::rate() const {
    return d->controls.speed;
}
QStringList RehearsalAudio::inputs() const {
    return d->controls.inputs;
}
QStringList RehearsalAudio::outputs() const {
    return d->controls.outputs;
}
int RehearsalAudio::inputIndex() const {
    return d->controls.input;
}
int RehearsalAudio::outputIndex() const {
    return d->controls.output;
}
bool RehearsalAudio::mic() const {
    return d->controls.mic;
}
bool RehearsalAudio::monitor() const {
    return d->controls.monitor;
}
bool RehearsalAudio::calibrating() const {
    return d->controls.calibrating;
}
double RehearsalAudio::monitorVolume() const {
    return d->controls.monitorVolume;
}
double RehearsalAudio::latencyMs() const {
    return d->controls.latency;
}
double RehearsalAudio::micLevel() const {
    return d->level;
}
double RehearsalAudio::pitchMidi() const {
    return d->pitch;
}

bool RehearsalAudio::Stream::load(const QString &original, const QJsonArray &tracks, double startMs,
                                  double durationMs, double leadInMs) {
    clear();
    const auto fail = [this](const QString &detail) {
        d->tracks.clear();
        d->error = detail;
        dirty = true;
        return false;
    };
    auto reference = std::make_unique<Recording>();
    if (!std::isfinite(startMs) || !std::isfinite(durationMs) || !std::isfinite(leadInMs) || startMs < 0 ||
        durationMs <= 0 || leadInMs < 0 || !reference->open(original, 0)) {
        return fail(QStringLiteral("原曲试听文件无效，请重新分析"));
    }
    for (const auto &entry : tracks) {
        const auto row = entry.toObject();
        const auto id = row["id"].toString();
        const auto audio = row["audio"].toString(), midi = row["midi"].toString();
        if (id.isEmpty() || d->tracks.contains(id) || (audio.isEmpty() && midi.isEmpty())) {
            return fail(QStringLiteral("分轨清单无效，请重新分析"));
        }
        auto track = std::make_shared<Track>();
        if (!audio.isEmpty()) {
            track->audio = std::make_unique<Recording>();
            if (!track->audio->open(audio, leadInMs)) {
                return fail(QStringLiteral("无法打开分离音 · ") + id);
            }
        }
        if (!midi.isEmpty()) {
            track->midi = std::make_unique<Recording>();
            if (!track->midi->open(midi, 0)) {
                return fail(QStringLiteral("无法打开 MIDI 试听音频 · ") + id);
            }
        }
        d->tracks.insert(id, track);
    }
    d->base = d->position = d->start = startMs;
    d->duration = std::min(durationMs, reference->frames * 1000. / reference->sampleRate);
    d->original = std::move(reference);
    mix(true, {});
    refreshDevices();
    dirty = true;
    return true;
}

void RehearsalAudio::Stream::clear() {
    stopOutput();
    setMic(false);
    d->channels.clear();
    d->tracks.clear();
    d->original.reset();
    d->base = d->start = d->position = d->duration = d->a = d->b = 0;
    d->speed = 1;
    d->error.clear();
    dirty = true;
}

void RehearsalAudio::Stream::mix(bool original, const QJsonArray &tracks) {
    d->channels.clear();
    if (!loaded()) {
        return;
    }
    if (original) {
        d->channels.push_back({d->original.get(), 1, {}});
        return;
    }
    for (const auto &entry : tracks) {
        const auto row = entry.toObject();
        const auto id = row["id"].toString();
        const auto track = d->tracks.value(id);
        const double gain = row["gain"].toDouble(1);
        if (!track || !std::isfinite(gain) || gain <= 0) {
            continue;
        }
        const bool useMidi = row["useMidi"].toBool();
        const auto *recording = useMidi && track->midi ? track->midi.get()
                                : track->audio         ? track->audio.get()
                                                       : track->midi.get();
        d->channels.push_back({recording, float(std::min(2., gain)), id});
    }
}

QJsonArray RehearsalAudio::Stream::audibleAtPosition(double position) const {
    if (!loaded() || d->channels.empty() || d->volume <= 0 || position >= d->start + d->duration) {
        return {};
    }
    // Probe the heard position, independent of how far ahead the output buffer
    // was rendered. Four 50 ms windows cover a 160 ms tail and 40 ms lookahead.
    // A seek or an A/B boundary must not revive notes outside the selected span.
    const bool looping = d->b > d->a;
    const double begin = (looping && position < d->base ? d->a : d->base) - d->start;
    const double end = looping ? d->b - d->start : d->duration;
    const double cursor = position - d->start;
    struct Window {
        double start, stop, reference;
    };
    std::array<Window, 4> windows;
    int count = 0;
    for (int i = -160; i < 40; i += 50) {
        const auto start = std::max(begin, cursor + i * d->speed);
        const auto stop = std::min(end, cursor + (i + 50) * d->speed);
        if (start < stop) {
            windows[count++] = {start, stop, d->original->power(start, stop)};
        }
    }
    QJsonArray ids;
    const auto probe = [&](const QString &id, const Recording &source, double gain) {
        const bool drum = id == "drums" || id == "kick" || id == "snare" || id == "hats" || id == "cymbals";
        bool lastWeak = false, lastStrong = false;
        for (int i = 0; i < count; ++i) {
            const auto &w = windows[i];
            const double power = source.power(w.start, w.stop) * gain * gain;
            // -54 dBFS floor, then -20 dB relative to the song for onset and
            // -25 dB for support. Percussion may occupy a single short window.
            const bool weak = power * d->volume * d->volume >= .002 * .002 && power >= .00316 * w.reference;
            const bool strong = weak && power >= .01 * w.reference;
            if ((strong && (lastWeak || drum || count == 1)) || (weak && lastStrong)) {
                ids.append(id);
                break;
            }
            lastWeak = weak;
            lastStrong = strong;
        }
    };
    if (d->channels.front().recording == d->original.get()) {
        // Original playback bypasses the mixer. Its separated recordings still
        // identify the performers; synthesized child tracks would double them.
        for (auto it = d->tracks.cbegin(); it != d->tracks.cend(); ++it) {
            if (it.value()->audio) {
                probe(it.key(), *it.value()->audio, 1.);
            }
        }
    } else {
        for (const auto &channel : d->channels) {
            probe(channel.id, *channel.recording, channel.gain);
        }
    }
    return ids;
}

void RehearsalAudio::Stream::setVolume(double value) {
    if (std::isfinite(value)) {
        d->volume = std::clamp(value, 0., 1.);
        dirty = true;
    }
}
void RehearsalAudio::Stream::setRate(double value) {
    if (!std::isfinite(value)) {
        return;
    }
    value = std::clamp(value, .5, 2.);
    if (value != d->speed) {
        d->speed = value;
        seek(d->position);
        dirty = true;
    }
}

void RehearsalAudio::Stream::refreshDevices() {
    if (!loaded()) {
        return;
    }
    const auto update = [](QList<QAudioDevice> &saved, int &index, const QList<QAudioDevice> &devices) {
        const auto wanted = saved.value(index).id();
        saved = devices;
        index = devices.isEmpty() ? -1 : 0;
        for (int i = 0; i < devices.size(); ++i) {
            if (devices[i].id() == wanted) {
                index = i;
                return false;
            }
            if (devices[i].isDefault()) {
                index = i;
            }
        }
        return !wanted.isEmpty();
    };
    const bool inputLost = update(d->inputs, d->input, QMediaDevices::audioInputs());
    const bool outputLost = update(d->outputs, d->output, QMediaDevices::audioOutputs());
    inputNames = descriptions(d->inputs);
    outputNames = descriptions(d->outputs);
    if (inputLost || outputLost) {
        // 避免拔出耳机后意外在扬声器播放耳返或悄悄改用另一只麦克风。
        setMic(false);
        if (outputLost) {
            stopOutput();
        }
        d->error = QStringLiteral("音频设备已断开，请重新选择设备");
    }
    dirty = true;
}
void RehearsalAudio::Stream::setInputIndex(int index) {
    if (index >= 0 && index < d->inputs.size() && index != d->input) {
        const bool on = mic();
        setMic(false);
        d->input = index;
        if (on) {
            setMic(true);
        }
        dirty = true;
    }
}
void RehearsalAudio::Stream::setOutputIndex(int index) {
    if (index >= 0 && index < d->outputs.size() && index != d->output) {
        stopCalibration();
        setMonitor(false);
        d->output = index;
        if (playing()) {
            startOutput();
        }
        dirty = true;
    }
}

void RehearsalAudio::Stream::setMonitor(bool enabled) {
    d->monitor = enabled && mic();
    d->feedback.clear();
    d->feedbackIndex = 0;
    dirty = true;
}
void RehearsalAudio::Stream::setMonitorVolume(double value) {
    if (std::isfinite(value)) {
        d->monitorVolume = std::clamp(value, 0., 1.);
        dirty = true;
    }
}
void RehearsalAudio::Stream::setLatencyMs(double value) {
    if (std::isfinite(value)) {
        d->latency = std::clamp(value, -1000., 1000.);
        dirty = true;
    }
}

void RehearsalAudio::Stream::setMic(bool enabled) {
    if (!enabled) {
        stopCalibration();
        if (!mic()) {
            return;
        }
        d->captureRemainder.clear();
        d->source.reset();
        d->reader = nullptr;
        d->monitor = false;
        d->flushVoice();
        if (!playing()) {
            d->timer.stop();
        }
        dirty = true;
        return;
    }
    if (!loaded() || mic()) {
        return;
    }
    const auto device = d->inputs.value(d->input);
    if (!device.isNull() && device.preferredFormat().isValid()) {
        d->source = std::make_unique<QAudioSource>(device, device.preferredFormat());
        d->source->setBufferSize(d->source->format().bytesForDuration(40000));
        d->reader = d->source->start();
    }
    if (!d->reader || d->source->error() != QtAudio::NoError) {
        d->captureRemainder.clear();
        d->source.reset();
        d->reader = nullptr;
        d->error = QStringLiteral("无法打开麦克风，请检查设备及录音权限");
    } else {
        d->error.clear();
        d->timer.start();
    }
    dirty = true;
}

void RehearsalAudio::Stream::stopOutput() {
    if (d->sink) {
        d->sink->reset();
        d->sink.reset();
    }
    d->writer = nullptr;
    d->pending.clear();
    d->queuedFrames = 0;
    d->feedback.clear();
    d->feedbackIndex = 0;
    if (!mic()) {
        d->timer.stop();
    }
}
void RehearsalAudio::Stream::startOutput() {
    stopCalibration();
    stopOutput();
    d->base = d->position;
    const auto device = d->outputs.value(d->output);
    if (!device.isNull() && device.preferredFormat().isValid()) {
        d->sink = std::make_unique<QAudioSink>(device, device.preferredFormat());
        d->sink->setBufferSize(d->sink->format().bytesForDuration(60000));
        d->writer = d->sink->start();
    }
    if (!d->writer || d->sink->error() != QtAudio::NoError) {
        stopOutput();
        d->error = QStringLiteral("音乐工作室无法打开音频输出，请检查设备");
    } else {
        d->error.clear();
        d->timer.start();
    }
    dirty = true;
}
void RehearsalAudio::Stream::play() {
    if (loaded() && !playing()) {
        if (d->position >= d->start + d->duration) {
            d->position = d->b > d->a ? d->a : d->start;
        }
        startOutput();
    }
}
void RehearsalAudio::Stream::pause() {
    if (playing()) {
        stopOutput();
        dirty = true;
    }
}
void RehearsalAudio::Stream::seek(double ms) {
    if (!loaded() || !std::isfinite(ms)) {
        return;
    }
    d->position = std::clamp(ms, d->start, d->start + d->duration);
    if (d->b > d->a && (d->position < d->a || d->position >= d->b)) {
        d->position = d->a;
    }
    d->base = d->position;
    d->flushVoice();
    if (playing()) {
        startOutput();
    }
    dirty = true;
}
void RehearsalAudio::Stream::loop(double aMs, double bMs) {
    d->a = d->b = 0;
    if (std::isfinite(aMs) && std::isfinite(bMs)) {
        const double a = std::max(aMs, d->start), b = std::min(bMs, d->start + d->duration);
        if (b > a) {
            d->a = a;
            d->b = b;
        }
    }
    seek(d->position);
}
double RehearsalAudio::Stream::songTime(double elapsedMs) const {
    const double t = d->base + elapsedMs * d->speed;
    return d->b > d->a && t >= d->b ? d->a + std::fmod(t - d->a, d->b - d->a) : t;
}

// 所有乐器使用同一输出采样序号，循环在采样边界内完成，时钟不依赖 UI 的帧率。
QByteArray RehearsalAudio::Stream::render(const QAudioFormat &format, qint64 frame, int count) {
    QByteArray result(format.bytesPerFrame() * count, Qt::Uninitialized);
    char *out = result.data();
    const int channels = format.channelCount();
    const double step = 1000. / format.sampleRate();
    const double inputStep = mic() ? double(d->source->format().sampleRate()) / format.sampleRate() : 0.;
    for (int i = 0; i < count; ++i) {
        const double time = songTime((frame + i) * step) - d->start;
        if (time >= d->duration) {
            result.truncate(i * format.bytesPerFrame());
            break;
        }
        float left = 0, right = 0;
        for (const auto &channel : d->channels) {
            channel.recording->add(time, channel.gain, left, right);
        }
        float voice = 0;
        if (d->monitor && d->feedbackIndex < d->feedback.size()) {
            const auto n = qsizetype(d->feedbackIndex);
            voice = float(d->monitorVolume) * std::lerp(d->feedback[n],
                                                        d->feedback[std::min(n + 1, d->feedback.size() - 1)],
                                                        float(d->feedbackIndex - n));
            d->feedbackIndex += inputStep;
        }
        left = float(d->volume) * left + voice;
        right = float(d->volume) * right + voice;
        for (int c = 0; c < channels; ++c) {
            const float v = channels == 1 ? .5f * (left + right) : c == 0 ? left : c == 1 ? right : 0.f;
            encode(out, v, format.sampleFormat());
            out += format.bytesPerSample();
        }
    }
    if (d->feedbackIndex >= 1) {
        const auto consumed = std::min(qsizetype(d->feedbackIndex), d->feedback.size());
        d->feedback.remove(0, consumed);
        d->feedbackIndex -= consumed;
    }
    return result;
}

void RehearsalAudio::Stream::tick() {
    if (mic()) {
        capture();
    }
    if (!playing()) {
        return;
    }
    const auto fail = [this] {
        stopOutput();
        d->error = QStringLiteral("音频输出中断，请检查设备");
        dirty = true;
    };
    if (d->sink->error() != QtAudio::NoError) {
        fail();
        return;
    }
    const auto format = d->sink->format();
    const auto submittedMs = d->queuedFrames * 1000. / format.sampleRate();
    const auto heardMs = std::clamp(d->sink->processedUSecs() / 1000., 0., submittedMs);
    // 在硬件缓冲之前不再堆积额外的音频，耳返时进一步压低目标延迟。
    if (d->pending.isEmpty()) {
        const auto remaining = (d->monitor ? 25. : 55.) - (submittedMs - heardMs);
        const int frames = int(
            std::min<qsizetype>(d->sink->framesFree(), qsizetype(remaining * format.sampleRate() / 1000.)));
        if (frames > 0) {
            d->pending = render(format, d->queuedFrames, frames);
            d->queuedFrames += d->pending.size() / format.bytesPerFrame();
        }
    }
    if (!d->pending.isEmpty()) {
        const auto n = d->writer->write(d->pending);
        if (n < 0) {
            fail();
            return;
        }
        d->pending.remove(0, n);
    }
    if (d->b <= d->a && d->pending.isEmpty() && songTime(submittedMs) >= d->start + d->duration &&
        (heardMs + .1 >= submittedMs || d->sink->state() == QtAudio::IdleState)) {
        stopOutput();
        d->position = d->start + d->duration;
        dirty = true;
        ended = true;
        return;
    }
    const double ms = std::min(songTime(heardMs), d->start + d->duration);
    if (ms < d->position || ms - d->position >= 10.) {
        d->position = ms;
        dirty = true;
    }
}

// YIN 累积均值归一化差函数。取第一个可靠谷底，抛物线插值后得到连续半音。
double RehearsalAudio::detectPitch(const float *samples, int count, int sampleRate) {
    const int low = std::max(2, sampleRate / 1200);
    const int high = std::min(count / 2 - 1, sampleRate / 60);
    if (high <= low) {
        return -1;
    }
    const int window = count - high - 1;
    double energy = 0;
    for (int i = 0; i < window; ++i) {
        energy += samples[i] * samples[i];
    }
    if (energy < window * 1e-5) {
        return -1;
    }
    double total = 0, previous = 1, before = 1;
    for (int lag = 1; lag <= high + 1; ++lag) {
        double difference = 0.;
        for (int i = 0; i < window; ++i) {
            const double delta = samples[i] - samples[i + lag];
            difference += delta * delta;
        }
        total += difference;
        const double value = total > 1e-12 ? lag * difference / total : 1;
        if (lag > low && previous < .16 && previous <= value && previous < before) {
            const double offset = .5 * (before - value) / (before + value - 2 * previous);
            return 69. + 12. * std::log2(sampleRate / (lag - 1 + offset) / 440.);
        }
        before = previous;
        previous = value;
    }
    return -1;
}

void RehearsalAudio::Stream::capture() {
    if (d->source->error() != QtAudio::NoError || d->source->state() == QtAudio::StoppedState) {
        d->error = QStringLiteral("麦克风已断开，请检查设备及录音权限");
        setMic(false);
        return;
    }
    const auto format = d->source->format();
    const int size = format.bytesPerFrame();
    const auto bytes = completeFrames(d->captureRemainder, d->reader->readAll(), size);
    const int factor = std::max(1, format.sampleRate() / 11025);
    const int rate = format.sampleRate() / factor;
    for (qsizetype i = 0; i + size <= bytes.size(); i += size) {
        const auto value = format.normalizedSampleValue(bytes.constData() + i);
        if (d->monitor && playing()) {
            d->feedback.append(value);
        }
        d->sum += value;
        if (++d->accumulated == factor) {
            d->voice.append(float(d->sum / factor));
            if (calibrating()) {
                d->measurement.append(float(d->sum / factor));
            }
            ++d->sinceEstimate;
            d->sum = 0;
            d->accumulated = 0;
        }
    }
    if (calibrating() && (d->measurement.size() >= rate * 13 / 10 || d->calibrationTimer.elapsed() > 1800)) {
        const auto ms = measuredLatency(d->measurement, rate);
        stopCalibration();
        if (ms < 0) {
            d->error = QStringLiteral("未清晰收到校准音，请将一侧耳机靠近麦克风或手动调整");
        } else {
            d->latency = ms;
        }
        dirty = true;
        return;
    }
    if (d->feedback.size() > format.sampleRate() / 20) {
        d->feedback.remove(0, d->feedback.size() - format.sampleRate() / 20);
        d->feedbackIndex = 0;
    }
    const int window = rate / 25; // 40 ms
    if (d->voice.size() < window || d->sinceEstimate < rate / 60) {
        return;
    }
    d->voice.remove(0, d->voice.size() - window);
    d->sinceEstimate = 0;
    double peak = 0;
    for (float value : std::as_const(d->voice)) {
        peak = std::max(peak, std::abs(double(value)));
    }
    d->level = std::min(peak, 1.);
    d->pitch = detectPitch(d->voice.constData(), window, rate);
    dirty = true;
    if (playing()) {
        const double time = d->position - (20. + d->latency) * d->speed;
        if (time >= d->start && time < d->start + d->duration) {
            pitchTime = time;
        }
    }
}

// 30 ms 的低电平扫频，避免用单频的某个相邻周期作为延迟峰值。
float RehearsalAudio::chirp(double seconds) {
    if (seconds < 0 || seconds >= .03) {
        return 0;
    }
    const auto envelope = std::sin(std::numbers::pi * seconds / .03);
    return float(.09 * envelope * envelope *
                 std::sin(2 * std::numbers::pi * (650 + 35000 * seconds) * seconds));
}

double RehearsalAudio::measuredLatency(const QVector<float> &signal, int sampleRate) {
    const int delay = sampleRate / 5, width = sampleRate * 3 / 100;
    QVector<float> reference(width);
    double power = 0;
    for (int i = 0; i < width; ++i) {
        reference[i] = chirp(double(i) / sampleRate);
        power += reference[i] * reference[i];
    }
    double best = .14, latency = -1;
    for (int i = delay; i <= delay + sampleRate && i + width <= signal.size(); ++i) {
        double match = 0, energy = 0;
        for (int j = 0; j < width; ++j) {
            const double x = signal[i + j];
            match += x * reference[j];
            energy += x * x;
        }
        if (energy > width * 1.e-8 && match * match > best * energy * power) {
            best = match * match / (energy * power);
            latency = std::round(1000. * (i - delay) / sampleRate);
        }
    }
    return latency;
}

void RehearsalAudio::Stream::stopCalibration() {
    d->calibrationSink.reset();
    d->calibrationTone.close();
    d->measurement.clear();
}

void RehearsalAudio::Stream::calibrate() {
    if (calibrating()) {
        return;
    }
    const auto device = d->outputs.value(d->output);
    const auto format = device.preferredFormat();
    if (!mic() || playing() || device.isNull() || !format.isValid()) {
        d->error = QStringLiteral("请先暂停歌曲并打开麦克风，确认已连接输出设备");
        dirty = true;
        return;
    }
    QByteArray tone(format.bytesForDuration(300000), Qt::Uninitialized);
    auto *p = tone.data();
    for (int i = 0; i < tone.size() / format.bytesPerFrame(); ++i) {
        const auto value = chirp(double(i) / format.sampleRate() - .2);
        for (int c = 0; c < format.channelCount(); ++c) {
            encode(p, value, format.sampleFormat());
            p += format.bytesPerSample();
        }
    }
    d->calibrationTone.setData(tone);
    d->calibrationTone.open(QIODevice::ReadOnly);
    d->calibrationSink = std::make_unique<QAudioSink>(device, format);
    d->calibrationSink->setBufferSize(format.bytesForDuration(60000));
    // Discard old complete frames but retain any tail for alignment of the next read.
    completeFrames(d->captureRemainder, d->reader->readAll(), d->source->format().bytesPerFrame());
    d->flushVoice();
    d->measurement.clear();
    d->calibrationSink->start(&d->calibrationTone);
    d->calibrationTimer.start();
    d->error.clear();
    if (d->calibrationSink->error() != QtAudio::NoError) {
        stopCalibration();
        d->error = QStringLiteral("无法播放校准音，请检查输出设备");
    }
    dirty = true;
}
