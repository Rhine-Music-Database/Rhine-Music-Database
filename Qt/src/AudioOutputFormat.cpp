#include "AudioOutputFormat.h"
#include <QtGlobal>

namespace AudioOutputFormat {
QAudioFormat select(const QAudioFormat &source, const QAudioFormat &system, const QAudioFormat &preferred,
                    Policy policy, const std::function<bool(const QAudioFormat &)> &supported) {
    if (!source.isValid()) {
        return {};
    }
    // 逐个候选组合实测；设备的 min/max 区间不是格式矩阵。
    if (policy == Policy::Source && supported(source)) {
        return source;
    }
    auto observed = system;
    if (observed.sampleRate() > 0 && !observed.isValid()) {
        observed = source;
        observed.setSampleRate(system.sampleRate());
        observed.setSampleFormat(QAudioFormat::Float);
    }
    for (auto candidate : {observed, preferred}) {
        if (!candidate.isValid()) {
            continue;
        }
        // 端点接受原声道布局时保持单/双声道语义；不因为系统配了环绕声就把音乐上混。
        auto channels = candidate;
        channels.setChannelConfig(source.channelConfig());
        if (source.channelConfig() == QAudioFormat::ChannelConfigUnknown) {
            channels.setChannelCount(source.channelCount());
        }
        auto floating = channels;
        floating.setSampleFormat(QAudioFormat::Float);
        if (supported(floating)) {
            return floating;
        }
        if (supported(channels)) {
            return channels;
        }
        if (supported(candidate)) {
            return candidate;
        }
    }
    return supported(source) ? source : QAudioFormat{};
}

QString describe(int rate, int channels, int sampleFormat) {
    if (rate <= 0 || channels <= 0 || sampleFormat <= 0) {
        return QStringLiteral("未知 / 未打开");
    }
    QString type;
    switch (QAudioFormat::SampleFormat(sampleFormat)) {
    case QAudioFormat::UInt8:
        type = "UInt8";
        break;
    case QAudioFormat::Int16:
        type = "Int16";
        break;
    case QAudioFormat::Int32:
        type = QStringLiteral("Int32 容器");
        break;
    case QAudioFormat::Float:
        type = "Float32";
        break;
    default:
        return QStringLiteral("未知格式");
    }
    return QStringLiteral("%1 Hz / %2 / %3 声道").arg(rate).arg(type).arg(channels);
}

SystemFormat systemFormat(const QByteArray &deviceId, bool isDefault) {
    SystemFormat result;
    if (!isDefault) {
        return result;
    }
    Q_UNUSED(deviceId);
    return result;
}

SystemFormat systemFormat(const QAudioDevice &device) {
    if (device.isNull() || !device.isDefault()) {
        return {};
    }
    return systemFormat(device.id(), true);
}
} // namespace AudioOutputFormat
