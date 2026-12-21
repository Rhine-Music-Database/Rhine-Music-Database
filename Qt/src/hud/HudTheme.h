#pragma once

#include <QJsonArray>
#include <QRectF>
#include <QString>
#include <QVector>
#include <functional>

namespace HudUi {
enum class Design { Rhine, Glass };
enum class Material { None, Apple, Frosted };

struct Environment {
    Design design;
    bool dark;
    double textScale;
};

enum class ButtonRole { Primary, Secondary };

struct Action {
    QString label;
    QString route;
};

struct Tab {
    QString title;
    QString subtitle;
    QString route;
    int page;
};

struct Tabs {
    QVector<Tab> items;
    int selected;
    int previous;
    double remaining;
};

// 布局和命中共用舞台坐标，主题不访问播放器或宿主窗口。
struct Canvas {
    std::function<void(double, double, double, double, QJsonArray)> fill;
    std::function<void(QString, double, double, double, QString, QJsonArray)> text;
    std::function<void(QString, double, double, double, double, QString)> limited;
    std::function<QString(QString, double, double, QString)> fit;
    std::function<void(double, double, double, double, QString, QString)> hit;
    std::function<void(QString, double, double, double, double)> image;
    std::function<void(const Action &, double, double, double, double)> link;
    std::function<void(QRectF, double, QJsonArray)> rounded;
    std::function<void(QRectF, QString, double, QString, QJsonArray)> centered;
    std::function<void(QRectF, bool)> favorite;
    std::function<double(QString, double, QString)> measure;

    void bind(const QRectF &rect, const Action &action) const {
        if (!action.route.isEmpty()) {
            hit(rect.x(), rect.y(), rect.width(), rect.height(), action.route, action.label);
        }
    }
};

struct Column {
    double x;
    double top;
    double width;

    QRectF take(double height, double gap = 0.) {
        const QRectF rect(x, top, width, height);
        top += height + gap;
        return rect;
    }
};

struct Palette {
    QJsonArray ink;
    QJsonArray accent;
    QJsonArray surface;
};

struct Context;

enum class Shape { Panel, Group, Selection, Capsule, Artwork };
struct Corners {
    double group = 0;
    double selection = 0;
    double artwork = 0;
    bool capsule = false;
};

struct Theme {
    Corners corners{};
    double radius(Shape shape, const QRectF &bounds) const;
    double panelRadius;
    double titleSize;
    double titleTop;
    double favoriteInset;
    bool bilingual;
    QRectF (*header)(const Context &, const QRectF &title, const QString &id, bool favorite);
    Palette (*palette)(bool dark);
    void (*button)(const Context &, const QRectF &, const Action &, ButtonRole);
    void (*tabs)(const Context &, const QRectF &, const Tabs &);
    void (*actions)(const Context &, Column &, const Action &play, const Action &playlist,
                    const QVector<Action> &extra, bool expanded);
    void (*listRow)(const Context &, const QRectF &, bool selected);
};

extern const Theme Rhine;
extern const Theme Glass;

inline const Theme &theme(Design design) {
    return design == Design::Glass ? Glass : Rhine;
}

struct Context {
    const Canvas &canvas;
    Environment env;
    const Theme &components;
    Palette colors;

    Context(const Canvas &canvas, Environment environment)
        : canvas(canvas), env(environment), components(theme(env.design)),
          colors(components.palette(env.dark)) {
    }

    void button(const QRectF &bounds, const Action &action, ButtonRole role = ButtonRole::Secondary) const {
        if (!action.route.isEmpty()) {
            components.button(*this, bounds, action, role);
            canvas.bind(bounds, action);
        }
    }
};

QString roundedRectPath(const QRectF &rect, double radius);
}
