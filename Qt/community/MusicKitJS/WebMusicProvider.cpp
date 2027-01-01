#include "WebMusic.h"
#include "AppleSource.h"
#include <utility>

QJsonObject WebMusic::descriptor() {
    const QJsonObject strings{{"loginHint", "请在 Apple 官方窗口中完成登录"},
                              {"accountNote", "通过 Apple 官方页面授权，播放需要有效订阅"},
                              {"unknown", "已连接 · 播放和音质由 Apple Music 控制"}};
    auto source = AppleMusic::sourceDescriptor(AppleMusic::SourceMode::Web, Id, strings);
    auto quality = source["quality"].toObject();
    quality["labels"] = QJsonObject{{"system", "跟随 Apple Music"}};
    source["quality"] = quality;
    return source;
}

// 与原生 MusicKit 的曲目回退顺序一致。目录能力不能当成 WebKit 当前解码的音质。
QString WebMusic::catalogQuality(const QJsonObject &song) {
    const auto variants = song["audioVariants"].toArray();
    static const std::pair<QString, QString> labels[] = {
        {"hi-res-lossless", "最高支持高解析度无损"}, {"lossless", "最高支持无损"},
        {"dolby-atmos", "支持杜比全景声"},           {"dolby-audio", "支持杜比音频"},
        {"spatial-audio", "支持空间音频"},           {"lossy-stereo", "支持立体声"},
    };
    for (const auto &[key, label] : labels) {
        if (variants.contains(key)) {
            return label;
        }
    }
    return {};
}
