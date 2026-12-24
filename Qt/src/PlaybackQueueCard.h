#pragma once
#include "hud/HudTheme.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QRectF>
#include <functional>

namespace PlaybackQueueCard {
constexpr int VisibleRows = 7;
// 允许最后一首置顶，尾页不足七行时保留空白。
int maximumOffset(int trackCount);
struct Model {
    QRectF bounds;
    QJsonArray tracks;
    QJsonObject current;
    QString cover;
    QString mode;
    QString status;
    int currentIndex = -1;
    int offset = 0;
    // 连续滚动的小数位移（0..rowHeight）与连续轨道比例；为 0/负值时沿用整数 offset。
    double rowShift = 0.;
    double railFraction = -1.;
    bool playing = false;
    bool dark = false;
    bool glass = false;
    std::function<QString(QString)> image;
};
struct Canvas {
    std::function<void(double, double, double, double, QJsonArray)> fill;
    std::function<void(QString, double, double, double, QString, QJsonArray)> text;
    std::function<QString(QString, double, double, QString)> fit;
    std::function<void(double, double, double, double, QString, QString)> hit;
    std::function<void(QString, double, double, double, double)> image;
    std::function<void(QRectF, QJsonArray, HudUi::Shape)> surface;
    std::function<void(QRectF, QString, double, QString, QJsonArray)> centered;
    std::function<void()> save;
    std::function<void(double, double, double, double)> clip;
    std::function<void()> restore;
};
void paint(const Model &model, const Canvas &canvas);
/// 滚动条轨道矩形（屏幕坐标）。绘制与拖动命中用同一份几何，避免两边各算一套。
QRectF scrollRail(const Model &model);
}
