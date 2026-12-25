#include "SongDetailCard.h"
#include <algorithm>

namespace SongDetailCard {
namespace {
QJsonArray ink(bool dark) {
    return dark ? QJsonArray{0.92, 0.93, 0.88, 1} : QJsonArray{0.133, 0.165, 0.145, 1};
}

void rule(const Model &model, const Canvas &canvas, double y, double opacity) {
    auto color = ink(model.dark);
    color[3] = opacity;
    canvas.fill(model.x, y, model.width, 1, color);
}

constexpr double cachedTagWidth = 60.;
constexpr double cachedTagHeight = 20.;
constexpr double cachedTagGap = 8.;

void paintCachedTag(const Model &model, const Canvas &canvas, double x, double y) {
    const QJsonArray tagBg =
        model.dark ? QJsonArray{0.24, 0.28, 0.22, 1} : QJsonArray{0.898, 0.906, 0.855, 1};
    const QJsonArray tagBorder =
        model.dark ? QJsonArray{0.39, 0.43, 0.36, 1} : QJsonArray{0.800, 0.808, 0.753, 1};
    const QJsonArray tagInk =
        model.dark ? QJsonArray{0.89, 0.72, 0.36, 1} : QJsonArray{0.502, 0.337, 0.0, 1};
    canvas.fill(x, y, cachedTagWidth, cachedTagHeight, tagBg);
    canvas.fill(x, y, cachedTagWidth, 1, tagBorder);
    canvas.fill(x, y + cachedTagHeight - 1, cachedTagWidth, 1, tagBorder);
    canvas.fill(x, y, 1, cachedTagHeight, tagBorder);
    canvas.fill(x + cachedTagWidth - 1, y, 1, cachedTagHeight, tagBorder);
    canvas.text(QStringLiteral("本地缓存"), x + 8, y + 3, 11, "demibold", tagInk);
}

void paintQuality(const Model &model, const Canvas &canvas, double x, double textY, double badgeY,
                  double available) {
    const bool showCachedTag = !model.local && model.cached && !model.quality.isEmpty();
    const auto room = available - (showCachedTag ? cachedTagWidth + cachedTagGap : 0.);
    if (model.badgeWidth > 0) {
        const auto width = std::min(model.badgeWidth, std::max(24., room));
        canvas.image(model.badgeKey, x, badgeY, width, 22);
        if (showCachedTag) {
            paintCachedTag(model, canvas, x + width + cachedTagGap, badgeY + 1);
        }
    } else {
        const auto value = model.quality.isEmpty() ? QStringLiteral("暂无") : model.quality;
        const auto textWidth = std::max(40., room);
        canvas.limited(value, x, textY, 15, textWidth, "regular");
        if (showCachedTag) {
            const auto measured = std::min(model.qualityTextWidth, textWidth);
            paintCachedTag(model, canvas, x + measured + cachedTagGap, textY);
        }
    }
}

}

double paintRehearsal(const HudUi::Context &ui, const Action &action, double right, double top) {
    if (action.route.isEmpty()) {
        return 0.;
    }
    const auto width = std::max(100., ui.canvas.measure(action.label, 15, "demibold") + 36.);
    ui.button({right - width, top, width, 36.}, action);
    return width + 12.;
}

double paintOverview(const Model &model, const HudUi::Context &ui) {
    const auto &theme = ui.components;
    const auto &canvas = ui.canvas;
    const auto &foreground = ui.colors.ink;
    auto muted = foreground;
    muted[3] = .72;
    const auto &actions = model.actions;
    const bool favorite = !actions.favorite.route.isEmpty();
    const auto titleWidth = model.width - (favorite ? theme.favoriteInset : 0.);
    const auto titleSize = std::min(theme.titleSize, 40. / model.textScale);
    const auto titleStep = titleSize * model.textScale + 8;
    HudUi::Column column{model.x, theme.titleTop, model.width};
    const auto title = column.take(std::max(1, int(model.titleLines.size())) * titleStep, 4);
    for (int index = 0; index < model.titleLines.size(); ++index) {
        canvas.limited(model.titleLines.at(index), title.x(), title.y() + index * titleStep, titleSize,
                       titleWidth, "bold");
    }
    const auto artistRow = column.take(42);
    const auto artist = model.artistLink.route.isEmpty() ? Action{model.artist, {}} : model.artistLink;
    const auto inset = paintRehearsal(ui, actions.rehearsal, artistRow.right(), artistRow.y());
    canvas.link(artist, artistRow.x(), artistRow.y(), 18, artistRow.width() - inset);
    const auto favoriteRect = theme.header(ui, title, model.showSongId ? model.id : QString{}, favorite);
    if (favorite) {
        canvas.favorite(favoriteRect, actions.liked);
        canvas.bind(favoriteRect, {actions.liked ? "取消喜欢" : "喜欢", actions.favorite.route});
    }

    theme.actions(ui, column, actions.play, actions.playlist, actions.extra, actions.expanded);
    const auto fieldsY = column.take(69).top();
    const double timeX = model.x + model.width * 0.45;
    const double qualityX = model.x + model.width * 0.67;
    const bool bilingual = theme.bilingual && model.width >= 470;
    canvas.text(bilingual ? "ALBUM / 所属专辑" : "所属专辑", model.x, fieldsY, 10, "regular", muted);
    canvas.text(bilingual ? "DURATION / 时长" : "时长", timeX, fieldsY, 10, "regular", muted);
    canvas.text(bilingual ? "QUALITY / 音质" : "音质", qualityX, fieldsY, 10, "regular", muted);
    const auto album = model.albumLink.route.isEmpty()
                           ? Action{model.album.isEmpty() ? QStringLiteral("暂无") : model.album, {}}
                           : model.albumLink;
    const double valueY = fieldsY + 23;
    canvas.link(album, model.x, valueY, 15, timeX - model.x - 12);
    canvas.limited(model.duration, timeX, valueY, 15, qualityX - timeX - 12, "regular");
    const double qualityWidth = model.x + model.width - qualityX;
    paintQuality(model, canvas, qualityX, valueY, valueY + 1, qualityWidth);
    if (!model.local && !model.quality.isEmpty()) {
        canvas.hit(qualityX, valueY - 4, qualityWidth, 30, "quality:open", "音质说明与切换");
    }

    const double headingY = column.top;
    const auto heading = model.local                     ? QStringLiteral("文件信息")
                         : model.overviewTitle.isEmpty() ? QStringLiteral("歌曲百科")
                                                         : model.overviewTitle;
    canvas.text(canvas.fit(heading, 14, model.width, "demibold"), model.x, headingY, 14, "demibold", foreground);
    rule(model, canvas, headingY + 26, 0.22);
    return headingY + 38;
}
}
