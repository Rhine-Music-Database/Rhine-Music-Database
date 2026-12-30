#include "AppBrand.h"
#include "ResponsiveHudCanvas.h"
#include "PlaybackCapabilities.h"
#include "ToolbarIcons.h"
#include "hud/HudTheme.h"
#include <QTextBoundaryFinder>
#include <algorithm>
#include <cmath>
#include <utility>

ResponsiveHudCanvas::ResponsiveHudCanvas(Glyphs &glyphs, double scale, double h, bool dark, bool glass,
                                         bool appleGlass)
    : height(h), unit(scale), m_glyphs(glyphs), m_dark(dark), m_glass(glass),
      m_appleGlass(glass && appleGlass) {
    paper = paperColor(dark, glass);
    if (m_glass) {
        // 透明主题只提供深色界面：配色只由 glass 决定，不跟随可能残留的浅色主题，
        // 否则浅色 ink 会压在不铺纸色的深蓝场景上。竖屏透明主题沿用 3D 场景的深蓝底色，
        // 搭配冰空蓝强调色与同色相层级表面。
        amber = {110. / 255., 180. / 255., 255. / 255., 1};
        ink = {236. / 255., 241. / 255., 248. / 255., 1};
        muted = {154. / 255., 168. / 255., 190. / 255., 1};
        line = {50. / 255., 66. / 255., 94. / 255., 1};
        surface = {24. / 255., 33. / 255., 50. / 255., 1};
        raised = {33. / 255., 45. / 255., 66. / 255., 1};
        terminal = {28. / 255., 39. / 255., 59. / 255., 1};
        terminalText = {236. / 255., 241. / 255., 248. / 255., 1};
    } else {
        amber = {.780, .608, .224, 1};
        ink = dark ? QJsonArray{.925, .933, .886, 1} : QJsonArray{.082, .110, .090, 1};
        muted = dark ? QJsonArray{.63, .68, .60, 1} : QJsonArray{.404, .431, .388, 1};
        line = dark ? QJsonArray{.23, .28, .24, 1} : QJsonArray{.741, .753, .702, 1};
        surface = dark ? QJsonArray{.125, .165, .137, 1} : QJsonArray{.910, .902, .863, 1};
        raised = dark ? QJsonArray{.165, .208, .173, 1} : QJsonArray{.871, .875, .820, 1};
        terminal = {.133, .165, .145, 1};
        terminalText = {.929, .941, .875, 1};
    }
    commands.append(QJsonArray{"save"});
    commands.append(QJsonArray{"scale", unit, unit});
}
QJsonArray ResponsiveHudCanvas::paperColor(bool dark, bool glass) {
    if (glass) {
        return {14. / 255., 20. / 255., 32. / 255., 1};
    }
    return dark ? QJsonArray{.075, .110, .094, 1} : QJsonArray{.933, .925, .894, 1};
}
void ResponsiveHudCanvas::setForeground(const QJsonObject &colors) {
    const auto assign = [&](const char *key, QJsonArray &target) {
        const auto value = colors.value(QLatin1String(key));
        if (value.isArray() && value.toArray().size() >= 3) {
            target = value.toArray();
        }
    };
    assign("ink", ink);
    assign("muted", muted);
    assign("line", line);
    assign("amber", amber);
}
QPair<int, int> ResponsiveHudCanvas::visibleRows(double top, double stride, int count) const {
    const int first = std::clamp(int(std::floor((m_clipTop - top) / stride)), 0, count);
    const int last = std::clamp(int(std::ceil((contentBottom - top) / stride)), first, count);
    return {first, last};
}
void ResponsiveHudCanvas::fill(QRectF r, QJsonArray c) {
    if (m_content && (r.bottom() <= m_clipTop || r.top() >= contentBottom)) {
        return;
    }
    commands.append(QJsonArray{"fill", c, r.x(), r.y(), r.width(), r.height()});
}
void ResponsiveHudCanvas::fillSurface(QRectF r, QJsonArray color, HudUi::Shape shape) {
    if (m_glass) {
        roundedFill(r, HudUi::Glass.radius(shape, r), color);
    } else {
        fill(r, color);
    }
}
void ResponsiveHudCanvas::selection(QRectF r, QJsonArray color, QJsonArray stripe, double stripeWidth) {
    fillSurface(r, color, HudUi::Shape::Selection);
    if (!m_glass) {
        fill({r.left(), r.top(), stripeWidth, r.height()}, stripe);
    }
}
void ResponsiveHudCanvas::trackSelection(double top, double height) {
    // 封面从 x=20 开始。莱茵主题把底色外扩，给金线和封面之间留出 6 点间距。
    const double inset = m_glass ? 20. : 12.;
    selection({inset, top, 393. - 2 * inset, height}, raised, amber);
}
void ResponsiveHudCanvas::roundedFill(QRectF r, double radius, QJsonArray c) {
    if (m_content && (r.bottom() <= m_clipTop || r.top() >= contentBottom)) {
        return;
    }
    commands.append(QJsonArray{"fill-path", HudUi::roundedRectPath(r, radius), c});
}
void ResponsiveHudCanvas::beginGlassSurface(QRectF rect, double radius) {
    if (m_inGlassSurface || rect.isEmpty()) {
        return;
    }
    m_inGlassSurface = true;
    m_glassRect = rect;
    m_glassRadius = radius;
    m_outerCommands.swap(commands);
    commands = {};
    commands.append(QJsonArray{"save"});
    commands.append(QJsonArray{"scale", unit, unit});
}
void ResponsiveHudCanvas::endGlassSurface() {
    if (!m_inGlassSurface) {
        return;
    }
    commands.append(QJsonArray{"restore"});
    QJsonArray surfaceCommands;
    surfaceCommands.swap(commands);
    commands.swap(m_outerCommands);
    m_inGlassSurface = false;
    glassSurfaces.append(HudGlassSurface{QRectF(m_glassRect.topLeft() * unit, m_glassRect.size() * unit),
                                         m_glassRadius * unit, std::move(surfaceCommands)});
}
void ResponsiveHudCanvas::ellipseOutline(QRectF r, QJsonArray c, double width) {
    commands.append(QJsonArray{"ellipse-stroke", c, r.x(), r.y(), r.width(), r.height(), width});
}
void ResponsiveHudCanvas::checkedCorner(QJsonArray &commands, double right, double top,
                                        const QJsonArray &fill, const QJsonArray &check) {
    commands.append(QJsonArray{"save"});
    commands.append(QJsonArray{"translate", right, top});
    commands.append(QJsonArray{"fill-path", "M -30 0 L 0 0 L 0 30 Z", fill});
    commands.append(QJsonArray{"path", "M -17 8 L -12 13 L -5 4", 2.5, check});
    commands.append(QJsonArray{"restore"});
}

