#include "AppBrand.h"
#include "CollectionDetailCard.h"
#include "MusicData.h"
#include <algorithm>
#include <cmath>

namespace CollectionDetailCard {
namespace {
constexpr double ReverseSortOffset = 390;
constexpr double ReverseSortWidth = 104;
constexpr double ToolbarTop = 339;
constexpr double ToolbarHeight = 44;
constexpr double SelectionWidth = 76;
constexpr double SelectionGap = 15;

// 窄屏优先压缩排序按钮，给搜索输入和选择按钮保留独立的触控区域。
double collectionSortInset(double width) {
    return std::clamp(850. - width, 0., 52.);
}

QJsonArray withAlpha(QJsonArray color, double alpha) {
    color[3] = alpha;
    return color;
}

class Painter {
  public:
    Painter(const Model &model, const Canvas &canvas)
        : model(model), canvas(canvas), sx(model.left + 22), sideWidth(model.sidebar - 44),
          right(model.x + model.width), trackCollection(MusicData::isTrackCollection(model.kind)) {
        if (model.dark) {
            paper = {0.08, 0.095, 0.09, 1};
            panel = {0.095, 0.11, 0.10, 1};
            ink = {0.93, 0.94, 0.88, 1};
            muted = {0.65, 0.69, 0.62, 1};
            line = {0.30, 0.34, 0.29, 1};
            soft = {0.16, 0.20, 0.16, 1};
            inverse = {0.12, 0.15, 0.13, 1};
            if (model.glass) {
                const auto palette = HudUi::Glass.palette(true);
                amber = palette.accent;
                ink = palette.ink;
                paper = inverse = palette.surface;
                muted = withAlpha(ink, .73);
                line = withAlpha(ink, .22);
                soft = withAlpha(ink, .095);
            }
        }
    }

    void paint() {
        if (model.drawBackground) {
            canvas.surface(model.bounds, paper, HudUi::Shape::Panel);
        }
        sheet();
        header();
        toolbar();
        table();
        sidebar();
        footer();
    }

  private:
    const Model &model;
    const Canvas &canvas;
    const double sx;
    const double sideWidth;
    const double right;
    const bool trackCollection;
    QJsonArray paper{0.945, 0.941, 0.906, 1};
    QJsonArray panel{0.973, 0.969, 0.933, 1};
    QJsonArray ink{0.133, 0.165, 0.145, 1};
    QJsonArray muted{0.384, 0.42, 0.376, 1};
    QJsonArray line{0.80, 0.808, 0.753, 1};
    QJsonArray soft{0.898, 0.906, 0.855, 1};
    QJsonArray inverse{0.973, 0.969, 0.933, 1};
    QJsonArray amber{0.835, 0.639, 0.282, 1};

    void label(const QString &value, double x, double y, double size, const QJsonArray &color,
               const QString &weight = "regular", double tracking = 0) {
        canvas.text(value, x, y, size, weight, tracking, color);
    }

    void fitted(const QString &value, double x, double y, double size, double width, const QJsonArray &color,
                const QString &weight = "regular") {
        label(canvas.fit(value, size, width, weight), x, y, size, color, weight);
    }

    void rightLabel(const QString &value, double edge, double y, double size, const QJsonArray &color,
                    const QString &weight = "regular", double tracking = 0) {
        const auto width = canvas.measure(value, size, weight);
        label(value, edge - width, y, size, color, weight, tracking);
    }

    void rule(double x, double y, double width, double opacity) {
        canvas.fill(x, y, width, 1, withAlpha(line, opacity));
    }

    void textButton(const Choice &choice, double x, double y, double width, double height, double size,
                    const QJsonArray &color) {
        if (choice.action.isEmpty()) {
            return;
        }
        canvas.hit(x, y, width, height, choice.action, choice.label);
        if (canvas.glassButton) {
            canvas.glassButton({x, y + 2, width, height - 4}, choice.label, size, "regular", color);
            return;
        }
        canvas.text(canvas.fit(choice.label, size, width, "regular"), x, y + (height - size) / 2 - 4, size,
                    "regular", 0, color);
    }

    void rightTextButton(const Choice &choice, double edge, double y, double size, const QJsonArray &color) {
        if (choice.action.isEmpty()) {
            return;
        }
        const auto width = canvas.measure(choice.label, size, "regular");
        canvas.hit(edge - width - 4, y - 6, width + 4, size + 12, choice.action, choice.label);
        label(choice.label, edge - width, y, size, color);
    }

