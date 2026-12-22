#include "SettingsCard.h"
#include "HudScroll.h"
#include <QtGlobal>
#include <algorithm>
#include <cmath>

namespace SettingsCard {
namespace {
constexpr double HeaderHeight = 46.;
constexpr double SectionGap = 24.;
constexpr double RowHeight = 66.;
constexpr double RowHeightWithHint = 82.;
constexpr double RowGap = 10.;
constexpr double RowTitleTextSize = 17.;
constexpr double RowHintTextSize = RowTitleTextSize;
constexpr double OptionHeight = 50.;
constexpr double BottomPad = 28.;
constexpr double ContentInset = 14.;
constexpr double ControlWidth = 300.;
constexpr double LinkGap = 16.;
constexpr double LinkRowHeight = 50.;
constexpr double LinkRowStep = 60.;

double scaled(double value, double textScale) {
    return value * textScale;
}

QJsonArray fade(const QJsonArray &color, double alpha) {
    auto value = color;
    value[3] = alpha;
    return value;
}

QString rowTitle(const RowModel &row) {
    return row.title.isEmpty() ? row.descriptor->titleZh : row.title;
}

QString actionFor(const RowModel &row) {
    return row.descriptor->binding.actionPrefix.isEmpty() ? row.descriptor->binding.action
                                                          : row.descriptor->binding.actionPrefix;
}

QString rowIndex(int index) {
    return QString::number(index + 1).rightJustified(2, '0');
}

void drawSectionHeader(const SectionLayout &section, const Colors &colors, const Canvas &canvas) {
    const auto header = section.header;
    const auto left = header.left() + ContentInset;
    const auto width = header.width() - ContentInset * 2;
    if (section.desktop) {
        canvas.text(section.section->meta->titleZh, left, header.top() + scaled(8, section.textScale), 18,
                    "demibold", 0, colors.ink);
        canvas.fill(left, header.bottom() - 1, width, 1, colors.line);
        return;
    }
    canvas.text(QString::number(section.section->meta->number).rightJustified(2, '0'), left,
                header.top() + scaled(12, section.textScale), 11, "regular", 0.05, colors.muted);
    canvas.text(section.section->meta->titleEn + " / " + section.section->meta->titleZh,
                left + scaled(26, section.textScale),
                header.top() + scaled(9, section.textScale), 14, "demibold", 0.06, colors.ink);
    canvas.fill(left, header.bottom() - 1, width, 1, colors.line);
}

void drawControl(const QRectF &bounds, const Colors &colors, const Canvas &canvas) {
    if (canvas.design == HudUi::Design::Glass) {
        canvas.control(bounds, colors.soft);
    } else {
        canvas.fill(bounds.left(), bounds.top(), bounds.width(), bounds.height(), colors.soft);
        canvas.stroke(bounds, colors.line);
    }
}

void drawAlignedText(const Canvas &canvas, double x, const QRectF &box, const QString &label, double size,
                     double scale, const QString &weight, const QJsonArray &color) {
    if (canvas.vCenteredText) {
        canvas.vCenteredText(x, box, label, size, weight, color);
    } else {
        canvas.text(label, x, box.center().y() - scaled(size * 0.46, scale), size, weight, 0, color);
    }
}

void drawChoice(const RowLayout &layout, const RowModel &row, const Colors &colors, const Canvas &canvas) {
    const auto control = layout.control;
    const auto scale = layout.textScale;
    // 透明主题展开时由 paintMenu 统一绘制融合的圆角矩形容器，避免独立胶囊露边。
    if (!(row.expanded && canvas.design == HudUi::Design::Glass)) {
        drawControl(control, colors, canvas);
        drawAlignedText(canvas, control.left() + 14, control,
                        canvas.fit(row.label, 15, control.width() - 48, "regular"), 15, scale, "regular",
                        row.enabled ? colors.ink : fade(colors.ink, 0.35));
        drawAlignedText(canvas, control.right() - 24, control, row.expanded ? "▴" : "▾", 14, scale, "regular",
                        row.enabled ? colors.muted : fade(colors.muted, 0.3));
    }
    if (row.enabled) {
        canvas.hit(control.left(), control.top(), control.width(), control.height(),
                   "expand:" + row.descriptor->id, rowTitle(row));
        // 保留旧版值循环动作的可达性：点标题区仍可切换，右侧控件负责下拉。
        if (!row.descriptor->binding.action.isEmpty()) {
            const bool stacked = layout.desktop && control.top() > layout.bounds.top() + scaled(50, scale);
            const auto labelLeft = layout.bounds.left() + (layout.desktop ? 0. : 30.);
            const auto labelWidth = stacked ? layout.bounds.width() : control.left() - labelLeft - 8.;
            const auto labelHeight = stacked ? control.top() - layout.bounds.top() : layout.bounds.height();
            if (labelWidth > 0) {
                canvas.hit(labelLeft, layout.bounds.top() + 4, labelWidth, labelHeight - 8,
                           row.descriptor->binding.action, rowTitle(row));
            }
        }
    }
}

void drawStepper(const RowLayout &layout, const RowModel &row, const Colors &colors, const Canvas &canvas) {
    const auto control = layout.control;
    const auto scale = layout.textScale;
    drawControl(control, colors, canvas);

    // 倍率和采样说明分行，给减号和滑轨保留原来的空间。
    const auto labelColor = row.enabled ? colors.ink : fade(colors.ink, 0.35);
    const auto separator = row.descriptor->id == "render-scale" ? row.label.indexOf(QStringLiteral(" · ")) : -1;
    const double inset =
        canvas.design == HudUi::Design::Glass ? scaled(14, scale) : (separator >= 0 ? 8. : 2.);
    const double x = control.left() + inset;
    const double labelWidth = separator >= 0 ? 86. : 96.;
    const double minusLeft = x + labelWidth + (separator >= 0 ? 6. : 2.);
    if (separator >= 0) {
        canvas.text(canvas.fit(row.label.left(separator), 15, labelWidth, "demibold"), x,
                    control.center().y() - scaled(17, scale), 15, "demibold", 0, labelColor);
        canvas.text(canvas.fit(row.label.mid(separator + 3), 12, labelWidth, "regular"), x,
                    control.center().y() + scaled(2, scale), 12, "regular", 0, labelColor);
    } else {
        drawAlignedText(canvas, x, control, canvas.fit(row.label, 15, labelWidth, "demibold"), 15, scale,
                        "demibold", labelColor);
    }
    const auto buttonSize = scaled(32, scale);
    const auto minus = QRectF(minusLeft, control.center().y() - buttonSize / 2, buttonSize, buttonSize);
    const auto plus = QRectF(control.right() - 8 - buttonSize, control.center().y() - buttonSize / 2,
                             buttonSize, buttonSize);
    canvas.stroke(minus, colors.line);
    canvas.stroke(plus, colors.line);
    canvas.centered("−", minus.center().x(), minus.center().y(), 19, "regular", true);
    canvas.centered("＋", plus.center().x(), plus.center().y(), 16, "regular", true);

    if (row.numericValues.size() > 1 && plus.left() - minus.right() > scaled(32, scale)) {
        const auto track =
            QRectF(minus.right() + scaled(12, scale), control.center().y() - scaled(2, scale),
                   plus.left() - minus.right() - scaled(24, scale), scaled(4, scale));
        canvas.fill(track.left(), track.top(), track.width(), track.height(), colors.faint);
        const int count = int(row.numericValues.size());
        double selected = count - 1;
        for (int index = 1; index < count; ++index) {
            const int upper = row.numericValues.at(index);
            if (row.value.integer <= upper) {
                const int lower = row.numericValues.at(index - 1);
                const double progress = double(std::clamp(row.value.integer, lower, upper) - lower);
                selected = index - 1 + progress / (upper - lower);
                break;
            }
        }
        const double fraction = selected / (count - 1);
        canvas.fill(track.left(), track.top(), track.width() * fraction, track.height(), colors.gold);
        const auto knobSize = scaled(8, scale);
        const auto knobX = track.left() + track.width() * fraction - knobSize / 2;
        canvas.fill(knobX, track.top() - scaled(5, scale), knobSize, scaled(14, scale), colors.ink);
        if (row.enabled) {
            const auto segment = track.width() / std::max(1, count);
            for (int index = 0; index < count; ++index) {
                canvas.hit(track.left() + index * segment, track.top() - scaled(10, scale), segment,
                           scaled(24, scale),
                           actionFor(row) + QString::number(row.numericValues.at(index)),
                           row.descriptor->titleZh);
            }
        }
    }
    if (row.enabled) {
        if (!row.decrementValue.isEmpty()) {
            canvas.hit(minus.left(), minus.top(), minus.width(), minus.height(),
                       actionFor(row) + row.decrementValue, row.descriptor->titleZh);
        }
        if (!row.incrementValue.isEmpty()) {
            canvas.hit(plus.left(), plus.top(), plus.width(), plus.height(),
                       actionFor(row) + row.incrementValue, row.descriptor->titleZh);
        }
    }
}

void drawAction(const RowLayout &layout, const RowModel &row, const Colors &colors, const Canvas &canvas) {
    const auto control = layout.control;
    const auto scale = layout.textScale;
    drawControl(control, colors, canvas);
    drawAlignedText(canvas, control.left() + 14, control,
                    canvas.fit(row.descriptor->actionLabel, 15, control.width() - 48, "regular"), 15, scale,
                    "regular", row.enabled ? colors.ink : fade(colors.ink, 0.35));
    drawAlignedText(canvas, control.right() - 24, control, "→", 14, scale, "regular",
                    row.enabled ? colors.muted : fade(colors.muted, 0.3));
    if (row.enabled) {
        canvas.hit(control.left(), control.top(), control.width(), control.height(),
                   row.descriptor->binding.action, row.descriptor->titleZh);
    }
}

void drawLink(const RowLayout &layout, const RowModel &row, const Colors &colors, const Canvas &canvas) {
    const auto rect = layout.bounds;
    const auto scale = layout.textScale;
    drawControl(rect, colors, canvas);
    drawAlignedText(canvas, rect.left() + 12, rect,
                    canvas.fit(row.descriptor->actionLabel, 14, rect.width() - 40, "regular"), 14, scale,
                    "regular", colors.ink);
    drawAlignedText(canvas, rect.right() - 22, rect, "↗", 13, scale, "regular", colors.muted);
    canvas.hit(rect.left(), rect.top(), rect.width(), rect.height(), row.descriptor->binding.action,
               row.descriptor->actionLabel);
}

void drawRow(const RowLayout &layout, const RowModel &row, int index, const Colors &colors,
             const Canvas &canvas) {
    if (row.descriptor->kind == SettingsSchema::SettingKind::Link) {
        drawLink(layout, row, colors, canvas);
        return;
    }
    const auto rect = layout.bounds;
    const auto scale = layout.textScale;
    const auto ink = row.enabled ? colors.ink : fade(colors.ink, 0.35);
    const auto muted = row.enabled ? colors.muted : fade(colors.muted, 0.28);
    canvas.fill(rect.left(), rect.bottom() - 1, rect.width(), 1, colors.line);
    if (layout.desktop) {
        const bool stacked = layout.control.top() > rect.top() + scaled(50, scale);
        const auto titleWidth = stacked ? rect.width() : layout.control.left() - rect.left() - 20;
        canvas.text(canvas.fit(rowTitle(row), 18, titleWidth, "demibold"), rect.left(),
                    rect.top() + scaled(10, scale), 18, "demibold", 0, ink);
        if (!row.descriptor->description.isEmpty()) {
            canvas.text(canvas.fit(row.descriptor->description, 13, titleWidth, "regular"), rect.left(),
                        rect.top() + scaled(36, scale), 13, "regular", 0, muted);
        }
        auto timing = row.descriptor->restartHint;
        if (timing.isEmpty() && row.descriptor->kind != SettingsSchema::SettingKind::Action) {
            timing = QStringLiteral("立即生效");
        }
        if (!timing.isEmpty()) {
            const auto top = row.descriptor->description.isEmpty() ? 36. : 56.;
            canvas.text(canvas.fit(timing, 12, titleWidth, "regular"), rect.left(),
                        rect.top() + scaled(top, scale), 12, "regular", 0,
                        row.enabled ? colors.timingHint : fade(colors.timingHint, 0.55));
        }
    } else {
        canvas.text(rowIndex(index), rect.left(), rect.top() + scaled(25, scale), 11, "regular", 0.04, muted);
        const auto titleLeft = rect.left() + scaled(30, scale);
        canvas.text(row.descriptor->titleEn, titleLeft, rect.top() + scaled(10, scale), 11, "regular", 0.08,
                    muted);
        canvas.text(rowTitle(row), titleLeft, rect.top() + scaled(25, scale), RowTitleTextSize,
                    "demibold", -0.01, ink);
        const auto hint = row.descriptor->compactNote();
        if (!hint.isEmpty()) {
            canvas.text(hint, titleLeft, rect.top() + scaled(47, scale), RowHintTextSize, "regular", 0.03,
                        muted);
        }
    }

    switch (row.descriptor->kind) {
    case SettingsSchema::SettingKind::Switch:
        drawChoice(layout, row, colors, canvas);
        break;
    case SettingsSchema::SettingKind::Choice:
        drawChoice(layout, row, colors, canvas);
        break;
    case SettingsSchema::SettingKind::Stepper:
    case SettingsSchema::SettingKind::Slider:
        drawStepper(layout, row, colors, canvas);
        break;
    case SettingsSchema::SettingKind::Action:
        drawAction(layout, row, colors, canvas);
        break;
    case SettingsSchema::SettingKind::Link:
        drawLink(layout, row, colors, canvas);
        break;
    case SettingsSchema::SettingKind::Custom:
        break;
    }

}

}

double revealExpandedControl(const Layout &layout, double scroll) {
    const auto viewport = layout.viewport;
    for (const auto &section : layout.sections) {
        for (const auto &row : section.rows) {
            if (!row.row->expanded || row.control.height() > viewport.height()) {
                continue;
            }
            // 只移动露出触发器所需的距离，选项仍按上下可用空间分页。
            return std::clamp(scroll, row.control.bottom() - viewport.bottom(),
                              row.control.top() - viewport.top());
        }
    }
    return scroll;
}

QVector<OptionCell> choiceMenu(const RowModel &row, const QRectF &control, const QRectF &viewport,
                               double rowHeight, int offset) {
    const int count = int(row.choices.size());
    if (!control.intersects(viewport) || !count) {
        return {};
    }
    const double below = viewport.bottom() - control.bottom();
    const double above = control.top() - viewport.top();
    const bool down = below >= count * rowHeight || below >= above;
    const double space = down ? below : above;
    if (space <= 0.) {
        return {};
    }
    rowHeight = std::min(rowHeight, space / std::min(count, 2));
    const int capacity = std::max(1, int(space / rowHeight));
    const bool paged = capacity < count;
    const int pageSize = paged ? std::max(1, capacity - 1) : count;
    const int first = paged ? std::clamp(offset, 0, count - 1) / pageSize * pageSize : 0;
    const int end = std::min(count, first + pageSize);
    double y = down ? control.bottom() : control.top() - (end - first + int(paged)) * rowHeight;
    QVector<OptionCell> cells;
    for (int i = first; i < end; ++i) {
        const auto &choice = row.choices.at(i);
        cells.append({{control.left(), y, control.width(), rowHeight}, choice.label,
                      actionFor(row) + choice.value, choice.value == row.value.canonical});
        y += rowHeight;
    }
    if (paged) {
        const bool previous = first > 0;
        const bool next = end < count;
        const double width = previous && next ? control.width() / 2 : control.width();
        if (previous) {
            cells.append({{control.left(), y, width, rowHeight}, "↑ 上一页",
                          "settings:options-from:" + QString::number(first - pageSize), false});
        }
        if (next) {
            cells.append({{control.right() - width, y, width, rowHeight}, "↓ 下一页",
                          "settings:options-from:" + QString::number(end), false});
        }
    }
    return cells;
}

Layout layout(const Model &model) {
    Layout result;
    result.viewport = model.viewport;
    const auto scale = std::max(1., model.textScale);
    const auto left = model.viewport.left() + ContentInset;
    const auto width = model.viewport.width() - ContentInset * 2;
    double cursor = model.viewport.top();
    for (const auto &section : model.sections) {
        SectionLayout sectionLayout;
        sectionLayout.section = &section;
        sectionLayout.textScale = scale;
        sectionLayout.desktop = model.desktop;
        const auto headerHeight = scaled(HeaderHeight, scale);
        sectionLayout.header = QRectF(model.viewport.left(), cursor, model.viewport.width(), headerHeight);
        cursor += headerHeight;
        if (!section.meta->customRenderer.isEmpty()) {
            const auto bodyHeight = scaled(
                section.customHeight >= 0 ? section.customHeight : std::max(0., section.meta->customHeight),
                scale);
            sectionLayout.body = QRectF(left, cursor, width, bodyHeight);
            sectionLayout.height = headerHeight + bodyHeight;
            cursor += bodyHeight + scaled(SectionGap, scale);
        } else if (section.meta->id == SettingsSchema::SectionId::Project) {
            const auto linkWidth = (width - LinkGap) / 2;
            for (int index = 0; index < section.rows.size(); ++index) {
                RowLayout rowLayout;
                rowLayout.row = &section.rows.at(index);
                rowLayout.textScale = scale;
                rowLayout.bounds = QRectF(left + (index % 2) * (linkWidth + LinkGap),
                                          cursor + (index / 2) * scaled(LinkRowStep, scale), linkWidth,
                                          scaled(LinkRowHeight, scale));
                sectionLayout.rows.append(rowLayout);
            }
            const auto bodyHeight = ((section.rows.size() + 1) / 2) * scaled(LinkRowStep, scale);
            sectionLayout.body = QRectF(left, cursor, width, bodyHeight);
            sectionLayout.height = headerHeight + bodyHeight;
            cursor += bodyHeight + scaled(SectionGap, scale);
        } else {
            const auto bodyTop = cursor;
            for (auto &row : section.rows) {
                const auto hasHint = model.desktop || (row.descriptor->showDescription
                                                           ? !row.descriptor->description.isEmpty()
                                                           : !row.descriptor->restartHint.isEmpty());
                const bool stacked = model.desktop && width < scaled(630, scale);
                const auto rowHeight =
                    scaled((hasHint ? RowHeightWithHint : RowHeight) + (stacked ? 50. : 0.), scale);
                const auto controlWidth = std::min(ControlWidth, width - scaled(20, scale));
                RowLayout rowLayout;
                rowLayout.row = &row;
                rowLayout.textScale = scale;
                rowLayout.desktop = model.desktop;
                rowLayout.bounds = QRectF(left, cursor, width, rowHeight);
                rowLayout.control = QRectF(left + width - controlWidth,
                                           cursor + scaled(stacked ? (hasHint ? 77. : 61.) : 9., scale),
                                           controlWidth, scaled(48, scale));
                sectionLayout.rows.append(rowLayout);
                cursor += rowHeight + scaled(RowGap, scale);
            }
            sectionLayout.body = QRectF(left, bodyTop, width, cursor - bodyTop);
            sectionLayout.height = headerHeight + (cursor - bodyTop);
            cursor += scaled(SectionGap, scale);
        }
        result.sections.append(sectionLayout);
    }
    result.contentHeight = cursor - model.viewport.top() + BottomPad;
    result.maximumScroll = HudScroll::maximum(result.contentHeight, model.viewport.height());
    return result;
}

ExpandedMenu paint(const Model &model, const Layout &layout, const Colors &colors, const Canvas &canvas) {
    ExpandedMenu expanded;
    for (const auto &section : layout.sections) {
        SectionLayout scrolled = section;
        scrolled.header.translate(0, -model.scroll);
        scrolled.body.translate(0, -model.scroll);
        for (auto &row : scrolled.rows) {
            row.bounds.translate(0, -model.scroll);
            row.control.translate(0, -model.scroll);
        }
        if (scrolled.header.intersects(model.viewport)) {
            drawSectionHeader(scrolled, colors, canvas);
        }
        if (!scrolled.section->meta->customRenderer.isEmpty()) {
            if (scrolled.body.intersects(model.viewport)) {
                canvas.custom(scrolled.section->meta->customRenderer, scrolled.body, model.scroll);
            }
            continue;
        }
        int index = 0;
        for (const auto &rowLayout : scrolled.rows) {
            if (rowLayout.bounds.intersects(model.viewport)) {
                drawRow(rowLayout, *rowLayout.row, index, colors, canvas);
                if (rowLayout.row->expanded) {
                    const auto cells =
                        choiceMenu(*rowLayout.row, rowLayout.control, model.viewport,
                                   scaled(OptionHeight, rowLayout.textScale), model.optionOffset);
                    if (!cells.isEmpty()) {
                        expanded.trigger = rowLayout.control;
                        expanded.triggerAction = "expand:" + rowLayout.row->descriptor->id;
                        expanded.triggerLabel = rowTitle(*rowLayout.row);
                        expanded.triggerValue = rowLayout.row->label;
                        expanded.cells = cells;
                    }
                }
            }
            ++index;
        }
    }
    return expanded;
}

void paintMenu(const ExpandedMenu &menu, double textScale, const Colors &colors, const Canvas &canvas) {
    if (menu.cells.isEmpty()) {
        return;
    }
    if (canvas.design == HudUi::Design::Glass) {
        QRectF container = menu.trigger;
        for (const auto &cell : menu.cells) {
            container = container.united(cell.bounds);
        }
        const bool expandedDown = menu.cells.first().bounds.top() >= menu.trigger.bottom() - 0.5;
        constexpr double outerRadius = 16.;
        constexpr double highlightInset = 5.;
        constexpr double innerRadius = outerRadius - highlightInset;
        // 触发头与展开列表融为同一个完整圆角矩形；使用同心圆角与统一左右对齐轴。
        auto popoverFill = colors.panel;
        popoverFill[3] = 0.97;
        canvas.roundedBox(container, outerRadius, popoverFill, fade(colors.ink, 0.16));
        drawAlignedText(canvas, menu.trigger.left() + 14., menu.trigger,
                        canvas.fit(menu.triggerValue, 15, menu.trigger.width() - 48., "regular"), 15,
                        textScale, "regular", colors.ink);
        drawAlignedText(canvas, menu.trigger.right() - 24., menu.trigger, QStringLiteral("▴"), 14, textScale,
                        "regular", colors.muted);
        const double seamY = expandedDown ? menu.trigger.bottom() : menu.trigger.top();
        canvas.fill(menu.trigger.left() + 14., seamY, menu.trigger.width() - 28., 1., fade(colors.ink, 0.12));
        for (const auto &cell : menu.cells) {
            const auto &rect = cell.bounds;
            if (cell.selected) {
                canvas.roundedBox(
                    rect.adjusted(highlightInset, highlightInset, -highlightInset, -highlightInset),
                    innerRadius, fade(colors.gold, 0.24), {});
            }
            const auto weight = cell.selected ? "demibold" : "regular";
            drawAlignedText(canvas, rect.x() + 14., rect,
                            canvas.fit(cell.label, 15, rect.width() - 48., weight), 15, textScale, weight,
                            colors.ink);
            if (cell.selected) {
                drawAlignedText(canvas, rect.right() - 24., rect, QStringLiteral("✓"), 14, textScale,
                                "demibold", colors.gold);
            }
            canvas.hit(rect.x(), rect.y(), rect.width(), rect.height(), cell.action, cell.label);
        }
    } else {
        for (const auto &cell : menu.cells) {
            const auto &rect = cell.bounds;
            canvas.fill(rect.x(), rect.y(), rect.width(), rect.height(), colors.panel);
            canvas.stroke(rect, colors.line);
            if (cell.selected) {
                canvas.fill(rect.x(), rect.y(), 3., rect.height(), colors.gold);
            }
            const auto weight = cell.selected ? "demibold" : "regular";
            canvas.text(canvas.fit(cell.label, 15, rect.width() - 28, weight), rect.x() + 14,
                        rect.center().y() - scaled(7, textScale), 15, weight, 0, colors.ink);
            canvas.hit(rect.x(), rect.y(), rect.width(), rect.height(), cell.action, cell.label);
        }
    }
}
}
