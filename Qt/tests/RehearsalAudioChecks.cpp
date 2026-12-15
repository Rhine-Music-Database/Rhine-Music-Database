#include "RehearsalAudio.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QEventLoop>
#include <QFile>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimer>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>

namespace {
bool check(bool condition, const char *message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
    return condition;
}
bool wave(const QString &path, int bits, int pad, int level, int channels = 2, int begin = 0,
          int end = 44100) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    constexpr int rate = 44100;
    const int stride = bits / 8 * channels;
    const int length = (rate + pad) * stride;
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4);
    out << quint32(36 + length + 10);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(channels) << quint32(rate) << quint32(rate * stride)
        << quint16(stride) << quint16(bits);
    out.writeRawData("JUNK", 4);
    out << quint32(1) << quint16(0);
    out.writeRawData("data", 4);
    out << quint32(length);
    for (int i = -pad; i < rate; ++i) {
        const int value = i < begin || i >= end ? 0 : i < rate / 2 ? level : -level;
        for (int channel = 0; channel < channels; ++channel) {
            if (bits == 24) {
                out << quint8(0);
            }
            out << qint16(channel ? -value : value);
        }
    }
    return out.status() == QDataStream::Ok;
}
bool close(double value, double expected) {
    return std::abs(value - expected) < .0001;
}
}

class RehearsalAudioRegression {
  public:
    static bool captureChecks() {
        QByteArray pcm;
        for (int i = 0; i < 96; ++i) {
            pcm.append(char(i));
        }
        // Multipart reads can end inside a sample or between stereo channels.
        for (int stride : {1, 2, 4, 6, 8}) {
            for (int chunk = 1; chunk <= 2 * stride + 1; ++chunk) {
                QByteArray tail, output;
                for (int i = 0; i < pcm.size(); i += chunk) {
                    const auto complete = RehearsalAudio::completeFrames(tail, pcm.mid(i, chunk), stride);
                    if (!check(complete.size() % stride == 0 && tail.size() < stride &&
                                   RehearsalAudio::completeFrames(tail, {}, stride).isEmpty(),
                               "only complete microphone frames reach pitch and monitoring")) {
                        return false;
                    }
                    output.append(complete);
                }
                if (!check(output == pcm && tail.isEmpty(), "split microphone frames retain byte order")) {
                    return false;
                }
            }
        }
        return true;
    }

    static bool pitchChecks() {
        constexpr int rate = 12000;
        QVector<float> samples(rate / 25);
        const auto measure = [&] {
            return RehearsalAudio::detectPitch(samples.constData(), int(samples.size()), rate);
        };
        bool ok = check(measure() == -1, "silence carries no pitch");
        std::mt19937 noise(42);
        for (auto &v : samples) {
            v = float(noise() / double(noise.max()) - .5);
        }
        ok &= check(measure() == -1, "unvoiced noise carries no pitch");
        QVector<float> signal(rate * 13 / 10);
        ok &= check(RehearsalAudio::measuredLatency(signal, rate) == -1, "do not calibrate from silence");
        for (int i = 0; i < signal.size(); ++i) {
            signal[i] = RehearsalAudio::chirp(double(i) / rate - .2 - .162) * .2f;
        }
        ok &= check(RehearsalAudio::measuredLatency(signal, rate) == 162, "measure simulated acoustic delay");
        for (const double hz : {65.4, 110., 261.626, 440., 880., 1100.}) {
            for (int i = 0; i < samples.size(); ++i) {
                const auto phase = 2 * std::numbers::pi * hz * i / rate;
                samples[i] = float(.3 * std::sin(phase) + .12 * std::sin(phase * 2));
            }
            const auto expected = 69. + 12. * std::log2(hz / 440.);
            ok &= check(std::abs(measure() - expected) < .1, "vocal fundamental is within 10 cents");
        }
        return ok;
    }

