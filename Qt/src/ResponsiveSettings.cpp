#include "ResponsiveHudLayout.h"
#include "AcousticTuning.h"
#include "PlaybackCapabilities.h"
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
#include "WebMusic.h"
#endif
#include <algorithm>
#include <array>

namespace {
constexpr double Left = 20.;
constexpr double Right = 373.;
constexpr double Width = Right - Left;
constexpr double SearchTop = 130.;
constexpr double SearchHeight = 47.;
constexpr double SearchGap = 7.;
constexpr double ControlHeight = 34.;
constexpr double SectionHeaderHeight = 36.;
constexpr double NotePitch = 18.;
constexpr double AudioFaceHeight = 94.;
constexpr double CategoryPairHeight = 62.;
constexpr double IndexGap = 12.;
constexpr double GroupInset = 14.;
constexpr double GroupGap = 16.;
constexpr double SourceCardGap = 10.;
constexpr double SourceCardWidth = (Width - SourceCardGap) / 2.;
constexpr double SourceCardHeight = 146.;
constexpr double PluginCardHeight = 66.;

using SettingKind = SettingsSchema::SettingKind;

struct SettingsSectionLayout {
    const SettingsCard::SectionModel *section;
    double top;
    double rowsTop;
    QVector<QRectF> customBounds;
    QVector<double> heights;
    double rowsHeight = 0.;
};

bool isChoice(SettingKind kind) {
    return kind == SettingKind::Choice || kind == SettingKind::Switch;
}

bool isNumeric(SettingKind kind) {
    return kind == SettingKind::Slider || kind == SettingKind::Stepper;
}

// 声学孔径的投影、外缘和凹槽共用同一中心轴；曲面只占主入口右侧。
void acousticAperture(ResponsiveHudCanvas &c, const QRectF &face) {
    const double x = face.right() - 80.;
    const double y = face.center().y() - 3.;
    const bool glass = c.glass();
    const auto oval = [&](double w, double h, double dy, const QJsonArray &color) {
        c.commands.append(QJsonArray{"ellipse", color, x - w / 2., y + dy - h / 2., w, h});
    };
    c.save();
    c.clip(face);
    c.fill({face.left() + 194., y, face.width() - 194., .8},
           glass ? QJsonArray{.58, .67, .82, .37} : QJsonArray{.67, .73, .69, .37});
    oval(110., 66., 8., glass ? QJsonArray{.03, .05, .09, .55} : QJsonArray{.04, .05, .05, .55});
    oval(110., 66., 4., glass ? QJsonArray{.14, .20, .30, 1.} : QJsonArray{.19, .23, .22, 1.});
    oval(110., 66., 0., glass ? QJsonArray{.23, .31, .44, 1.} : QJsonArray{.30, .35, .32, 1.});
    c.ellipseOutline({x - 55., y - 33., 110., 66.},
                     glass ? QJsonArray{.65, .74, .88, .66} : QJsonArray{.73, .77, .71, .66}, 1.);
    oval(96., 54., 0., glass ? QJsonArray{.08, .12, .19, 1.} : QJsonArray{.10, .13, .12, 1.});
    oval(84., 43., -1., glass ? QJsonArray{.34, .42, .56, 1.} : QJsonArray{.42, .45, .40, 1.});
    oval(75., 37., 1., glass ? QJsonArray{.06, .09, .15, 1.} : QJsonArray{.085, .10, .10, 1.});
    c.fill({x - 50., y, 100., .8}, glass ? QJsonArray{.74, .81, .92, .49} : QJsonArray{.80, .82, .76, .49});
    c.fill({x - .4, y - 37., .8, 72.},
           glass ? QJsonArray{.74, .81, .92, .34} : QJsonArray{.80, .82, .76, .34});
    c.fill({x - 3., y - 2.5, 6., 6.}, glass ? c.amber : QJsonArray{0.949, 0.675, 0.161, 1.});
    c.restore();
}

// 声学调音卡片右侧的谐波频响矩阵：以正交频段轨道与双层频响曲线呼应上方声学孔径。
void acousticHarmonicMatrix(ResponsiveHudCanvas &c, const QRectF &face) {
    const bool glass = c.glass();
    const double cy = face.center().y() + 2.;
    const double left = face.left() + 190.;
    const double right = face.right() - 28.;
    const double x0 = right - 104.;
    constexpr double Step = 24.;
    const QJsonArray axisColor = glass ? QJsonArray{.58, .67, .82, .36} : QJsonArray{.67, .73, .69, .36};
    const QJsonArray railColor = glass ? QJsonArray{.58, .67, .82, .16} : QJsonArray{.67, .73, .69, .16};
    const QJsonArray tickColor = glass ? QJsonArray{.68, .77, .90, .42} : QJsonArray{.74, .79, .73, .42};
    const QJsonArray primaryCurve = glass ? c.ink : QJsonArray{.94, .95, .91, .94};
    const QJsonArray phaseCurve = glass ? QJsonArray{.70, .78, .90, .38} : QJsonArray{.74, .79, .73, .38};
    const QJsonArray accent = glass ? c.amber : QJsonArray{.949, .675, .161, 1.};
    QJsonArray envelopeFill = accent;
    envelopeFill[3] = glass ? .16 : .14;
    QJsonArray accentStem = accent;
    accentStem[3] = .65;
    const QJsonArray nodeCore = glass ? c.paper : QJsonArray{.105, .135, .123, 1.};
    const QJsonArray nodeEdge = glass ? c.ink : QJsonArray{.84, .88, .82, .85};

    c.save();
    c.clip(face);

    // 1. 水平 0 dB 主基准线与上下辅助线。
    c.fill({left, cy, right - left, .8}, axisColor);
    c.fill({left + 8., cy - 22., right - left - 12., .6}, railColor);
    c.fill({left + 8., cy + 22., right - left - 12., .6}, railColor);

    // 2. 五条等距垂直频段轨道与精密刻度端帽。
    constexpr std::array<double, 5> Offsets{7., -10., 4., -16., -3.};
    QString primaryPath;
    QString secondaryPath;
    double lastY = cy + Offsets[0];
    double lastPhaseY = cy + Offsets[0] * .55 + 4.;
    for (int i = 0; i < 5; ++i) {
        const double x = x0 + i * Step;
        const double y = cy + Offsets[i];
        const double phaseY = cy + Offsets[i] * .55 + 4.;
        c.fill({x - .4, cy - 28., .8, 56.}, railColor);
        c.fill({x - 2., cy - 28., 4., .8}, tickColor);
        c.fill({x - 2., cy + 27.2, 4., .8}, tickColor);
        if (i == 0) {
            primaryPath = QStringLiteral("M %1 %2").arg(x).arg(y);
            secondaryPath = QStringLiteral("M %1 %2").arg(x).arg(phaseY);
        } else {
            const double cx = x - Step * .5;
            primaryPath += QStringLiteral(" C %1 %2 %1 %3 %4 %3").arg(cx).arg(lastY).arg(y).arg(x);
            secondaryPath +=
                QStringLiteral(" C %1 %2 %1 %3 %4 %3").arg(cx).arg(lastPhaseY).arg(phaseY).arg(x);
        }
        lastY = y;
        lastPhaseY = phaseY;
    }

    // 4. 半透明频响包络与双层谐波曲线。
    const QString envelopePath = primaryPath +
        QStringLiteral(" L %1 %2 L %3 %2 Z").arg(x0 + 4. * Step).arg(cy).arg(x0);
    c.commands.append(QJsonArray{"fill-path", envelopePath, envelopeFill});
    c.commands.append(QJsonArray{"path", secondaryPath, .9, phaseCurve});
    c.commands.append(QJsonArray{"path", primaryPath, 1.8, primaryCurve});

    // 5. 峰值频段（第 4 轨）金琥珀信号茎与焦点方点，其余频段绘制精密校准节点。
    for (int i = 0; i < 5; ++i) {
        const double x = x0 + i * Step;
        const double y = cy + Offsets[i];
        if (i == 3) {
            c.fill({x - .6, y, 1.2, cy - y}, accentStem);
            c.border({x - 6., y - 6., 12., 12.}, accent);
            c.fill({x - 3., y - 3., 6., 6.}, accent);
        } else {
            c.fill({x - 2.25, y - 2.25, 4.5, 4.5}, nodeCore);
            c.border({x - 2.25, y - 2.25, 4.5, 4.5}, nodeEdge);
        }
    }

    c.restore();
}

// 同一组共用外轮廓，只有相邻可操作行之间绘制内缩分隔线。
void settingsGroup(ResponsiveHudCanvas &c, const QRectF &rect) {
    c.fillSurface(rect, c.surface);
    c.border(rect, c.line);
}

void categoryIndex(ResponsiveHudCanvas &c, const QVector<ResponsiveHudLayout::SettingsCategory> &categories,
                   double top, double rowHeight, const QString &provider, bool showTuning) {
    const auto drawFeatured = [&](const QRectF &rect, const QString &title, const QString &subtitleText,
                                  const QString &route, bool tuningCard) {
        if (!rect.intersects({Left, 0., Width, c.contentBottom})) {
            return;
        }
        const bool glass = c.glass();
        const QJsonArray face = glass ? c.surface : QJsonArray{.105, .135, .123, 1.};
        const QJsonArray label = glass ? c.ink : QJsonArray{.965, .96, .935, 1.};
        const QJsonArray subtitle = glass ? c.muted : QJsonArray{.76, .80, .74, 1.};
        c.fillSurface(rect, face);
        if (glass) {
            c.border(rect, c.line);
        }
        if (tuningCard) {
            acousticHarmonicMatrix(c, rect);
        } else {
            acousticAperture(c, rect);
        }
        c.fill({rect.left() + 14., rect.top() + 15., 16., 2.},
               glass ? c.amber : QJsonArray{.949, .675, .161, 1.});
        c.text(title, rect.left() + 15., rect.top() + 25., 22., 170., "demibold", label);
        c.text(subtitleText, rect.left() + 15., rect.top() + 58., 12., 164., "regular", subtitle);
        c.icon(glass ? "chevron-right" : "right", rect.right() - 23., rect.center().y() - 6., 12., label);
        c.hit(rect, route, title);
    };

    const auto draw = [&](const QString &id, const QRectF &rect, bool featured = false, bool paired = false) {
        const auto category = std::find_if(categories.cbegin(), categories.cend(),
                                           [&id](const auto &item) { return item.id == id; });
        if (category == categories.cend() || !rect.intersects({Left, 0., Width, c.contentBottom})) {
            return;
        }
        const auto route = "settings:category:" + category->id;
        if (featured) {
            drawFeatured(rect, category->name, QStringLiteral("音质 · 输出设备"), route, false);
            return;
        }
        const double y = rect.center().y();
        const bool glass = c.glass();
        if (paired && !glass) {
            c.fillSurface(rect, c.surface);
        }
        const double labelX = rect.left() + (glass ? 46. : 41.);
        if (!glass || category != categories.cend() - 1) {
            const double start = glass ? labelX : rect.left();
            c.fill({start, rect.bottom() - .7, rect.right() - start, .7}, c.line);
        }
        c.icon(category->icon, rect.left() + 14., y - 9., 18., glass ? c.amber : c.ink);
        const double available = rect.right() - labelX - 34.;
        const double providerWidth = category->id == "sources"
                                         ? std::min(146., c.measure(provider, 13.)) : 0.;
        c.text(category->name, labelX, y - 10., glass ? 16. : 15., available - providerWidth,
               glass ? "regular" : "demibold");
        if (providerWidth > 0.) {
            c.text(provider, rect.right() - 34. - providerWidth, y - 8., 13., providerWidth + 1., "regular", c.muted);
        }
        c.icon(glass ? "chevron-right" : "right", rect.right() - 25., y - 7., 14., c.muted);
        c.hit(rect, route, category->name);
    };

    double pairTop = top + AudioFaceHeight + 6.;
    draw("playback", {Left, top, Width, AudioFaceHeight}, true);
    if (showTuning) {
        drawFeatured({Left, pairTop, Width, AudioFaceHeight}, QStringLiteral("声学调音"),
                     QStringLiteral("均衡 · 空间 · 动态"), QStringLiteral("tuning"), true);
        pairTop += AudioFaceHeight + 6.;
    }
    if (c.glass()) {
        double y = pairTop + GroupGap - 6.;
        settingsGroup(c, {Left, y, Width, (categories.size() - 1) * rowHeight});
        for (const auto &category : categories) {
            if (category.id == "playback") {
                continue;
            }
            draw(category.id, {Left, y, Width, rowHeight});
            y += rowHeight;
        }
        return;
    }
    const double split = Width * .41;
    const double listTop = pairTop + CategoryPairHeight + IndexGap;
    const bool hasLyrics = std::any_of(categories.cbegin(), categories.cend(), [](const auto &category) {
        return category.id == "lyrics";
    });
    if (hasLyrics) {
        draw("lyrics", {Left, pairTop, split - 3., CategoryPairHeight}, false, true);
        draw("interface", {Left + split + 3., pairTop, Width - split - 3., CategoryPairHeight}, false, true);
    } else {
        draw("interface", {Left, pairTop, Width, CategoryPairHeight}, false, true);
    }
    draw("sources", {Left, listTop, Width, rowHeight});
    draw("graphics", {Left, listTop + rowHeight, Width, rowHeight});
    draw("storage", {Left, listTop + 2 * rowHeight, Width, rowHeight});
    draw("rehearsal", {Left, listTop + 3 * rowHeight, Width, rowHeight});
}

void settingsLink(ResponsiveHudCanvas &c, const QRectF &rect, const QString &title, const QString &route,
                  const QString &detail, bool focused) {
    if (c.glass()) {
        const auto button = rect.adjusted(0, 3., 0, -3.);
        c.fillSurface(button, focused ? c.raised : c.surface);
        c.border(button, focused ? c.amber : c.line);
    } else {
        c.fill({rect.left(), rect.bottom() - 1, rect.width(), .7}, c.line);
    }
    if (focused && !c.glass()) {
        c.fill({rect.left(), rect.top() + 7., 2, rect.height() - 14.}, c.amber);
    }
    const double middle = rect.center().y();
    const double textLeft = rect.left() + (c.glass() ? GroupInset : 10.);
    c.text(title, textLeft, detail.isEmpty() ? middle - 8. : rect.top() + 8., 15.,
           rect.right() - textLeft - 34., "demibold");
    c.text(detail, textLeft, rect.top() + 27., 12., rect.right() - textLeft - 34., "regular", c.muted);
    if (c.glass()) {
        c.icon("chevron-right", rect.right() - 25., middle - 7., 14., c.muted);
    } else {
        c.text("›", rect.right() - 20., middle - 11., 18., 16., "regular", c.muted);
    }
    c.hit(rect, route, title);
}

void sourceCard(ResponsiveHudCanvas &c, const QRectF &rect, const ResponsiveHudContent::Item &item,
                bool focused) {
    const auto &card = *item.card;
    const double left = rect.left() + 13.;
    const double top = rect.top();
    c.fillSurface(rect, card.selected ? c.raised : c.surface);
    if (!c.glass()) {
        c.fill({rect.left(), rect.bottom() - 1., rect.width(), 1.}, c.line);
    }
    if (focused || (c.glass() && !card.selected)) {
        c.border(rect, focused ? c.amber : c.line);
    }

    if (card.fullWidth) {
        const QRectF mark{left, rect.center().y() - 19., 38., 38.};
        c.fillSurface(mark, c.raised);
        const auto center = mark.center();
        c.fill({center.x() - 7., center.y() - 1., 14., 2.}, c.ink);
        c.fill({center.x() - 1., center.y() - 7., 2., 14.}, c.ink);
        c.text(item.title, mark.right() + 12., top + 13., 17., rect.width() - 94., "demibold");
        c.text(card.detail, mark.right() + 12., top + 38., 12., rect.width() - 94., "regular", c.muted);
        c.icon("right", rect.right() - 27., rect.center().y() - 7., 14., c.ink);
    } else {
        const double innerWidth = rect.width() - 26.;
        if (card.selected) {
            if (c.glass()) {
                c.border(rect, c.amber);
            } else {
                c.fill({rect.left(), top, 2., rect.height()}, c.amber);
            }
            c.rightText("当前平台", rect.right() - 13., top + 12., 10., "demibold", c.ink);
        }
        c.text(card.eyebrow, left, top + 13., 10., innerWidth - (card.selected ? 46. : 0.),
               "regular", c.muted);
        const auto detailTop = c.paragraph(item.title, left, top + 33., 19., innerWidth, c.ink,
                                           "demibold", 2, 1.12) + 5.;
        c.paragraph(card.detail, left, detailTop, 12., innerWidth, c.ink, "regular", 2, 1.4);
        c.fill({left, rect.bottom() - 32., innerWidth, 1.}, c.line);
        c.text(card.status, left, rect.bottom() - 24., 11., innerWidth, "regular", c.muted);
    }
    c.hit(rect, item.action, item.title + (card.selected ? " / 当前平台" : ""));
}

void settingsControl(ResponsiveHudCanvas &c, const SettingsCard::RowModel &row, const QRectF &control,
                     const QString &focus) {
    const auto &descriptor = *row.descriptor;
    const auto kind = descriptor.kind;
    const auto color = row.enabled ? c.ink : c.muted;
    const auto cy = control.center().y();
    const double touchSize = control.height();
    const double inset = (touchSize - ControlHeight) / 2.;
    const auto chip = control.adjusted(0., inset, 0., -inset);
    if (descriptor.storage == SettingsSchema::StorageType::OnOff) {
        const auto route = "settings:toggle:" + descriptor.id;
        const bool on = row.value.boolean;
        const QRectF track = c.glass() ? QRectF(control.right() - 46., cy - 14., 46., 28.)
                                       : QRectF(control.right() - 36., cy - 9., 36., 18.);
        c.fillSurface(track, on && row.enabled ? c.amber : c.raised, HudUi::Shape::Capsule);
        if (!on || !row.enabled) {
            c.border(track, c.muted, HudUi::Shape::Capsule);
        }
        if (c.glass()) {
            c.roundedFill({on ? track.right() - 25. : track.left() + 3., cy - 11., 22., 22.},
                          11., row.enabled ? c.ink : c.muted);
        } else {
            const auto knobColor = on && row.enabled ? QJsonArray{.074, .075, .078, 1.} : c.muted;
            c.fillSurface({on ? track.right() - 14. : track.left() + 4., cy - 5., 10., 10.}, knobColor);
            c.text(row.label, track.left() - 38., cy - 8., 12., 32., "regular", color);
        }
        if (row.enabled) {
            if (focus == route) {
                c.fill({track.left(), track.bottom() + 4., track.width(), 1.}, c.amber);
            }
            c.hit({Left, control.top(), Width, touchSize}, route, descriptor.titleZh + "，" + row.label);
        }
        return;
    }
    if (isNumeric(kind)) {
        c.text(row.label, control.left() + 5., cy - 8., 13., control.width() - 2 * touchSize - 10.,
               "demibold", color);
        if (c.glass()) {
            const QRectF pair{control.right() - 2 * touchSize, chip.top(), 2 * touchSize, chip.height()};
            c.fillSurface(pair, c.raised, HudUi::Shape::Capsule);
            c.border(pair, c.line, HudUi::Shape::Capsule);
            c.fill({pair.center().x(), cy - 9., 1., 18.}, c.line);
        }
        const auto step = [&](double x, const QString &sign, const QString &value, const QString &label) {
            const QRectF target{x, control.top(), touchSize, touchSize};
            const QRectF button{x + (touchSize - 28.) / 2., cy - 14., 28., 28.};
            const auto action = descriptor.binding.actionPrefix + value;
            if (!c.glass()) {
                c.border(button, c.line);
            }
            c.centered(sign, target.center().x(), cy, 17., "regular",
                       row.enabled && !value.isEmpty() ? c.ink : c.muted);
            if (row.enabled && !value.isEmpty()) {
                c.hit(target, action, label + descriptor.titleZh);
            }
        };
        step(control.right() - 2 * touchSize, "−", row.decrementValue, "减小");
        step(control.right() - touchSize, "+", row.incrementValue, "增大");
        // 数值控件只要获得焦点，就框住整块控制区；不再只高亮单个加减按钮。
        const auto prefix = descriptor.binding.actionPrefix;
        if (row.enabled && !prefix.isEmpty() && focus.startsWith(prefix)) {
            c.border(control, c.amber);
        }
        return;
    }
    const bool choice = isChoice(kind);
    const auto route = choice ? "expand:" + descriptor.id : descriptor.binding.action;
    const auto title = descriptor.actionLabel.isEmpty() ? row.label : descriptor.actionLabel;
    if (row.enabled && !route.isEmpty()) {
        if (c.glass()) {
            c.fillSurface(chip, c.raised, HudUi::Shape::Capsule);
            c.border(chip, row.expanded || focus == route ? c.amber : c.line, HudUi::Shape::Capsule);
        } else if (row.expanded || focus == route) {
            c.fillSurface(chip, c.raised);
            c.fill({chip.left() + 5., chip.bottom() - 1., chip.width() - 10., 1.}, c.amber);
        }
        c.text(choice ? (row.expanded ? "▴" : "▾") : "›", chip.right() - 17., cy - 8., 13., 14.,
               "regular", color);
        c.hit({Left, control.top(), Width, control.height()}, route, descriptor.titleZh);
    }
    if (c.glass() && row.enabled && !route.isEmpty()) {
        const double space = chip.width() - 32.;
        const double textWidth = std::min(space, c.measure(title, 13.));
        c.text(title, chip.left() + 11. + (space - textWidth) / 2., cy - 8., 13., space,
               "regular", row.expanded ? c.amber : c.ink);
        return;
    }
    const double valueWidth = chip.width() - 29.;
    const double textLeft = chip.right() - 20. - std::min(valueWidth, c.measure(title, 13.));
    c.text(title, textLeft, cy - 8., 13., valueWidth, "regular", row.expanded ? c.ink : color);
}

void settingsOptions(ResponsiveHudCanvas &c, const SettingsCard::RowModel &row, double y, double touchSize,
                     const QRectF &viewport, const QString &focus) {
    const auto &binding = row.descriptor->binding;
    const auto &prefix = binding.actionPrefix.isEmpty() ? binding.action : binding.actionPrefix;
    for (const auto &option : row.choices) {
        const QRectF rect{Left + 15., y, Width - 15., touchSize};
        if (rect.intersects(viewport)) {
            const auto action = prefix + option.value;
            if (!c.glass() || &option != &row.choices.last()) {
                c.fill({rect.left(), rect.bottom() - .7, rect.width(), .7}, c.line);
            }
            c.hit(rect, action, option.label, {{"radio", true},
                                               {"checked", option.value == row.value.canonical},
                                               {"focused", focus == action},
                                               {"fullTop", rect.top() * c.unit},
                                               {"fullHeight", rect.height() * c.unit}});
        }
        y += touchSize;
    }
}
}

