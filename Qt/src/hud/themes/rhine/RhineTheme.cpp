#include "hud/HudTheme.h"
#include <algorithm>

namespace HudUi {
namespace {
Palette palette(bool dark) {
    return {dark ? QJsonArray{.92, .93, .88, 1} : QJsonArray{.133, .165, .145, 1},
            {.835, .639, .282, 1},
            dark ? QJsonArray{.08, .095, .09, .96} : QJsonArray{.973, .969, .933, .96}};
}

QRectF header(const Context &ui, const QRectF &title, const QString &id, bool favorite) {
    if (!id.isEmpty()) {
        ui.canvas.limited("ID · " + id, title.x(), 283, 11, title.width() - (favorite ? 48 : 0), "regular");
    }
    auto border = ui.colors.ink;
    border[3] = .22;
    ui.canvas.fill(title.x(), 314, title.width(), 1, border);
    return {title.right() - 40, 273, 40, 37};
}

void tabs(const Context &ui, const QRectF &bounds, const Tabs &tabs) {
    const auto &canvas = ui.canvas;
    const auto count = tabs.items.size();
    const double columns[]{0., 3. / 7., 5. / 7., 1.};
    auto muted = ui.colors.ink;
    muted[3] = .74;
    auto rail = ui.colors.accent;
    rail[3] = .35;
    canvas.fill(bounds.x(), bounds.bottom() - 3, bounds.width(), 3, rail);
    for (int index = 0; index < count; ++index) {
        const auto &item = tabs.items.at(index);
        const auto left = count == 3 ? columns[index] : double(index) / count;
        const auto right = count == 3 ? columns[index + 1] : double(index + 1) / count;
        const QRectF rect(bounds.x() + left * bounds.width(), bounds.y(), (right - left) * bounds.width(),
                          bounds.height());
        const auto x = rect.x() + (index == 0 ? 24. : 0.);
        const bool active = item.page == tabs.selected;
        const auto size = std::min(12., 14. / ui.env.textScale);
        const auto weight = active ? "demibold" : "regular";
        const auto number = QStringLiteral("0%1").arg(index + 1);
        const auto title = item.subtitle + " / " + item.title;
        const auto label = canvas.measure(title, size, weight) <= rect.right() - x - 32 ? title : item.title;
        const auto &color = active ? ui.colors.ink : muted;
        canvas.text(number, x, rect.y() + 13, 10, weight, color);
        canvas.text(label, x + 25, rect.y() + 11, size, weight, color);
        canvas.bind(rect, {number + " " + title, item.route});
        if (active) {
            canvas.fill(rect.x(), rect.bottom() - 3, rect.width(), 3, ui.colors.accent);
        }
    }
}

void listRow(const Context &ui, const QRectF &rect, bool selected) {
    auto color = ui.colors.ink;
    if (selected) {
        color[3] = .09;
        ui.canvas.fill(rect.x(), rect.y(), rect.width(), rect.height(), color);
        ui.canvas.fill(rect.x(), rect.y() + 9, 3, rect.height() - 18, ui.colors.accent);
    }
    color[3] = .16;
    ui.canvas.fill(rect.x(), rect.bottom() - 1, rect.width(), 1, color);
}

void button(const Context &ui, const QRectF &rect, const Action &item, ButtonRole role) {
    const auto &canvas = ui.canvas;
    const auto x = rect.x();
    const auto y = rect.y();
    const auto buttonWidth = rect.width();
    const auto height = rect.height();
    const bool primary = role == ButtonRole::Primary;
    const auto foreground = ui.colors.ink;
    const auto inverse = ui.env.dark ? QJsonArray{.12, .15, .13, 1} : QJsonArray{.973, .969, .933, 1};
    if (primary) {
        canvas.fill(x, y, buttonWidth, height, foreground);
    } else {
        auto border = foreground;
        border[3] = 0.2;
        canvas.fill(x, y, buttonWidth, 1, border);
        canvas.fill(x, y + height - 1, buttonWidth, 1, border);
        canvas.fill(x, y, 1, height, border);
        canvas.fill(x + buttonWidth - 1, y, 1, height, border);
    }
    const auto color = primary ? inverse : foreground;
    constexpr double inset = 12.;
    const auto labelWidth = buttonWidth - inset * 2;
    constexpr double size = 14.;
    const auto weight = primary ? QStringLiteral("demibold") : QStringLiteral("regular");
    const auto label = canvas.fit(item.label, size, labelWidth, weight);
    canvas.text(label, x + inset, rect.center().y() - 3 - size * ui.env.textScale / 2, size, weight, color);
}

void actionRow(const Context &ui, const QRectF &row, const QVector<Action> &items, bool primaryRow) {
    constexpr double gap = 12;
    const auto width = (row.width() - gap) / 2;
    for (int index = 0; index < items.size(); ++index) {
        const auto role = primaryRow && index == 0 ? ButtonRole::Primary : ButtonRole::Secondary;
        ui.button({row.x() + index * (width + gap), row.y(), width, row.height()}, items.at(index), role);
    }
}

void actionGroup(const Context &ui, Column &column, const Action &play, const Action &playlist,
                 const QVector<Action> &extra, bool) {
    actionRow(ui, column.take(44, 8), {play, playlist}, true);
    for (qsizetype index = 0; index < extra.size(); index += 2) {
        actionRow(ui, column.take(44, 8), extra.mid(index, 2), false);
    }
    column.top += 6;
    auto border = ui.colors.ink;
    border[3] = .22;
    ui.canvas.fill(column.x, column.top, column.width, 1, border);
    column.top += 17;
}
}
const Theme Rhine{.panelRadius = 0,
                  .titleSize = 32,
                  .titleTop = 329,
                  .favoriteInset = 0,
                  .bilingual = true,
                  .header = header,
                  .palette = palette,
                  .button = button,
                  .tabs = tabs,
                  .actions = actionGroup,
                  .listRow = listRow};
}