    static bool activityChecks() {
        QTemporaryDir temp;
        const auto original = temp.filePath("original.wav");
        const auto keys = temp.filePath("piano.wav");
        const auto midi = temp.filePath("piano-preview.wav");
        const auto bleed = temp.filePath("bleed.wav");
        const auto pulse = temp.filePath("note.wav");
        // Keys play only in the first 300 ms, preview from 600 ms. The short
        // pulse fits inside one probe window. Only recorded stems have padding.
        if (!check(temp.isValid() && wave(original, 16, 0, 8192) &&
                       wave(keys, 24, 17640, 4096, 2, 0, 13230) && wave(midi, 16, 0, 4096, 1, 26460) &&
                       wave(bleed, 16, 17640, 600) && wave(pulse, 16, 0, 8192, 1, 11025, 11907),
                   "create timed activity fixtures")) {
            return false;
        }
        RehearsalAudio audio;
        const QJsonArray tracks{QJsonObject{{"id", "piano"}, {"audio", keys}, {"midi", midi}},
                                QJsonObject{{"id", "bass"}, {"audio", bleed}},
                                QJsonObject{{"id", "noise"}, {"midi", pulse}},
                                QJsonObject{{"id", "kick"}, {"midi", pulse}}};
        if (!check(audio.load(original, tracks, 30000., 1000., 400.), "load activity tracks")) {
            return false;
        }
        // No output device is required. Inspect the same meter used while
        // playing, and test the paused guard separately.
        const auto active = [&] { return audio.audibleAtPosition(audio.positionMs()); };
        bool ok = check(audio.activeTracks().isEmpty() && active() == QJsonArray{"piano"},
                        "paused guard, original mix, stereo power, lead-in and bleed rejection");
        ok &= check(audio.audibleAtPosition(30350.) == QJsonArray{"piano"} &&
                        audio.audibleAtPosition(30500.).isEmpty(),
                    "a short rest holds the last attack, a long rest returns to idle");
        audio.seek(30680.);
        ok &= check(active().isEmpty(), "jump into a rest does not keep the previous pose");
        audio.mix(false, {QJsonObject{{"id", "piano"}, {"useMidi", true}}});
        ok &=
            check(active() == QJsonArray{"piano"}, "un-padded mono MIDI activity follows the routed source");
        audio.setVolume(0.);
        ok &= check(active().isEmpty(), "master mute stops playing animation");
        audio.setVolume(1.);
        audio.mix(false, {QJsonObject{{"id", "piano"}, {"useMidi", true}, {"gain", .002}}});
        ok &= check(active().isEmpty(), "attenuated MIDI does not drive a performer");
        audio.seek(30000.);
        audio.mix(false, {QJsonObject{{"id", "piano"}, {"gain", 0.}}, QJsonObject{{"id", "bass"}}});
        ok &= check(active().isEmpty(), "muted and faint channels stay idle");
        audio.mix(false, {QJsonObject{{"id", "noise"}}, QJsonObject{{"id", "kick"}}});
        ok &= check(audio.audibleAtPosition(30350.) == QJsonArray{"kick"},
                    "percussion accepts a single pulse, other instruments need adjacent support");
        audio.seek(30350.);
        ok &= check(active().isEmpty(), "immediate seek ignores skipped attacks");
        audio.loop(30200., 30400.);
        audio.seek(30200.);
        ok &= check(active().isEmpty(), "no anticipation of later hits");
        audio.loop(0., 0.);
        audio.seek(30250.);
        audio.loop(30250., 30260.);
        ok &= check(active().contains("kick"), "short MIDI percussion sounds inside the loop");
        audio.loop(0., 0.);
        audio.seek(30580.);
        audio.mix(false, {QJsonObject{{"id", "piano"}, {"useMidi", true}}});
        audio.loop(30580., 30600.);
        ok &= check(active().isEmpty(), "no lookahead past loop end");
        audio.clear();
        ok &= check(audio.activeTracks().isEmpty() && active().isEmpty(), "unloaded meter has no stale IDs");
        return ok;
    }

