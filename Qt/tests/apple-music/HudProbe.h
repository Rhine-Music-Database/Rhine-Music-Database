#pragma once
#include "Glyphs.h"
#include "Host.h"
#include "NativeHud.h"
#include <QFile>
#include <QJsonDocument>
#include <QPainter>

namespace AppleProbe {
// 通过现有命令渲染器离屏生成图像，并记录实际命中区，避免依靠文字搜索判断交互。
inline bool capturePage(NativeHud &hud, Glyphs &glyphs, Host &host, const QString &name) {
    const auto root = qEnvironmentVariable("RHINE_APPLE_P0_OUTPUT");
    if (root.isEmpty()) {
        return true;
    }
    const auto previous = hud.dark;
    for (bool dark : {false, true}) {
        hud.dark = dark;
        hud.draw({{"mode", "detail"}, {"detail", 1}}, 1600., 7., 1600.);
        QImage image(1600, 1080, QImage::Format_ARGB32_Premultiplied);
        image.fill(dark ? QColor("#171717") : QColor("#faf9f2"));
        QPainter painter(&image);
        glyphs.commands(painter, hud.commands, [&host](QString key) { return host.image(key); });
        painter.end();
        const auto path = root + "/" + name + (dark ? ".dark" : ".light");
        QFile file(path + ".json");
        QJsonArray tabs;
        for (const auto &value : hud.hits) {
            const auto hit = value.toObject();
            if (hit["action"].toString().startsWith("tab:")) {
                tabs.append(hit);
            }
        }
        const auto data = QJsonDocument(tabs).toJson();
        if (!image.save(path + ".png") || !file.open(QIODevice::WriteOnly) ||
            file.write(data) != data.size()) {
            return false;
        }
    }
    hud.dark = previous;
    return true;
}
}
