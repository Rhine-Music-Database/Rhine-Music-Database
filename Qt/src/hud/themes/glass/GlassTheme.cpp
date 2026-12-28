#include "hud/HudTheme.h"
#include <algorithm>

namespace HudUi {
namespace {
// 透明主题固定为深色。浅色莱茵也可能使用原生 Spotlight 材质。
Palette palette(bool) {
    return {{.956, .969, .988, 1}, {110. / 255., 180. / 255., 1, 1}, {.098, .141, .204, .96}};
}

QJsonArray tint(QJsonArray color, double alpha) {
    color[3] = alpha;
    return color;
}

QRectF header(const Context &ui, const QRectF &title, const QString &id, bool favorite) {
    const auto width = title.width() - (favorite ? 52 : 0);
    if (!id.isEmpty()) {
        ui.canvas.text(ui.canvas.fit("ID · " + id, 11, width, "regular"), title.x(), title.y() - 21, 11,
                       "regular", tint(ui.colors.ink, .68));
    }
    const QRectF rect(title.right() - 42, title.y() - 2, 42, 42);
    if (favorite) {
        ui.canvas.rounded(rect, 21, tint(ui.colors.ink, .09));
    }
    return rect;
}

void tabs(const Context &ui, const QRectF &bounds, const Tabs &tabs) {
    const auto rail = bounds.adjusted(20, 9, -20, 4);
    const auto inner = rail.adjusted(3, 3, -3, -3);
    const auto width = inner.width() / tabs.items.size();
    const auto segment = [&](int index) {
        return QRectF(inner.x() + index * width, inner.y(), width, inner.height());
    };
    int selected = 0;
    int previous = -1;
    for (int index = 0; index < tabs.items.size(); ++index) {
        const auto page = tabs.items.at(index).page;
        if (page == tabs.selected) {
            selected = index;
        }
        if (page == tabs.previous) {
            previous = index;
        }
    }

    ui.canvas.rounded(rail, rail.height() / 2, tint(ui.colors.ink, .075));
    auto thumb = segment(selected);
    if (previous >= 0) {
        thumb.translate((previous - selected) * width * tabs.remaining, 0);
    }
    ui.canvas.rounded(thumb, thumb.height() / 2, tint(ui.colors.ink, .16));
    for (int index = 0; index < tabs.items.size(); ++index) {
        const auto &tab = tabs.items.at(index);
        const bool active = index == selected;
        const auto rect = segment(index);
        ui.canvas.centered(rect, tab.title, std::min(14., 19. / ui.env.textScale),
                           active ? "demibold" : "regular", tint(ui.colors.ink, active ? 1. : .78));
        ui.canvas.bind(rect.adjusted(0, -6, 0, 6), {tab.title, tab.route});
    }
}

void button(const Context &ui, const QRectF &rect, const Action &action, ButtonRole role) {
    const bool primary = role == ButtonRole::Primary;
    const auto fill = primary ? ui.colors.accent : tint(ui.colors.ink, .10);
    const auto ink = primary ? ui.colors.surface : ui.colors.ink;
    ui.canvas.rounded(rect, rect.height() / 2, fill);
    ui.canvas.centered(rect, action.label, std::min(15., 21. / ui.env.textScale), "demibold", ink);
}

void actionGroup(const Context &ui, Column &column, const Action &play, const Action &playlist,
                 const QVector<Action> &extra, bool expanded) {
    const auto row = column.take(46, 10);
    const bool hasPlaylist = !playlist.route.isEmpty();
    const double gap = 10;
    const auto available = row.width() - (extra.isEmpty() ? 0. : row.height() + gap);
    const auto width = hasPlaylist ? (available - gap) / 2 : available;
    ui.button({row.x(), row.y(), width, row.height()}, play, ButtonRole::Primary);
    if (hasPlaylist) {
        ui.button({row.x() + width + gap, row.y(), width, row.height()}, playlist);
    }
    if (!extra.isEmpty()) {
        const QRectF more(row.right() - row.height(), row.y(), row.height(), row.height());
        ui.canvas.rounded(more, more.height() / 2, tint(ui.colors.ink, expanded ? .22 : .1));
        for (int offset : {-8, 0, 8}) {
            ui.canvas.rounded({more.center().x() + offset - 2, more.center().y() - 2, 4, 4}, 2,
                              ui.colors.ink);
        }
        ui.canvas.bind(more, {expanded ? "收起更多操作" : "更多操作", "detail:more"});
        // 内联展开，下一段内容按实际高度后移，避免浮层截断或穿透点击。
        if (expanded) {
            for (int index = 0; index < extra.size(); index += 2) {
                const auto line = column.take(40, 8);
                const auto half = (line.width() - gap) / 2;
                ui.button({line.x(), line.y(), half, line.height()}, extra.at(index));
                if (index + 1 < extra.size()) {
                    ui.button({line.x() + half + gap, line.y(), half, line.height()}, extra.at(index + 1));
                }
            }
        }
    }
    column.top += 6;
    ui.canvas.fill(column.x, column.top, column.width, 1, tint(ui.colors.ink, .16));
    column.top += 16;
}

void listRow(const Context &ui, const QRectF &rect, bool selected) {
    if (selected) {
        ui.canvas.rounded(rect.adjusted(0, 1, 0, -1), 14, tint(ui.colors.accent, .21));
    }
}
}
const Theme Glass{.corners = {18, 13, 9, true},
                  .panelRadius = 30,
                  .titleSize = 30,
                  .titleTop = 307,
                  .favoriteInset = 52,
                  .bilingual = false,
                  .header = header,
                  .palette = palette,
                  .button = button,
                  .tabs = tabs,
                  .actions = actionGroup,
                  .listRow = listRow};
}