    void outlinedButton(const Choice &choice, double x, double y, double width, double height, double size) {
        if (choice.action.isEmpty()) {
            return;
        }
        if (canvas.glassButton) {
            if (choice.enabled) {
                canvas.hit(x, y, width, height, choice.action,
                           choice.selected ? choice.label + "，已开启" : choice.label);
            }
            const auto color = choice.selected ? amber : ink;
            canvas.glassButton({x, y, width, height}, choice.label, size, "regular", choice.enabled ? color : muted);
            return;
        }
        if (!model.glass) {
            if (choice.selected) {
                canvas.fill(x, y, width, height, soft);
            }
            const auto border = choice.selected ? ink : withAlpha(line, 0.9);
            canvas.fill(x, y, width, 1, border);
            canvas.fill(x, y + height - 1, width, 1, border);
            canvas.fill(x, y, 1, height, border);
            canvas.fill(x + width - 1, y, 1, height, border);
        } else {
            canvas.surface({x, y, width, height}, choice.selected ? withAlpha(amber, .26) : soft,
                           HudUi::Shape::Capsule);
        }
        if (choice.enabled) {
            canvas.hit(x, y, width, height, choice.action,
                       choice.selected ? choice.label + "，已开启" : choice.label);
        }
        const auto title = canvas.fit(choice.label, size, width - 24, "regular");
        const double inset = trackCollection
                                 ? (width - canvas.measure(title, size, "regular")) / 2
                                 : 12.;
        canvas.text(title, x + inset, y + (height - size) / 2 - 4, size, "regular", 0,
                    choice.enabled ? ink : muted);
    }

    void primaryButton(const Choice &choice, double x, double y, double width, double height) {
        if (choice.action.isEmpty()) {
            return;
        }
        if (choice.enabled) {
            canvas.hit(x, y, width, height, choice.action, choice.label);
        }
        if (canvas.glassButton) {
            canvas.glassButton({x, y, width, height}, choice.label, 16, "demibold", choice.enabled ? amber : muted);
            return;
        }
        canvas.surface({x, y, width, height}, choice.enabled ? (model.glass ? amber : ink) : soft,
                       HudUi::Shape::Capsule);
        const auto title = canvas.fit(choice.label, 16, width - 32, "demibold");
        const double inset = trackCollection
                                 ? (width - canvas.measure(title, 16, "demibold")) / 2
                                 : 22.;
        canvas.text(title, x + inset, y + 12, 16, "demibold", 0, choice.enabled ? inverse : muted);
    }

    void sheet() {
        if (model.glass) {
            return;
        }
        if (model.drawBackground) {
            canvas.fill(model.x - 18, model.bounds.y(), model.width + 18, model.bounds.height(), panel);
        }
        // 顶线需要延伸到左边缘，与纵向分隔线在左上角接合成完整外框。
        canvas.fill(model.x - 18, model.bounds.y(), model.width + 18, 3, ink);
        canvas.fill(model.x - 18, model.bounds.y() + 3, 1, model.bounds.height() - 29, withAlpha(line, 0.85));
    }

    QString record() const {
        if (model.kind == "album") {
            return "ALBUM RECORD";
        }
        if (model.kind == "artist") {
            return "ARTIST RECORD";
        }
        return "PLAYLIST RECORD";
    }

    void header() {
        const auto kicker =
            (model.provider.isEmpty() ? QString(RHINE_HUD_BRAND) : model.provider) + " / " + record();
        const auto contentRight = right - 22;
        label(model.glass ? model.provider : kicker, model.x, 268, 11, muted, "regular", 0.8);
        const auto title = canvas.fit(model.title, 32, contentRight - model.x - 190, "bold");
        canvas.text(title, model.x, 284, 32, "bold", -0.6, ink);
        rightLabel(QString::number(model.totalCount), contentRight, 270, 38, ink, "light", -1);
        rightLabel("TRACKS / 曲目", contentRight, 312, 11, muted, "regular", 0.6);
    }