void ResponsiveHudCanvas::border(QRectF r, QJsonArray c, HudUi::Shape shape) {
    if (m_glass) {
        if (!m_content || (r.bottom() > m_clipTop && r.top() < contentBottom)) {
            commands.append(
                QJsonArray{"path", HudUi::roundedRectPath(r, HudUi::Glass.radius(shape, r)), .8, c});
        }
        return;
    }
    fill({r.x(), r.y(), r.width(), .7}, c);
    fill({r.x(), r.bottom(), r.width(), .7}, c);
    fill({r.x(), r.y(), .7, r.height()}, c);
    fill({r.right(), r.y(), .7, r.height()}, c);
}
void ResponsiveHudCanvas::save() {
    commands.append(QJsonArray{"save"});
}
void ResponsiveHudCanvas::restore() {
    commands.append(QJsonArray{"restore"});
}
void ResponsiveHudCanvas::alpha(double opacity) {
    commands.append(QJsonArray{"alpha", opacity});
}
void ResponsiveHudCanvas::translate(double x, double y) {
    commands.append(QJsonArray{"translate", x, y});
}
void ResponsiveHudCanvas::clip(QRectF rect) {
    commands.append(QJsonArray{"clip", rect.x(), rect.y(), rect.width(), rect.height()});
}
QString ResponsiveHudCanvas::fitText(QString v, double size, double width, const QString &weight) {
    if (m_glyphs.width(v, size, weight) > width) {
        const auto original = v;
        while (!v.isEmpty() && m_glyphs.width(v + "…", size, weight) > width) {
            v.chop(1);
        }
        if (v != original) {
            const auto boundary = v.lastIndexOf(' ');
            if (boundary > 0) {
                v = v.left(boundary).trimmed();
            }
            v += "…";
        }
    }
    return v;
}
void ResponsiveHudCanvas::text(QString v, double x, double y, double size, double width, QString weight,
                               QJsonArray c) {
    if ((m_content && (y + size < m_clipTop || y > contentBottom)) || v.isEmpty() || width <= 0) {
        return;
    }
    commands.append(QJsonArray{"text", fitText(std::move(v), size, width, weight), x, y, size, weight, 0,
                               c.isEmpty() ? ink : c});
}
double ResponsiveHudCanvas::textElided(const QString &value, double x, double y, double size, double width,
                                       const QString &weight, const QJsonArray &color) {
    if (value.isEmpty() || width <= 0.) {
        return 0.;
    }
    const double full = measure(value, size, weight);
    if (full <= width) {
        text(value, x, y, size, width, weight, color);
        return full;
    }
    // 曲名和昵称中间常有空格，按实际宽度截断，避免整段副标题被省略。
    const auto dots = QStringLiteral("…");
    QTextBoundaryFinder glyph(QTextBoundaryFinder::Grapheme, value);
    qsizetype lo = 0, hi = value.size();
    while (lo + 1 < hi) {
        glyph.setPosition((lo + hi) / 2);
        auto cut = glyph.isAtBoundary() ? glyph.position() : glyph.toNextBoundary();
        if (cut >= hi) {
            cut = glyph.toPreviousBoundary();
        }
        if (cut <= lo) {
            break;
        }
        if (measure(value.first(cut) + dots, size, weight) <= width) {
            lo = cut;
        } else {
            hi = cut;
        }
    }
    const auto fitted = value.first(lo).trimmed() + dots;
    text(fitted, x, y, size, width, weight, color);
    return measure(fitted, size, weight);
}
void ResponsiveHudCanvas::blurText(QString v, double x, double y, double size, double width, QString weight,
                                   QJsonArray c, double radius) {
    if ((m_content && (y + size < m_clipTop || y > contentBottom)) || v.isEmpty() || width <= 0) {
        return;
    }
    if (m_glyphs.width(v, size, weight) > width) {
        const auto original = v;
        while (!v.isEmpty() && m_glyphs.width(v + "…", size, weight) > width) {
            v.chop(1);
        }
        if (v != original) {
            const auto boundary = v.lastIndexOf(' ');
            if (boundary > 0) {
                v = v.left(boundary).trimmed();
            }
            v += "…";
        }
    }
    commands.append(QJsonArray{"blur-text", v, x, y, size, weight, 0, c.isEmpty() ? ink : c, radius});
}
void ResponsiveHudCanvas::rightText(QString v, double right, double y, double size, QString weight,
                                    QJsonArray color) {
    text(v, right - m_glyphs.width(v, size, weight), y, size, right, weight, color);
}
QStringList ResponsiveHudCanvas::wrap(QString v, double width, double size, QString weight) {
    return m_glyphs.wrap(v, width, size, weight);
}
QRectF ResponsiveHudCanvas::textBounds(QString value, double size, double width, const QString &weight) {
    const auto bounds = m_glyphs.bounds(fitText(value, size, width, weight), size, weight);
    return {bounds["x"].toDouble(), bounds["y"].toDouble(),
            bounds["width"].toDouble(), bounds["height"].toDouble()};
}
double ResponsiveHudCanvas::measure(QString v, double size, QString weight) {
    return m_glyphs.width(v, size, weight);
}
double ResponsiveHudCanvas::paragraph(QString v, double x, double y, double size, double width, QJsonArray c,
                                      QString weight, int maximumLines, double lineSpacing) {
    const auto lines = m_glyphs.wrap(v, width, size, weight);
    const int count = maximumLines > 0 ? std::min(maximumLines, int(lines.size())) : lines.size();
    for (int index = 0; index < count; ++index) {
        text(lines[index] + (index == count - 1 && count < lines.size() ? "…" : ""), x, y, size, width,
             weight, c);
        y += size * lineSpacing;
    }
    return y;
}
void ResponsiveHudCanvas::centered(QString value, double cx, double cy, double size, QString weight,
                                   QJsonArray color) {
    const auto bounds = m_glyphs.bounds(value, size, weight);
    text(value, cx - bounds["x"].toDouble() - bounds["width"].toDouble() / 2,
         cy - bounds["y"].toDouble() - bounds["height"].toDouble() / 2, size, 393, weight, color);
}
void ResponsiveHudCanvas::icon(QString name, double x, double y, double size, QJsonArray color) {
    static const QHash<QString, QString> paths{
        {"back", "M 15 5 L 8 12 L 15 19"},
        {"chevron-right", "M 9 5 L 16 12 L 9 19"},
        {"quote-bubble", "M 6 3 H 18 Q 22 3 22 7 V 14 Q 22 18 18 18 H 11 L 6 22 V 18 Q 2 18 2 14 V 7 "
                         "Q 2 3 6 3 Z M 7.5 8 H 10 V 10.5 Q 10 12.5 8 13.5 M 10 10.5 H 7.5 V 8 "
                         "M 14 8 H 16.5 V 10.5 Q 16.5 12.5 14.5 13.5 M 16.5 10.5 H 14 V 8"},
        {"comment", "M 8 4 H 16 Q 22 4 22 10 V 12 Q 22 18 16 18 H 11 L 6 21 V 17 "
                    "Q 2 16 2 12 V 10 Q 2 4 8 4 Z M 7 10 H 17 M 7 13 H 13"},
        {"right", "M 4 12 L 20 12 L 14 6 M 20 12 L 14 18"},
        {"down", "M 12 3 L 12 21 L 6 15 M 12 21 L 18 15"},
        {"play", "M 8 4 L 21 12 L 8 20 Z"},
        {"prev", "M 5 4 L 5 20 M 20 4 L 8 12 L 20 20 Z"},
        {"next", "M 19 4 L 19 20 M 4 4 L 16 12 L 4 20 Z"},
        {"transport-prev", "M 4 4 L 4 20 M 19 4 Q 21 3 21 6 L 21 18 Q 21 21 19 20 L 8 14 Q 5 12 8 10 Z"},
        {"transport-next", "M 20 4 L 20 20 M 5 4 Q 3 3 3 6 L 3 18 Q 3 21 5 20 L 16 14 Q 19 12 16 10 Z"},
        {"trash", "M 3 6 L 21 6 M 9 6 L 9 3 L 15 3 L 15 6 M 5 6 L 6 21 L 18 21 L 19 6 "
                  "M 10 9 L 10 18 M 14 9 L 14 18"},
        {"queue", "M 3 5 L 21 5 M 3 10 L 21 10 M 3 15 L 12 15 M 17 14 L 22 18 L 17 22 Z"},
        {"compass", "M 21 12 C 21 24 3 24 3 12 C 3 0 21 0 21 12 Z M 16 7 L 14 14 L 7 17 L 10 10 Z"},
        {"folder", "M 2 6 L 9 6 L 11 8 L 22 8 L 22 21 L 2 21 Z M 2 6 L 2 3 L 9 3 L 11 6 L 21 6"},
        {"heart", "M 12 24 L 0 12 L 0 5 L 5 0 L 10 0 L 12 3 L 14 0 L 19 0 L 24 5 L 24 12 Z"},
        {"close", "M 6 6 L 18 18 M 6 18 L 18 6"},
        {"user", "M 16 6 C 16 12 8 12 8 6 C 8 0 16 0 16 6 Z M 4 22 C 4 12 20 12 20 22"},
        {"more", "M 5 12 L 6 12 M 11 12 L 12 12 M 17 12 L 18 12"},
        {"mode-off", "M 3 6 L 20 6 M 3 12 L 20 12 M 3 18 L 13 18 M 17 15 L 21 18 L 17 21"},
        {"mode-all", "M 3 11 L 3 9 Q 3 6 6 6 L 20 6 L 17 3 M 20 6 L 17 9 M 21 13 L 21 15 Q 21 18 18 18 L 4 "
                     "18 L 7 21 M 4 18 L 7 15"},
        {"mode-one", "M 3 10 Q 3 5 7 5 L 20 5 L 17 2 M 20 5 L 17 8 M 21 14 Q 21 19 17 19 L 4 19 L 7 22 M 4 "
                     "19 L 7 16 M 10 11 L 12.5 9 L 12.5 15"},
        {"mode-shuffle", "M 3 6 C 10 6 13 18 20 18 L 17 15 M 20 18 L 17 21 M 3 18 Q 6 18 9 15 M 14 9 Q 17 6 "
                         "20 6 L 17 3 M 20 6 L 17 9"},
        {"sort", "M 4 6 L 20 6 M 7 12 L 17 12 M 10 18 L 14 18"}};
    static const QHash<QString, QString> filledPaths{
        {"waveform", ToolbarIcons::waveform},
        {"switch-2", ToolbarIcons::switchTwo},
        {"music-note-list", ToolbarIcons::musicNoteList},
        {"diagnostics-clipboard", ToolbarIcons::diagnosticsClipboard},
        {"external-drive", ToolbarIcons::externalDrive},
        {"search", ToolbarIcons::search},
        {"settings", ToolbarIcons::settings},
        {"heart-filled", paths.value(QStringLiteral("heart"))}};
    commands.append(QJsonArray{"save"});
    commands.append(QJsonArray{"translate", x, y});
    commands.append(QJsonArray{"scale", size / 24, size / 24});
    const auto resolved = color.isEmpty() ? ink : color;
    if (name == "more") {
        for (const auto dot : {4., 10., 16.}) {
            commands.append(QJsonArray{"ellipse", resolved, dot, 10., 4., 4.});
        }
    } else if (m_glass && name == "play") {
        commands.append(QJsonArray{"fill-path", "M 6 5 Q 6 2 9 4 L 20 10 Q 23 12 20 14 L 9 20 Q 6 22 6 19 Z",
                                   resolved});
    } else if (const auto fillIt = filledPaths.constFind(name); fillIt != filledPaths.cend()) {
        commands.append(QJsonArray{"fill-path", *fillIt, resolved});
    } else {
        commands.append(QJsonArray{"path", paths.value(name, paths["more"]), 1.5, resolved});
    }
    commands.append(QJsonArray{"restore"});
}
void ResponsiveHudCanvas::symbol(QString name, double cx, double cy, double pointSize, QString weight,
                                 QJsonArray color) {
    commands.append(
        QJsonArray{"symbol", name, cx, cy, pointSize, weight, color.isEmpty() ? ink : color});
}
void ResponsiveHudCanvas::image(QString key, QRectF r) {
    if (!key.isEmpty() && (!m_content || (r.bottom() > m_clipTop && r.top() < contentBottom))) {
        commands.append(QJsonArray{"image", key, r.x(), r.y(), r.width(), r.height()});
    }
}
void ResponsiveHudCanvas::roundedImage(QString key, QRectF r, double radius, bool aspectFill) {
    if (!key.isEmpty() && (!m_content || (r.bottom() > m_clipTop && r.top() < contentBottom))) {
        QJsonArray command{"rounded-image", key, r.x(), r.y(), r.width(), r.height(), radius};
        if (aspectFill) {
            command.append(true);
        }
        commands.append(command);
    }
}
void ResponsiveHudCanvas::hit(QRectF r, QString action, QString label, QJsonObject details) {
    if (m_content) {
        const double bottom = interactionBottom();
        r = r.intersected(QRectF(0, m_clipTop, 393, std::max(0., bottom - m_clipTop)));
    }
    if (action.isEmpty() || r.isEmpty()) {
        return;
    }
    details["x"] = r.x() * unit;
    details["y"] = r.y() * unit;
    details["width"] = r.width() * unit;
    details["height"] = r.height() * unit;
    details["action"] = action;
    details["label"] = label;
    details["fixed"] = true;
    hits.append(details);
}
void ResponsiveHudCanvas::storeField(QString name, QRectF r) {
    fields[name] = QJsonObject{
        {"x", r.x() * unit}, {"y", r.y() * unit}, {"width", r.width() * unit}, {"height", r.height() * unit}};
}
void ResponsiveHudCanvas::field(QString name, QRectF r) {
    if (m_content) {
        const double bottom = interactionBottom();
        r = r.intersected(QRectF(0, m_clipTop, 393, std::max(0., bottom - m_clipTop)));
    }
    if (r.isEmpty()) {
        return;
    }
    storeField(name, r);
}
/** 输入层要按未裁剪几何交给 QML 自己裁剪：被内容带裁掉的部分不能连坐标一起消失。 */
void ResponsiveHudCanvas::fieldUnclipped(QString name, QRectF r) {
    storeField(name, r);
}
void ResponsiveHudCanvas::button(QRectF r, QString title, QString action, bool primary, bool selected) {
    if (m_glass) {
        auto background = ink;
        background[3] = .09;
        if (primary || selected) {
            background = amber;
            background[3] = .18;
        }
        if (!m_inGlassSurface) {
            fillSurface(r, background, HudUi::Shape::Capsule);
        }
        const double size = r.width() >= 100. ? 15. : 13.;
        centered(fitText(title, size, r.width() - 16, "demibold"), r.center().x(), r.center().y(), size,
                 "demibold", primary || selected ? amber : ink);
        hit(r, action, title);
        return;
    }
    fill(r, primary ? amber : selected ? raised : surface);
    if (!primary) {
        border(r, line);
    }
    const QJsonArray primaryInk{.09, .125, .08, 1};
    text(title, r.x() + 12, r.y() + (r.height() - 13) / 2 - 1, 13, r.width() - 24,
         primary ? "demibold" : "regular", primary ? primaryInk : ink);
    hit(r, action, title);
}
void ResponsiveHudCanvas::actionButton(QRectF r, QString iconName, QString title, QString action,
                                       bool primary, bool selected, bool enabled) {
    if (m_glass) {
        auto background = primary ? amber : ink;
        background[3] = primary ? .19 : .10;
        auto color = enabled ? ink : muted;
        if (enabled && selected) {
            color = amber;
        }
        if (!m_inGlassSurface) {
            fillSurface(r, background, HudUi::Shape::Capsule);
        }
        const double size = primary ? 16. : 14.;
        const auto label = fitText(title, size, r.width() - 32., "demibold");
        const double left = r.center().x() - (24. + measure(label, size, "demibold")) / 2.;
        if (m_inGlassSurface && iconName == "play") {
            symbol("play.fill", left + 9., r.center().y(), 15., "semibold", color);
        } else if (m_inGlassSurface && (iconName == "search" || iconName == "sort")) {
            symbol(iconName == "search" ? "magnifyingglass" : "arrow.up.arrow.down", left + 9.,
                   r.center().y(), 14., "semibold", color);
        } else {
            icon(iconName, left, r.center().y() - 9., 18., color);
        }
        centered(label, r.center().x() + 12., r.center().y(), size, "demibold", color);
        if (enabled) {
            hit(r, action, title);
        }
        return;
    }
    if (primary && enabled) {
        fill(r, terminal);
    } else {
        border(r, line);
    }
    if (selected && enabled) {
        fill({r.x() + 8, r.bottom() - 2, r.width() - 16, 2}, amber);
    }
    QJsonArray contentColor = muted;
    if (enabled) {
        contentColor = primary ? terminalText : ink;
    }
    icon(iconName, r.x() + 14, r.y() + (r.height() - 16.) / 2., 16, contentColor);
    text(title, r.x() + 38, r.y() + (r.height() - 12.) / 2. - 1, 12, std::max(0., r.width() - 48.),
         primary && enabled ? "demibold" : "regular", contentColor);
    if (enabled) {
        hit(r, action, title);
    }
}
void ResponsiveHudCanvas::chip(QRectF r, QString title, QString action, bool selected) {
    if (m_glass) {
        if (selected) {
            fillSurface(r, {1., 1., 1., .13}, HudUi::Shape::Capsule);
        }
        centered(fitText(title, 13, r.width() - 12, "demibold"), r.center().x(), r.center().y(), 13,
                 "demibold", selected ? ink : muted);
        hit(r, action, title);
        return;
    }
    if (selected) {
        fill(r, raised);
    }
    border(r, selected ? muted : line);
    text(title, r.x() + 9, r.y() + 12, 11, r.width() - 18, "regular", selected ? ink : muted);
    hit(r, action, title);
}
void ResponsiveHudCanvas::section(double y, QString title, QString subtitle) {
    if (m_glass) {
        text(title, 20, y, 18, 220, "bold");
        return;
    }
    text(title, 20, y, 17, 220, "demibold");
    text(subtitle, 245, y + 5, 9, 128, "regular", muted);
}
void ResponsiveHudCanvas::row(double y, QString title, QString artist, QString stamp, QString action,
                              QString number, bool current, QString remove, QString playAction, QString image,
                              bool hasImage, const QString &titleNote) {
    if (current) {
        trackSelection(y, 68);
    }
    double left = number.isEmpty() ? 20 : 54;
    if (hasImage) {
        left = 74;
    }
    if (hasImage) {
        const QRectF artwork{20, y + 12, 44, 44};
        fillSurface(artwork, surface, HudUi::Shape::Artwork);
        if (!image.isEmpty()) {
            if (m_glass) {
                roundedImage(image, artwork, HudUi::Glass.corners.artwork);
            } else {
                this->image(image, artwork);
            }
        }
        if (!m_glass) {
            border(artwork, line, HudUi::Shape::Artwork);
        }
    } else {
        text(number, 25, y + 24, 11, 26, "regular", muted);
    }
    const double titleRight = playAction.isEmpty() && remove.isEmpty() ? 333 : 300;
    const double titleWidth = titleRight - left - 8;
    if (titleNote.isEmpty()) {
        QJsonArray titleColor = ink;
        if (current) {
            titleColor = m_dark ? amber : QJsonArray{.455, .333, .098, 1};
        }
        text(title, left, y + 12, 14, titleWidth, "demibold", titleColor);
    } else {
        constexpr double noteSize = 11.;
        constexpr double gap = 4.;
        const auto noteWidth = measure(titleNote, noteSize);
        const auto available = titleWidth - noteWidth - gap;
        const auto fittedTitle = fitText(title, 14, available, "demibold");
        text(fittedTitle, left, y + 12, 14, available, "demibold");
        text(titleNote, left + measure(fittedTitle, 14, "demibold") + gap, y + 15, noteSize, noteWidth,
             "regular", m_dark ? amber : QJsonArray{.455, .333, .098, 1});
    }
    text(artist, left, y + 36, 11, titleRight - left, "regular", muted);
    if (remove.isEmpty()) {
        if (playAction.isEmpty()) {
            text(stamp, 333, y + 26, 10, 40, "regular", muted);
        }
    } else {
        icon("close", 342, y + 25, 16);
        hit({329, y + 12, 44, 44}, remove, "移除 " + title);
    }
    const double separatorLeft = m_glass ? left : 20.;
    fill({separatorLeft, y + 67, 373. - separatorLeft, .6}, line);
    hit({20, y, remove.isEmpty() ? 353. : 305., 67}, action, title + titleNote);
    if (!playAction.isEmpty()) {
        text("▶ 全部", 309, y + 24, 10, 64);
        hit({302, y + 12, 71, 44}, playAction, "播放全部 " + title);
    }
}
void ResponsiveHudCanvas::indexRow(double y, QString title, QString subtitle, QString action,
                                   QString iconName) {
    icon(iconName, 20, y + 24, 20);
    if (m_glass) {
        text(title, 52, y + 23, 16, 287, "demibold");
    } else {
        text(title, 52, y + 12, 14, 287, "demibold");
        text(subtitle, 52, y + 36, 11, 287, "regular", muted);
    }
    icon("right", 352, y + 25, 16);
    fill({20, y + 67, 353, .6}, line);
    hit({20, y, 353, 67}, action, title);
}
void ResponsiveHudCanvas::beginContent(double top) {
    m_clipTop = top;
    m_content = true;
    commands.append(QJsonArray{"save"});
    commands.append(QJsonArray{"clip", 0, top, 393, std::max(0., contentBottom - top)});
}
void ResponsiveHudCanvas::endContent() {
    commands.append(QJsonArray{"restore"});
    m_content = false;
}
// 四个一级页面共用同一排版原点。只校正字形的左侧留白，避免中英文切换改变基线。
QRectF ResponsiveHudCanvas::rootTitle(const QString &title, double width, double collapse, bool reduced) {
    const double size = 30. - 12. * collapse;
    const auto bounds = textBounds(title, size, width, "bold");
    const auto reference = textBounds("我的", size, width, "bold");
    const double centeredX = (393. - bounds.width()) * .5;
    const double x = reduced ? 20. : 20. + (centeredX - 20.) * collapse;
    const QPointF origin{x - bounds.left(), 84. + 4. * collapse - reference.center().y()};
    text(title, origin.x(), origin.y(), size, width, "bold");
    return bounds.translated(origin);
}

