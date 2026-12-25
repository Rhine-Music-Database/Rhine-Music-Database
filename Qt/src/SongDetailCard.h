#pragma once
#include <QJsonArray>
#include <QString>
#include <QStringList>
#include <QVector>
#include "hud/HudTheme.h"

// 只描述歌曲卡片的显示值与已有动作，不持有播放器、账号或网络对象。
namespace SongDetailCard {
using Action = HudUi::Action;
using Canvas = HudUi::Canvas;

struct SongActions {
    Action play;
    Action favorite;
    Action rehearsal;
    Action playlist;
    QVector<Action> extra;
    Action artist;
    Action album;
    bool liked = false;
    bool expanded = false;
};

struct Model {
    double x = 0.0;
    double width = 0.0;
    bool dark = false;
    bool local = false;
    bool showSongId = false;
    QString id;
    QString title;
    QStringList titleLines;
    QString artist;
    QString album;
    QString duration;
    QString overviewTitle;
    QString quality;
    QString badgeKey;
    double badgeWidth = 0;
    double qualityTextWidth = 0;
    bool cached = false;
    SongActions actions;
    Action artistLink;
    Action albumLink;
    double textScale = 1.;
};
double paintRehearsal(const HudUi::Context &ui, const Action &action, double right, double top);
double paintOverview(const Model &model, const HudUi::Context &ui);
}