    void toolbar() {
        const auto selectionLeft = right - 22 - SelectionWidth;
        if (model.selecting) {
            primaryButton(model.select, selectionLeft, ToolbarTop, SelectionWidth, ToolbarHeight);
            outlinedButton(model.selectAll, model.x, ToolbarTop, 104, ToolbarHeight, 15);
            double edge = selectionLeft - SelectionGap;
            for (auto it = model.batchActions.crbegin(); it != model.batchActions.crend(); ++it) {
                const double width = it->action == "playlist:remove" ? 82. : 128.;
                edge -= width;
                outlinedButton(*it, edge, ToolbarTop, width, ToolbarHeight, 16);
                edge -= 10;
            }
            fitted(model.selectionTitle, model.x + 119, ToolbarTop + 10, 17, edge - model.x - 119, ink,
                   "demibold");
            return;
        }
        outlinedButton(model.select, selectionLeft, ToolbarTop, SelectionWidth, ToolbarHeight, 16);
        primaryButton(model.playAll, model.x, ToolbarTop, 180, ToolbarHeight);
        const auto inset = trackCollection ? collectionSortInset(model.width) : 0.;
        outlinedButton(model.sort, model.x + 195, ToolbarTop, 180 - inset, ToolbarHeight, 16);
        outlinedButton(model.reverseSort, model.x + ReverseSortOffset - inset, ToolbarTop,
                       ReverseSortWidth, ToolbarHeight, 15);
        const auto search = searchBounds(model.x, model.width);
        const bool showSearch = !model.search.action.isEmpty() && search.width() > 40;
        if (showSearch) {
            searchField(search.x(), search.y(), search.width(), search.height());
        }
        for (int index = 0; index < model.tabs.size(); ++index) {
            const auto &tab = model.tabs.at(index);
            const auto left = model.x + 210 + index * 125;
            canvas.hit(left, 345, 110, 32, tab.action, tab.label);
            label(canvas.fit(tab.label, 13, 110, "regular"), left, 355, 13, tab.selected ? ink : muted);
            if (tab.selected) {
                canvas.fill(left, 377, 42, 3, amber);
            }
        }
        if (!trackCollection) {
            rightLabel("TRACK INDEX / 曲目目录", right - 22, 354, 11, muted, "regular", 0.5);
        }
    }

    void searchField(double x, double y, double width, double height) {
        if (!model.glass) {
            const auto border = withAlpha(line, 0.9);
            canvas.fill(x, y, width, height, model.searchFill.isEmpty() ? soft : model.searchFill);
            canvas.fill(x, y, width, 1, border);
            canvas.fill(x, y + height - 1, width, 1, border);
            canvas.fill(x, y, 1, height, border);
            canvas.fill(x + width - 1, y, 1, height, border);
        } else {
            canvas.surface({x, y, width, height}, model.searchFill.isEmpty() ? soft : model.searchFill,
                           HudUi::Shape::Capsule);
        }
        canvas.hit(x, y, width - 40, height, model.search.action, model.search.label);
        if (!model.searchEditing) {
            canvas.text(canvas.fit(model.search.label, 14, width - 62, "regular"), x + 14, y + 12, 14,
                        "regular", 0, muted);
        }
        if (!model.clearSearch.action.isEmpty()) {
            canvas.hit(x + width - 40, y, 40, height, model.clearSearch.action, model.clearSearch.label);
            canvas.text("×", x + width - 28, y + 8, 22, "regular", 0, muted);
        }
    }