    static bool mixChecks() {
        QTemporaryDir temp;
        const auto original = temp.filePath("mix.wav");
        const auto separated = temp.filePath("voice.wav");
        const auto midi = temp.filePath("voice-midi.wav");
        const auto mono = temp.filePath("mono-midi.wav");
        if (!check(temp.isValid() && wave(original, 16, 0, 8192) && wave(separated, 24, 4410, 16384) &&
                       wave(midi, 16, 0, 4096) && wave(mono, 16, 0, 4096, 1),
                   "create mono and stereo WAV fixtures")) {
            return false;
        }
        RehearsalAudio audio;
        QAudioFormat format;
        format.setSampleRate(48000);
        format.setChannelCount(2);
        format.setSampleFormat(QAudioFormat::Float);
        const auto sample = [&](int frame, int channel = 0) {
            const auto data = audio.render(format, frame, 1);
            return data.size() == 8 ? format.normalizedSampleValue(data.constData() + 4 * channel) : -10.f;
        };
        const QJsonArray tracks{QJsonObject{{"id", "v"}, {"audio", separated}, {"midi", midi}},
                                QJsonObject{{"id", "d"}, {"midi", midi}},
                                QJsonObject{{"id", "m"}, {"midi", mono}}};
        bool ok = check(audio.load(original, tracks, 30000., 1000., 100.), "read odd-size chunks and WAV");
        if (!ok) {
            return false;
        }
        ok &= check(audio.loaded() && !audio.playing() && audio.positionMs() == 30000. && !audio.mic() &&
                        !audio.monitor(),
                    "loading opens neither microphone nor output");
        audio.setVolume(1.);
        ok &= check(close(sample(0), .25) && close(sample(0, 1), -.25), "original has no lead-in");
        audio.mix(false, {QJsonObject{{"id", "v"}, {"gain", .5}}, QJsonObject{{"id", "d"}}});
        ok &= check(close(sample(0), .375) && close(sample(0, 1), -.375),
                    "mix padded PCM24 with unpadded synthetic-only track");
        audio.mix(false,
                  {QJsonObject{{"id", "v"}, {"useMidi", true}}, QJsonObject{{"id", "d"}, {"gain", 0}}});
        ok &= check(close(sample(0), .125) && close(sample(24000), -.125),
                    "MIDI replacement and resampling use the same source clock");
        audio.mix(false, {QJsonObject{{"id", "m"}}});
        ok &= check(close(sample(0), .125) && close(sample(0, 1), .125) && close(sample(24000), -.125) &&
                        close(sample(24000, 1), -.125),
                    "mono MIDI previews feed both headphone channels at the original gain and timing");
        audio.mix(false, {});
        ok &= check(close(sample(0), 0.), "muted channel list emits silence");
        audio.mix(true, {});
        audio.seek(30490.);
        audio.loop(30490., 30510.);
        ok &= check(close(sample(0), .25) && close(sample(600), -.25) && close(sample(960), .25),
                    "loop boundaries wrap continuously at output sample rate");
        audio.setRate(2.);
        ok &= check(close(sample(300), -.25) && close(sample(480), .25), "speed changes preserve loop");
        bool worker = false;
        audio.command([&] { worker = QThread::currentThread() != audio.thread(); });
        ok &= check(worker, "audio commands are handled outside the GUI thread");
        int changes = 0;
        const auto connection = QObject::connect(&audio, &RehearsalAudio::changed, [&] { ++changes; });
        audio.setRate(3.);
        audio.setRate(4.);
        QObject::disconnect(connection);
        ok &= check(changes == 0 && audio.rate() == 2., "repeated clamped speeds leave playback unchanged");
        audio.loop(0., 0.);
        audio.seek(30900.);
        ok &= check(audio.render(format, 0, 5000).size() == 2400 * format.bytesPerFrame(),
                    "clip ends at the true source end");
        audio.seek(-200.);
        ok &= check(close(audio.positionMs(), 30000.), "seek uses absolute song time");
        audio.setMonitor(true);
        ok &= check(!audio.monitor(), "monitor cannot activate without consent to use microphone");
        if (QCoreApplication::arguments().contains("--test-output")) {
            // 手动检查实际输出设备，仅向应用的播放流写静音，不改系统音量。
            audio.setVolume(0);
            QEventLoop wait;
            bool finished = false;
            QObject::connect(&audio, &RehearsalAudio::finished, &wait, [&] {
                finished = true;
                wait.quit();
            });
            QTimer::singleShot(3500, &wait, &QEventLoop::quit);
            audio.play();
            if (audio.playing()) {
                // Simulate a blocked GUI. The worker must keep feeding the device.
                QThread::msleep(180);
                audio.command([] {});
                ok &= check(audio.positionMs() > 30000., "playback advances without the GUI event loop");
                if (!finished) {
                    wait.exec();
                }
            }
            ok &= check(finished && !audio.playing() && close(audio.positionMs(), 31000.),
                        "device drains the selected audio and stops at the expected position");
            if (!finished) {
                std::fprintf(stderr, "Output failure at %.1fms: %s\n", audio.positionMs(),
                             qPrintable(audio.error()));
            }

            // Queue playback updates with no GUI loop, then clear while the
            // device is active. Old positions must never revive the session.
            audio.play();
            ok &= check(audio.playing(), "restart the silent output before clearing");
            QThread::msleep(120);
            audio.clear();
            QCoreApplication::processEvents();
            ok &= check(!audio.loaded() && !audio.playing() && audio.positionMs() == 0.,
                        "clearing invalidates queued playback updates");

            // Closing the application can tear down the owner with audio
            // still playing and events in flight. Do not call pause or clear.
            {
                RehearsalAudio closing;
                ok &= check(closing.load(original, tracks, 0., 1000., 100.), "load for active shutdown");
                closing.setVolume(0.);
                closing.play();
                ok &= check(closing.playing(), "start silent output before active shutdown");
                QThread::msleep(80);
            }
            QCoreApplication::processEvents();
        }
        audio.clear();
        ok &= check(!audio.loaded() && !audio.mic() && !audio.playing(), "clear closes the session");
        QFile damaged(midi);
        if (!damaged.open(QFile::WriteOnly) || damaged.write("RIFF") != 4) {
            return false;
        }
        damaged.close();
        ok &= check(!audio.load(original, tracks, 0, 1000., 100.) && !audio.loaded() &&
                        !audio.error().isEmpty(),
                    "truncated result is rejected without leaving the session partially loaded");
        return ok;
    }
};

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return RehearsalAudioRegression::captureChecks() && RehearsalAudioRegression::pitchChecks() &&
                   RehearsalAudioRegression::activityChecks() && RehearsalAudioRegression::mixChecks()
               ? 0
               : 1;
}