void ResponsiveHudCanvas::terminalHeader(const QString &title, const QString &code, const QString &identifier,
                                         double titleLeft) {
    if (m_glass) {
#ifndef Q_OS_IOS
        text(RHINE_HUD_BRAND, 23, 39, 11, 115, "demibold", muted);
#endif
        if (titleLeft == 20.) {
            rootTitle(title, 290.);
        } else {
            text(title, titleLeft, 66., 27., 356. - titleLeft, "bold");
        }
        return;
    }
#ifndef Q_OS_IOS
    // 品牌信息分列两端，为灵动岛保留中央留白。
    text(RHINE_HUD_BRAND, 23, 22, 17, 115, "bold");
    text("AUDIO TERMINAL", 23, 43, 7, 115, "regular", muted);
    rightText(RHINE_TERMINAL_CODE, 370, 29, 7, "regular", muted);
#endif
    if (titleLeft == 20.) {
        rootTitle(title, 290.);
    } else {
        text(title, titleLeft, 66., 23., 356. - titleLeft, "demibold");
    }
    fill({20, 104, 25, 14}, amber);
    centered(code, 32.5, 111, 8, "demibold", m_glass ? paper : ink);
    text(identifier, 53, 107, 7, 265, "regular", muted);
    fill({20, 120, 353, .6}, ink);
    auto calibration = line;
    calibration[3] = .6;
    for (double tick = 132; tick < contentBottom; tick += 16) {
        fill({8, tick, 4, .5}, calibration);
    }
}
void ResponsiveHudCanvas::terminalSearchField(QRectF bounds, bool focused, bool canSubmit) {
    fillSurface(bounds, surface, HudUi::Shape::Capsule);
    if (focused || !m_glass) {
        border(bounds, focused ? amber : line, HudUi::Shape::Capsule);
    }
    const double iconTop = bounds.center().y() - 8.5;
    icon("search", bounds.left() + 12., iconTop, 17.);
    icon("right", bounds.right() - 28., iconTop, 17., canSubmit ? ink : muted);
}
void ResponsiveHudCanvas::header(QString title, bool back, bool libraryBack, bool showSettings) {
    if (m_glass) {
        const double x = back ? 60. : 20.;
        const double width = (libraryBack ? 281. : 326.) - x;
        const double center = 66. + textBounds(title, 27., width, "bold").center().y();
        text(title, x, 66., 27., width, "bold");
        if (back) {
            icon("back", 20., center - 11., 22.);
            hit({10., center - 22., 44., 44.}, "close-modal", "返回");
        }
        if (libraryBack) {
            button({291., center - 22., 82., 44.}, "返回", "back");
        } else if (showSettings) {
            icon("settings", 340., center - 11., 22.);
            hit({329., center - 22., 44., 44.}, "settings", "设置");
        }
        return;
    }
    if (back) {
        icon("back", 28, 88);
        hit({16, 76, 44, 44}, "close-modal", "返回");
    }
    const double x = back ? 74 : 20;
    text(RHINE_HUD_BRAND " / AUDIO ARCHIVE", x, 69, 8, libraryBack ? 175 : 240,
         "regular", muted);
    text(title, x, 87, 25, libraryBack ? 185 : back ? 246 : 300, "demibold");
    if (libraryBack) {
        // 独立资料库里左右切换没有意义，右上角改成显眼返回按钮。
        fillSurface({269, 60, 104, 42}, raised);
        border({269, 60, 104, 42}, line);
        icon("left", 281, 71, 18);
        text("返回", 305, 71, 14, 60, "demibold");
        hit({263, 54, 116, 54}, "back", "返回资料库");
        return;
    }
    if (!showSettings) {
        return;
    }
    icon("settings", 341, 79);
    hit({329, 66, 44, 44}, "settings", "设置");
}
void ResponsiveHudCanvas::finish() {
    commands.append(QJsonArray{"restore"});
}