    void table() {
        const auto contentRight = right - 22;
        canvas.fill(model.x, 398, contentRight - model.x, 2, withAlpha(ink, 0.55));
        const auto titleX = model.x + 48;
        const auto artistX = model.x + model.width * 0.55;
        const auto timeEdge = contentRight - 60;
        label(model.selecting ? "选择" : "封面", model.x, 414, 11, muted, "regular", 0.5);
        label("曲目 / TITLE", titleX, 414, 11, muted, "regular", 0.5);
        label("歌手 / ARTIST", artistX, 414, 11, muted, "regular", 0.5);
        rightLabel("时长", timeEdge, 414, 11, muted, "regular", 0.5);
        rule(model.x, 433, contentRight - model.x, 0.25);
        const bool clipped = canvas.save && canvas.clip && canvas.restore;
        if (clipped) {
            canvas.save();
            canvas.clip(model.x - 8, model.rowsY, contentRight - model.x + 16,
                        model.rowCount * model.rowHeight - 2);
        }
        for (int index = 0; index < model.rows.size(); ++index) {
            const auto &row = model.rows.at(index);
            const auto yy = model.rowsY + index * model.rowHeight - model.rowShift;
            if (!row.grip.isEmpty()) {
                canvas.hit(contentRight - 42, yy, 50, model.rowHeight - 2, row.grip, "置顶 " + row.title);
            }
            const auto rowWidth = contentRight - model.x + 16 - (row.grip.isEmpty() ? 0 : 50);
            canvas.hit(model.x - 8, yy, rowWidth, model.rowHeight - 2, row.action, row.label);
        }
        const auto &drag = model.reorder;
        const double origin = model.rowsY - model.firstRow * model.rowHeight - model.rowShift;
        const auto visible = drag.placements(model.firstRow, model.firstRow + int(model.rows.size()),
                                             origin, model.rowHeight, 1.);
        for (const auto &place : visible) {
            const auto row = drag.active() ? model.rowAt(place.index) : model.rows.at(place.index - model.firstRow);
            const double yy = place.top;
            if (place.floating) {
                canvas.save();
                appendLift(*canvas.commands, {model.x, yy, contentRight - model.x, model.rowHeight - 2},
                           drag, model.dark, model.glass);
            } else if (row.checked || (!model.selecting && row.current)) {
                canvas.surface({model.x - 8, yy, contentRight - model.x + 16, model.rowHeight - 2},
                               model.glass ? withAlpha(amber, .18) : soft, HudUi::Shape::Selection);
                if (!model.glass) {
                    canvas.fill(model.x - 8, yy, 3, model.rowHeight - 2, amber);
                }
            }
            const QRectF artwork(model.x, yy + 8, 38, 38);
            canvas.surface(artwork, withAlpha(line, 0.16), HudUi::Shape::Artwork);
            if (!row.image.isEmpty()) {
                canvas.image(row.image, artwork.x(), artwork.y(), artwork.width(), artwork.height());
                if (!model.glass) {
                    const auto border = withAlpha(line, 0.7);
                    canvas.fill(artwork.x(), artwork.y(), artwork.width(), 1, border);
                    canvas.fill(artwork.x(), artwork.bottom() - 1, artwork.width(), 1, border);
                    canvas.fill(artwork.x(), artwork.y(), 1, artwork.height(), border);
                    canvas.fill(artwork.right() - 1, artwork.y(), 1, artwork.height(), border);
                }
            } else if (model.selecting) {
                appendRecordCover(*canvas.commands, artwork, model.glass);
            } else {
                label(row.number, model.x + 13, yy + 18, 11, row.current ? ink : muted);
            }
            if (model.selecting) {
                appendSelectionMark(*canvas.commands, artwork, model.glass, row.checked);
            }
            const auto titleWidth = artistX - titleX - 30;
            if (row.titleNote.isEmpty()) {
                fitted(row.title, titleX, yy + 13, 18, titleWidth, ink, "demibold");
            } else {
                constexpr double noteSize = 13.;
                constexpr double gap = 6.;
                const auto noteWidth = canvas.measure(row.titleNote, noteSize, "regular");
                const auto title = canvas.fit(row.title, 18, titleWidth - noteWidth - gap, "demibold");
                label(title, titleX, yy + 13, 18, ink, "demibold");
                const auto noteX = titleX + canvas.measure(title, 18, "demibold") + gap;
                label(row.titleNote, noteX, yy + 17, noteSize,
                      model.dark ? amber : QJsonArray{.455, .333, .098, 1});
            }
            fitted(row.artist, artistX, yy + 17, 13, timeEdge - artistX - 30, muted);
            const auto stamp = place.floating && drag.count > 1
                                   ? QStringLiteral("%1 首").arg(drag.count) : row.stamp;
            rightLabel(stamp, timeEdge, yy + 18, 12, muted);
            if (!row.grip.isEmpty()) {
                for (int line = -1; line <= 1; ++line) {
                    canvas.fill(contentRight - 30, yy + model.rowHeight / 2 + line * 5, 20, 2, muted);
                }
            } else if (!model.selecting) {
                rightLabel("▷", contentRight, yy + 13, 18, row.current ? amber : muted);
            }
            if (place.floating) {
                canvas.restore();
            } else {
                rule(model.x, yy + model.rowHeight - 1, contentRight - model.x, 0.15);
            }
        }
        if (clipped) {
            canvas.restore();
        }
        if (model.rows.isEmpty() && !model.emptyMessage.isEmpty()) {
            canvas.text(canvas.fit(model.emptyMessage, 22, contentRight - model.x - 100, "demibold"), titleX,
                        500, 22, "demibold", 0, ink);
        }

    }

