#pragma once
#include "Glyphs.h"
#include "hud/HudTheme.h"
#include "HudGlassSurface.h"
#include <QJsonObject>
#include <QRectF>
#include <QVector>

// 393 pt 设计坐标；可视区域、命中区域与输入区域由同一次排版产生。
class ResponsiveHudCanvas {
  public:
    ResponsiveHudCanvas(Glyphs &glyphs, double unit, double height, bool dark, bool glass = false,
                        bool appleGlass = false);
    static QJsonArray paperColor(bool dark, bool glass = false);
    bool glass() const {
        return m_glass;
    }
    bool appleGlass() const {
        return m_appleGlass;
    }
    QJsonArray likedColor() const {
        return glass() ? QJsonArray{1., .27, .34, 1.} : amber;
    }
    void setForeground(const QJsonObject &colors);
    QJsonArray commands;
    QJsonArray hits;
    QJsonObject fields;
    QVector<HudGlassSurface> glassSurfaces;
    double height;
    double unit;
    double contentBottom = 693;
    void setInteractionBottom(double value) {
        m_interactionBottom = value;
    }
    double interactionBottom() const {
        return m_interactionBottom.value_or(contentBottom);
    }
    QJsonArray ink;
    QJsonArray muted;
    QJsonArray line;
    QJsonArray paper;
    QJsonArray surface;
    QJsonArray raised;
    QJsonArray amber;
    QJsonArray terminal;
    QJsonArray terminalText;
    QPair<int, int> visibleRows(double top, double stride, int count) const;
    void fill(QRectF rect, QJsonArray color);
    void fillSurface(QRectF rect, QJsonArray color, HudUi::Shape shape = HudUi::Shape::Group);
    void selection(QRectF rect, QJsonArray color, QJsonArray stripe, double stripeWidth = 2.);
    void trackSelection(double top, double height);
    void roundedFill(QRectF rect, double radius, QJsonArray color);
    void ellipseOutline(QRectF rect, QJsonArray color, double width = 1.);
    void border(QRectF rect, QJsonArray color, HudUi::Shape shape = HudUi::Shape::Group);
    void beginGlassSurface(QRectF rect, double radius);
    void endGlassSurface();
    static void checkedCorner(QJsonArray &commands, double right, double top,
                              const QJsonArray &fill, const QJsonArray &check);
    void save();
    void restore();
    void alpha(double opacity);
    void translate(double x, double y);
    void clip(QRectF rect);
    void text(QString value, double x, double y, double size = 14, double width = 353,
              QString weight = "regular", QJsonArray color = {});
    // 逐个字素省略，返回实际文字宽度，便于在曲名或昵称后紧跟辅助信息。
    double textElided(const QString &value, double x, double y, double size, double width,
                      const QString &weight = "regular", const QJsonArray &color = {});
    void blurText(QString value, double x, double y, double size = 14, double width = 353,
                  QString weight = "regular", QJsonArray color = {}, double radius = 1.6);
    void rightText(QString value, double right, double y, double size, QString weight, QJsonArray color);
    QStringList wrap(QString value, double width, double size, QString weight = "regular");
    QRectF textBounds(QString value, double size, double width, const QString &weight);
    double measure(QString value, double size, QString weight = "regular");
    double paragraph(QString value, double x, double y, double size, double width, QJsonArray color = {},
                     QString weight = "regular", int maximumLines = 0, double lineSpacing = 1.5);
    void centered(QString value, double cx, double cy, double size, QString weight = "regular",
                  QJsonArray color = {});
    void icon(QString name, double x, double y, double size = 20, QJsonArray color = {});
    void symbol(QString name, double cx, double cy, double pointSize, QString weight = "regular",
                QJsonArray color = {});
    void image(QString key, QRectF rect);
    void roundedImage(QString key, QRectF rect, double radius, bool aspectFill = false);
    void hit(QRectF rect, QString action, QString label, QJsonObject details = {});
    void field(QString name, QRectF rect);
    void fieldUnclipped(QString name, QRectF rect);
    void button(QRectF rect, QString title, QString action, bool primary = false, bool selected = false);
    void actionButton(QRectF rect, QString iconName, QString title, QString action, bool primary = false,
                      bool selected = false, bool enabled = true);
    void chip(QRectF rect, QString title, QString action, bool selected = false);
    void section(double y, QString title, QString subtitle = {});
    void row(double y, QString title, QString artist, QString stamp, QString action, QString number = {},
             bool current = false, QString remove = {}, QString playAction = {}, QString image = {},
             bool hasImage = false, const QString &titleNote = {});
    void indexRow(double y, QString title, QString subtitle, QString action, QString iconName);
    void beginContent(double top = 158);
    double contentTop() const { return m_clipTop; }
    void endContent();
    QRectF rootTitle(const QString &title, double width, double collapse = 0., bool reduced = false);
    void terminalHeader(const QString &title, const QString &code, const QString &identifier, double titleLeft = 20.);
    void terminalSearchField(QRectF bounds, bool focused = false, bool canSubmit = true);
    void header(QString title, bool back, bool libraryBack = false, bool showSettings = true);
    void finish();

  private:
    void storeField(QString name, QRectF rect);
    QString fitText(QString value, double size, double width, const QString &weight);
    Glyphs &m_glyphs;
    const bool m_dark;
    const bool m_glass;
    const bool m_appleGlass;
    QJsonArray m_outerCommands;
    QRectF m_glassRect;
    double m_glassRadius = 0;
    bool m_inGlassSurface = false;
    double m_clipTop = 0;
    std::optional<double> m_interactionBottom;
    bool m_content = false;
};