double ResponsiveHudLayout::settingsContentTop() const {
    if (m_settings && (m_settings->tuningTab == "choose" || m_settings->tuningTab == "basic")) {
        return SearchTop;
    }
    return SearchTop + std::max(SearchHeight, m_settingsTouchSize) + SearchGap;
}

QRectF ResponsiveHudLayout::settingsViewport() const {
    const double top = settingsContentTop();
    const double bottomInset =
        m_appleGlass ? glassFooterHeight() : BottomGestureInset + MiniPlayerNavigationHeight;
    return {0., top * m_unit, 393. * m_unit, std::max(0., m_height - bottomInset - top) * m_unit};
}

void ResponsiveHudLayout::settings(ResponsiveHudCanvas &c, const QJsonObject &source) {
    auto &page = *m_settings;
    const bool grouped = c.glass() && page.tuningTab.isEmpty();
    const double touchSize = grouped ? std::max(52., m_settingsTouchSize) : m_settingsTouchSize;
    const double noteInset = grouped ? GroupInset : 6.;
    const double customInset = grouped ? GroupInset : 10.;
    const double headerHeight = grouped ? 40. : SectionHeaderHeight;
    const double categoryHeight = std::max(52., touchSize);
    const double resultHeight = std::max(grouped ? 62. : 54., touchSize);
    const double contentTop = settingsContentTop();
    if (!page.tuningTab.isEmpty() && !c.glass() && !source["dark"].toBool()) {
        c.muted = {.32, .35, .31, 1.};
    } else if (page.tuningTab.isEmpty() && !source["dark"].toBool()) {
        c.paper = {239 / 255., 237 / 255., 233 / 255., 1};
        c.ink = {18 / 255., 19 / 255., 20 / 255., 1};
        c.muted = {82 / 255., 86 / 255., 84 / 255., 1};
        c.surface = {250 / 255., 251 / 255., 249 / 255., 1};
        c.raised = {228 / 255., 226 / 255., 220 / 255., 1};
        c.line = c.ink;
        c.line[3] = .22;
        c.amber = {196 / 255., 91 / 255., 0, 1};
    }
    c.fill({0., 0., m_pageWidth, c.height}, c.paper);
    // 搜索词和滚动位置变化不改变导航层级。搜索框和底栏始终固定。
    const int depth = page.searching ? 2 : int(!page.showCategories);
    if (m_reduced || m_settingsDepth < 0) {
        m_settingsTransitionStart = -1.;
    } else if (depth != m_settingsDepth) {
        m_settingsDirection = depth > m_settingsDepth ? 1. : -1.;
        m_settingsTransitionStart = m_time;
    }
    m_settingsDepth = depth;
    const double progress = std::clamp((m_time - m_settingsTransitionStart) / SettingsTransitionDuration, 0., 1.);
    const double remaining = std::pow(1. - progress, 3);
    const auto animate = [&] {
        if (remaining > 0.) {
            c.alpha(1. - remaining);
            c.translate(m_settingsDirection * 32. * remaining, 0.);
        }
    };

    const auto title = page.searching ? QStringLiteral("搜索结果") :
                       page.showCategories ? QStringLiteral("设置") : page.title;
    if (remaining > 0.) {
        c.save();
        animate();
    }
    double titleLeft = Left;
    if (!page.showCategories || source["modal"] == "settings") {
        titleLeft = 10. + touchSize + 2.;
        const auto bounds = c.textBounds(title, c.glass() ? 27. : 23., 356. - titleLeft,
                                         c.glass() ? "bold" : "demibold");
        const double centerY = 66. + bounds.center().y();
        const QRectF back{10., centerY - touchSize / 2., touchSize, touchSize};
        const auto route = page.showCategories           ? QStringLiteral("saved")
                           : page.searching              ? QStringLiteral("settings:clear-search")
                           : source["modal"] == "tuning" ? QStringLiteral("settings")
                                                         : QStringLiteral("settings:index");
        const auto label = page.showCategories ? QStringLiteral("返回我的")
                           : page.searching    ? QStringLiteral("退出搜索")
                                               : QStringLiteral("返回设置");
        if (page.focus == route) {
            c.border({14., centerY - 16., 32., 32.}, c.amber);
        }
        c.icon("back", 20., centerY - 10., 20., c.ink);
        if (remaining == 0.) {
            c.hit(back, route, label);
        }
    }
    if (page.tuningTab.isEmpty()) {
        c.terminalHeader(title, "03", "SETTINGS / 终端配置", titleLeft);
    } else {
        c.terminalHeader(title, "AU", "AUDIO / 音频链路", titleLeft);
    }

    if (remaining > 0.) {
        c.restore();
    }
    if (contentTop > SearchTop) {
        const QRectF search{Left, SearchTop, Width, std::max(SearchHeight, m_settingsTouchSize)};
        const bool canSubmit = page.searching && !page.matches.isEmpty();
        c.terminalSearchField(search, page.focus == "settings:search", canSubmit);
        c.field("settingsSearch", search.adjusted(0., 0., -m_settingsTouchSize, 0.));
        if (canSubmit) {
            const QRectF submit{Right - m_settingsTouchSize, search.top(), m_settingsTouchSize, search.height()};
            if (page.focus == "settings:search-submit") {
                c.border(submit, c.amber);
            }
            c.hit(submit, "settings:search-submit", "打开第一项设置");
        }
    }
    const double viewportHeight = std::max(0., c.interactionBottom() - contentTop);
    const QRectF viewport{Left, contentTop, Width, viewportHeight};
    const QRectF visualViewport{Left, contentTop, Width, std::max(0., c.contentBottom - contentTop)};
    const auto fixedHits = c.hits.size();
    const auto finishContent = [&] {
        c.endContent();
        // 位移期间不让用户误触尚未到位的设置项。
        if (remaining > 0.) {
            while (c.hits.size() > fixedHits) {
                c.hits.removeLast();
            }
        }
    };
    if (remaining == 0.) {
        c.field("settingsScroll", {0., contentTop, 393., viewportHeight});
    }
#if RHINE_DSP
    if (!page.tuningTab.isEmpty()) {
        c.beginContent(contentTop);
        animate();
        m_settingsMaximum = AcousticTuning::paint(c, page.model, viewport, page.tuningTab, page.focus, page.target, touchSize);
        finishContent();
        return;
    }
#endif
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    const bool showTuning = PlaybackCapabilities::tuningAvailable() && source["provider"] != WebMusic::Id;
#else
    const bool showTuning = PlaybackCapabilities::tuningAvailable();
#endif
    const double featuredHeight = showTuning ? 2. * AudioFaceHeight + 12. : AudioFaceHeight + 6.;
    const bool showRehearsal = std::any_of(page.categories.cbegin(), page.categories.cend(),
                                           [](const auto &item) { return item.id == "rehearsal"; });
    const auto categoryCount = std::max<qsizetype>(0, page.categories.size() - 1);
    const double indexHeight = featuredHeight + (grouped ? GroupGap - 6. + categoryCount * categoryHeight
                                                         : CategoryPairHeight + IndexGap + (showRehearsal ? 4 : 3) * categoryHeight);
    const double indexInset = c.glass() ? 10. : std::clamp((viewportHeight - indexHeight) * .16, 0., 34.);
    QVector<SettingsSectionLayout> sections;
    double end = contentTop;
    double offset = page.model.scroll;
    if (page.showCategories) {
        end += indexInset + indexHeight;
    } else if (page.searching) {
        end += resultHeight * page.matches.size();
    } else {
        for (const auto &section : page.model.sections) {
            SettingsSectionLayout layout{&section, end, end + headerHeight, {}, {}};
            end += headerHeight;
            const auto &renderer = section.meta->customRenderer;
            if (!renderer.isEmpty() && renderer == page.targetRenderer) {
                offset = layout.top - contentTop;
            }
            bool needsSecondCard = false;
            const auto custom = page.custom.value(renderer);
            const bool singleProvider = grouped && std::count_if(custom.cbegin(), custom.cend(),
                [](const auto &item) { return item.card && !item.card->fullWidth; }) == 1;
            for (const auto &item : custom) {
                QRectF bounds;
                if (item.card && !item.card->fullWidth) {
                    const double height = std::max(SourceCardHeight, touchSize);
                    if (needsSecondCard) {
                        bounds = {Right - SourceCardWidth, end - height - SourceCardGap, SourceCardWidth, height};
                    } else {
                        bounds = {Left, end, singleProvider ? Width : SourceCardWidth, height};
                        end += height + SourceCardGap;
                    }
                    needsSecondCard = !needsSecondCard;
                } else {
                    double height = touchSize;
                    if (item.card) {
                        height = std::max(PluginCardHeight, touchSize);
                    } else if (grouped && item.heading) {
                        height = headerHeight + 6.;
                    } else if (item.action.isEmpty()) {
                        height = c.wrap(item.title, Width - 2. * customInset, 12.).size() * NotePitch + 12.;
                    }
                    bounds = {Left, end, Width, height};
                    end += height + (item.card ? SourceCardGap : 0.);
                    needsSecondCard = false;
                }
                if (!page.targetAction.isEmpty() && renderer == page.targetRenderer &&
                    item.action == page.targetAction) {
                    offset = bounds.top() - contentTop;
                }
                layout.customBounds.append(bounds);
            }
            layout.rowsTop = end;
            for (const auto &row : section.rows) {
                const auto note = row.descriptor->compactNote();
                const double noteHeight = note.isEmpty() ? 0. :
                    c.wrap(note, Width - 2. * noteInset, 12.).size() * NotePitch + (grouped ? 7. : 3.);
                const double height = touchSize + noteHeight;
                const double expandedHeight = row.expanded ? row.choices.size() * touchSize : 0.;
                if (row.descriptor->id == page.target) {
                    if (row.expanded) {
                        // 展开时只移动必要的距离，长列表仍由同一个正文视口连续滚动。
                        const double visibleHeight = std::min(height + expandedHeight, viewport.height());
                        offset = std::clamp(offset, end + visibleHeight - viewport.bottom(), end - contentTop);
                    } else {
                        const bool firstItem = layout.heights.isEmpty() && layout.customBounds.isEmpty();
                        const double targetTop = firstItem ? layout.top : end;
                        offset = targetTop - contentTop;
                    }
                }
                layout.heights.append(height);
                end += height + expandedHeight;
            }
            layout.rowsHeight = end - layout.rowsTop;
            end += grouped ? GroupGap : 12.;
            sections.append(std::move(layout));
        }
    }
    m_settingsMaximum = std::max(0., end - viewport.bottom());
    offset = std::clamp(offset, 0., m_settingsMaximum);
    page.model.scroll = offset;

    c.beginContent(contentTop);
    animate();
    if (page.showCategories) {
        categoryIndex(c, page.categories, contentTop + indexInset - offset, categoryHeight,
                      source["providerName"].toString(), showTuning);
    } else if (page.searching) {
        if (page.matches.isEmpty()) {
            c.text("没有符合的设置项", Left, contentTop + 16., 16., Width, "regular", c.muted);
        }
        const auto [first, last] = c.visibleRows(contentTop - offset, resultHeight, page.matches.size());
        for (int index = first; index < last; ++index) {
            const auto &match = page.matches.at(index);
            const auto group = std::find_if(page.categories.cbegin(), page.categories.cend(),
                                            [&](const auto &item) { return item.id == match.category; });
            const auto route = "settings:found:" + QString::number(index);
            const double y = contentTop + index * resultHeight - offset;
            auto detail = group == page.categories.cend() ? QString() : group->name;
            if (!match.note.isEmpty()) {
                detail += QStringLiteral(" · ") + match.note;
            }
            settingsLink(c, {Left, y, Width, resultHeight}, match.title, route, detail,
                         page.focus == route);
        }
    }

    for (const auto &layout : sections) {
        const auto &section = *layout.section;
        const double top = layout.top - offset;
        double y = layout.rowsTop - offset;
        if (c.glass()) {
            c.text(section.meta->titleZh, Left + GroupInset, top + 8., 16., Width - 2 * GroupInset, "demibold");
            if (layout.rowsHeight > 0.) {
                settingsGroup(c, {Left, y, Width, layout.rowsHeight});
            }
        } else {
            c.fillSurface({Left, top + 2., Width, SectionHeaderHeight - 5.}, c.raised);
            c.fill({Left + 9., top + 14., 4., 4.}, c.amber);
            c.text(section.meta->titleZh, Left + 21., top + 7., 15., Width - 29., "demibold");
        }
        qsizetype customIndex = 0;
        for (const auto &item : page.custom.value(section.meta->customRenderer)) {
            const auto bounds = layout.customBounds.at(customIndex++).translated(0., -offset);
            if (bounds.intersects(visualViewport)) {
                if (item.card) {
                    sourceCard(c, bounds, item, page.focus == item.action);
                } else if (grouped && item.heading) {
                    c.text(item.title, Left + customInset, bounds.bottom() - 24., 16.,
                           Width - 2. * customInset, "demibold");
                } else if (item.action.isEmpty()) {
                    c.paragraph(item.title, Left + customInset, bounds.top() + 5., 12.,
                                Width - 2. * customInset, c.muted, "regular", 0, NotePitch / 12.);
                } else {
                    settingsLink(c, bounds, item.title, item.action, {}, page.focus == item.action);
                }
            }
        }
        qsizetype index = 0;
        for (const auto &row : section.rows) {
            const double height = layout.heights.at(index++);
            if (y + height > contentTop && y < visualViewport.bottom()) {
                const auto &descriptor = *row.descriptor;
                const auto title = descriptor.actionLabel.isEmpty() ? row.label : descriptor.actionLabel;
                double controlWidth = std::clamp(c.measure(title, 13.) + (grouped ? 36. : 30.),
                                                 std::max(70., touchSize), 154.);
                if (isNumeric(descriptor.kind)) {
                    controlWidth = std::min(c.measure(row.label, 13., "demibold") + 12. + 2 * touchSize, 208.);
                }
                const QRectF control{Right - controlWidth - (grouped ? GroupInset : 0.), y, controlWidth, touchSize};
                const double titleWidth = control.left() - Left - noteInset - 10.;
                const auto &rowTitle = row.title.isEmpty() ? descriptor.titleZh : row.title;
                const double titleSize = grouped ? 15. : 14.;
                const auto weight = grouped ? "regular" : "demibold";
                const auto titleLines = c.wrap(rowTitle, titleWidth, titleSize, weight);
                const auto lineCount = std::min<qsizetype>(2, titleLines.size());
                const double labelTop = y + (touchSize - lineCount * 17.) / 2.;
                c.paragraph(rowTitle, Left + noteInset, labelTop, titleSize, titleWidth,
                            row.enabled ? c.ink : c.muted, weight, 2, 17. / titleSize);
                c.paragraph(descriptor.compactNote(), Left + noteInset, y + touchSize - (grouped ? 4. : 0.),
                            12., Width - 2. * noteInset, c.muted, "regular", 0, NotePitch / 12.);
                if (!grouped || index < section.rows.size() || row.expanded) {
                    c.fill({Left + noteInset, y + height - .7, Width - noteInset, .7}, c.line);
                }
                settingsControl(c, row, control, page.focus);
            }
            y += height;
            if (row.expanded) {
                settingsOptions(c, row, y, touchSize, viewport, page.focus);
                y += touchSize * row.choices.size();
            }
        }
    }
    finishContent();
}