    void sidebar() {
        if (trackCollection) {
            fitted(model.provider, sx, 322, 12, sideWidth, muted, "demibold");
        } else {
            label(model.glass ? model.artist : "03 / " + record(), sx, 322, 11, muted, "regular", 0.8);
        }
        // 画框式封面：画布尺寸保持传入值，外侧留出统一卡纸与编号行。
        const auto artSize = std::min(model.coverSize, sideWidth - 16);
        const auto artX = sx + (sideWidth - artSize) / 2;
        constexpr double artTop = 352;
        const auto matTop = artTop - 8;
        const auto matHeight = artSize + 30;
        if (!model.glass) {
            canvas.fill(artX - 8, matTop, artSize + 16, matHeight, soft);
            const auto frame = withAlpha(line, 0.9);
            canvas.fill(artX - 8, matTop, artSize + 16, 1, frame);
            canvas.fill(artX - 8, matTop + matHeight - 1, artSize + 16, 1, frame);
            canvas.fill(artX - 8, matTop, 1, matHeight, frame);
            canvas.fill(artX + artSize + 7, matTop, 1, matHeight, frame);
        }
        canvas.image(model.coverKey, artX, artTop, artSize, artSize);
        fitted(model.archiveId, artX, artTop + artSize + 5, 10, artSize, muted);
        const auto titleY = matTop + matHeight + 18;
        if (trackCollection) {
            collectionSidebar(titleY);
            return;
        }
        canvas.text(canvas.fit(model.title, 22, sideWidth, "bold"), sx, titleY, 22, "bold", 0, ink);
        fitted(model.artist, sx, titleY + 36, 13, sideWidth, muted);
        double y = titleY + 68;
        for (const auto &fact : model.facts) {
            label(fact.label, sx, y, 11, muted, "regular", 0.5);
            canvas.text(canvas.fit(fact.value, 13, sideWidth, "regular"), sx, y + 19, 13, "regular", 0, ink);
            y += 40;
        }
        if (!model.quote.isEmpty()) {
            rule(sx, y + 14, sideWidth, 0.35);
            const auto lines = canvas.wrap(model.quote, sideWidth, 12, "regular");
            for (int index = 0; index < std::min(2, int(lines.size())); ++index) {
                label(lines.at(index), sx, y + 28 + index * 22, 12, muted);
            }
        }
        if (!model.subscribe.action.isEmpty()) {
            rule(sx, 900, sideWidth, 0.3);
            canvas.hit(sx, 904, sideWidth, 40, model.subscribe.action, model.subscribe.label);
            canvas.text(canvas.fit(model.subscribe.label, 14, sideWidth, "regular"), sx, 914, 14, "regular",
                        0, model.subscribe.selected ? amber : ink);
        }
    }

    void collectionSidebar(double y) {
        fitted(model.artist, sx, y, 16, sideWidth, ink, "demibold");
        y += 32;
        if (model.selecting) {
            const auto lines = canvas.wrap(model.selectionHint, sideWidth, 14, "regular");
            for (const auto &line : lines) {
                label(line, sx, y, 14, muted);
                y += 22;
            }
            return;
        }
        if (!model.subscribe.action.isEmpty()) {
            outlinedButton(model.subscribe, sx, y, sideWidth, 44, 15);
            y += 52;
        }
        if (!model.options.action.isEmpty()) {
            outlinedButton(model.options, sx, y, sideWidth, 44, 15);
            y += 48;
        }
        if (model.options.selected) {
            for (const auto &choice : {model.returnToPlayback, model.rename, model.source, model.remove}) {
                if (!choice.action.isEmpty()) {
                    textButton(choice, sx, y, sideWidth, 44, 14, ink);
                    y += 44;
                }
            }
        } else {
            const auto quote = model.quote.isEmpty() || model.quote == "暂无简介"
                                   ? QStringList{}
                                   : canvas.wrap(model.quote, sideWidth, 14, "regular");
            // 备注来源单独占一行，至少保留下一行正文。空间不足时先截短较长的字段。
            const double quoteHeight = quote.isEmpty() ? 0 : 12 + 28 + (quote.size() > 1 ? 23 : 0);
            const double factsBottom = model.bounds.bottom() - quoteHeight;
            for (const auto &fact : model.facts) {
                constexpr double oneLineHeight = 22 + 19 + 8;
                if (y + oneLineHeight > factsBottom) {
                    break;
                }
                const auto lines = canvas.wrap(fact.value, sideWidth, 13, "regular");
                const int available = y + oneLineHeight + 19 <= factsBottom ? 2 : 1;
                const int maxLines = std::min(available, int(lines.size()));
                label(fact.label, sx, y + 4, 11, muted, "regular", 0.5);
                y += 22;
                for (int index = 0; index < maxLines; ++index) {
                    const auto lineText =
                        index == maxLines - 1 && lines.size() > maxLines
                            ? canvas.fit(lines.at(index) + QStringLiteral("…"), 13, sideWidth, "regular")
                            : lines.at(index);
                    label(lineText, sx, y, 13, ink);
                    y += 19;
                }
                y += 8;
            }
            if (!quote.isEmpty()) {
                if (!model.facts.isEmpty()) {
                    rule(sx, y + 2, sideWidth, 0.35);
                    y += 12;
                }
                for (const auto &line : quote) {
                    if (y + 28 > model.bounds.bottom()) {
                        break;
                    }
                    label(line, sx, y + 6, 14, muted);
                    y += 23;
                }
            }
        }
    }

    void footer() {
        const auto contentRight = right - 22;
        const auto moreVisible = !model.more.action.isEmpty();
        if (!model.selecting) {
            fitted(model.hint, model.x, 934, 12, contentRight - model.x - (moreVisible ? 360.0 : 220.0), muted);
        }
        if (moreVisible) {
            outlinedButton(model.more, contentRight - 150, 922, 150, 32, 12);
        }
        if (!trackCollection) {
            rightTextButton(model.source, moreVisible ? contentRight - 170 : contentRight, 931, 11, ink);
        }
    }
};
}

void Reorder::advance(double time, bool reduced) {
    const auto ease = [time, reduced](double &start, double duration) {
        if (start < 0.) {
            start = time;
        }
        const auto t = reduced ? 1. : std::clamp((time - start) / duration, 0., 1.);
        return 1. - (1. - t) * (1. - t) * (1. - t);
    };
    shift = ease(shiftStart, .16);
    elevation = dropping ? 1. - ease(dropStart, .17) : ease(liftStart, .12);
    if (dropping && elevation <= 0.) {
        *this = {};
    }
}

double Reorder::position(int slot) const {
    return origins[slot] + (slot - origins[slot]) * shift;
}

void Reorder::retarget(QVector<int> next, int from, int to, int moved) {
    // 反向或连续跨行时，从上一帧的可见位置接着走，避免先跳到上个落点。
    QVector<double> previous(order.size());
    for (int slot = 0; slot < order.size(); ++slot) {
        previous[order[slot]] = position(slot);
    }
    order = std::move(next);
    origins.resize(order.size());
    for (int slot = 0; slot < order.size(); ++slot) {
        origins[slot] = previous.isEmpty() ? order[slot] : previous[order[slot]];
    }
    source = from;
    target = to;
    count = moved;
    landing = int(order.indexOf(from));
    shift = 0.;
    shiftStart = -1.;
}

/** 普通行先画，浮起的行始终最后画。滚出视口时也保留手指下的原曲目。 */
QVector<Placement> Reorder::placements(int first, int last, double top, double height, double unit) const {
    QVector<Placement> result;
    const int begin = active() ? std::max(0, first - 1) : first;
    const int end = active() ? std::min(int(order.size()), last + 1) : last;
    for (int slot = begin; slot < end; ++slot) {
        if (active() && slot == landing) {
            continue;
        }
        const auto row = active() ? order[slot] : slot;
        result.append({row, top + (active() ? position(slot) : slot) * height});
    }
    if (active()) {
        const double destination = top + landing * height;
        const double pointer = centerY / unit - height / 2;
        const double y = dropping ? destination + (pointer - destination) * elevation : pointer;
        result.append({source, y, true});
    }
    return result;
}

void appendSelectionMark(QJsonArray &commands, const QRectF &bounds, bool glass, bool checked) {
    const QJsonArray white{1., 1., 1., 1.};
    const QJsonArray shade{0., 0., 0., checked ? .48 : .35};
    const auto center = bounds.center();
    if (checked) {
        const auto radius = glass ? HudUi::Glass.radius(HudUi::Shape::Artwork, bounds) : 0.;
        commands.append(QJsonArray{"fill-path", HudUi::roundedRectPath(bounds, radius), shade});
        commands.append(QJsonArray{"save"});
        commands.append(QJsonArray{"translate", center.x(), center.y()});
        commands.append(QJsonArray{"path", "M -9 0 L -3 6 L 10 -7", 3., white});
        commands.append(QJsonArray{"restore"});
    } else {
        const double x = bounds.right() - 16;
        const double y = bounds.bottom() - 16;
        commands.append(QJsonArray{"ellipse", shade, x, y, 14, 14});
        commands.append(QJsonArray{"ellipse-stroke", white, x + 1, y + 1, 12, 12, 1.5});
    }
}

// 调用方在行的 save/restore 内绘制背板、阴影和整行缩放，封面与文字共用同一个变换。
void appendLift(QJsonArray &commands, QRectF bounds, const Reorder &drag, bool dark, bool glass,
                LiftBackground background) {
    const auto lift = drag.elevation;
    const auto center = bounds.center();
    const double scale = 1. + std::min(.025, 10. / bounds.width()) * lift;
    commands.append(QJsonArray{"translate", center.x(), center.y()});
    commands.append(QJsonArray{"scale", scale, scale});
    commands.append(QJsonArray{"translate", -center.x(), -center.y()});
    const double radius = glass ? 12. : 1.;
    for (int depth = 4; depth > 0; --depth) {
        const double spread = depth * lift;
        const auto shadow = bounds.adjusted(-spread, -spread, spread, spread).translated(0., 1.5 * spread);
        commands.append(QJsonArray{"fill-path", HudUi::roundedRectPath(shadow, radius + spread),
                                   QJsonArray{0., 0., 0., (dark || glass ? .15 : .065) * lift}});
    }
    const auto outline = HudUi::roundedRectPath(bounds, radius);
    if (background == LiftBackground::Page) {
        // 只清除浮起行下方的 HUD，避免相邻行透字，让下层的动态背景在拖动时保持连续。
        commands.append(QJsonArray{"clear-path", outline});
        return;
    }
    const auto color = glass ? QJsonArray{.15, .21, .30, 1.}
                             : dark ? QJsonArray{.20, .245, .21, 1.} : QJsonArray{1., .995, .958, 1.};
    commands.append(QJsonArray{"fill-path", outline, color});
}

/** 缺图时用同一张矢量唱片替代空白方块，按封面实际尺寸绘制沟槽与中心标。 */
void appendRecordCover(QJsonArray &commands, const QRectF &bounds, bool glass) {
    const auto edge = bounds.width();
    const auto center = bounds.center();
    const QJsonArray accent = glass ? QJsonArray{.43, .706, 1., 1.} : QJsonArray{.835, .639, .282, 1.};
    const QJsonArray vinyl{.11, .15, .135, 1.};
    const QJsonArray groove{.89, .92, .86, .27};
    const auto disc = [&](double radius, const QJsonArray &color, bool outline) {
        const double r = radius * edge;
        QJsonArray op{outline ? "ellipse-stroke" : "ellipse", color, center.x() - r, center.y() - r,
                      2 * r, 2 * r};
        if (outline) {
            op.append(std::max(.75, edge / 180.));
        }
        commands.append(op);
    };
    disc(.405, vinyl, false);
    for (const double radius : {.405, .36, .34, .29, .25, .23, .16}) {
        disc(radius, groove, true);
    }
    disc(.125, accent, false);
    disc(.024, vinyl, false);
}

QRectF searchBounds(double trackLeft, double trackWidth) {
    const auto offset = ReverseSortOffset + ReverseSortWidth + 15 - collectionSortInset(trackWidth);
    const auto available = trackWidth - offset - 22 - SelectionWidth - SelectionGap;
    return {trackLeft + offset, ToolbarTop, std::clamp(available, 0., 270.), ToolbarHeight};
}

/** 只绘制详情卡内部；外框、滚动和动作路由仍由宿主控制器决定。 */
void paint(const Model &model, const Canvas &canvas) {
    Painter(model, canvas).paint();
}
}
