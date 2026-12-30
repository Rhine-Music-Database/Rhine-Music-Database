#pragma once
#include "hud/HudTheme.h"
#include <QJsonArray>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

// 专辑/歌单/歌手详情卡的只读显示模型；卡片只绘制传入的数据与动作，不持有播放器、账号或网络对象。
namespace CollectionDetailCard {
struct Choice {
    QString label;
    QString action;
    bool selected = false;
    bool enabled = true;
};
struct Fact {
    QString label;
    QString value;
};
struct Row {
    QString number;
    QString title;
    QString titleNote;
    QString artist;
    QString stamp;
    QString image;
    QString action;
    QString label;
    bool current = false;
    bool checked = false;
    QString grip;
};
struct Placement {
    int index;
    double top;
    bool floating = false;
};

// 预览只交换显示位置，保持命中行及播放索引不动。落下时改用已提交的目录索引。
struct Reorder {
    QVector<int> order;
    QVector<double> origins;
    int source = -1;
    int target = -1;
    int landing = -1;
    int count = 0;
    double centerY = 0;
    double liftStart = -1;
    double shiftStart = -1;
    double dropStart = -1;
    double shift = 1;
    double elevation = 0;
    bool dropping = false;
    bool active() const { return source >= 0; }
    bool animating() const { return active() && (dropping || shift < 1 || elevation < 1); }
    void advance(double time, bool reduced);
    void retarget(QVector<int> next, int from, int to, int moved);
    double position(int slot) const;
    QVector<Placement> placements(int first, int last, double top, double height, double unit) const;
};
struct Model {
    bool drawBackground = true;
    // 外框与版式沿用宿主原有布局，卡片只在其内部重新排版。
    QRectF bounds;
    double left = 40;
    double sidebar = 250;
    double x = 326;
    double width = 0;
    double rowsY = 434;
    double rowHeight = 54;
    int rowCount = 9;
    bool dark = false;
    bool glass = false;
    QString kind;
    QString provider;
    QString title;
    QString artist;
    QString archiveId;
    QString coverKey;
    double coverSize = 0;
    QVector<Fact> facts;
    QString quote;
    QVector<Choice> tabs;
    Choice playAll;
    Choice returnToPlayback;
    Choice sort;
    Choice reverseSort;
    Choice search;
    QJsonArray searchFill;
    Choice clearSearch;
    Choice rename;
    Choice remove;
    Choice subscribe;
    Choice source;
    Choice more;
    Choice options;
    Choice select;
    Choice selectAll;
    QVector<Choice> batchActions;
    QString selectionTitle;
    QString selectionHint;
    bool selecting = false;
    bool canMove = false;
    Reorder reorder;
    int totalCount = 0;
    int loadedCount = 0;
    bool searchEditing = false;
    QVector<Row> rows;
    // 移动端按可见窗口惰性读取；闭包持有只读的 Qt 隐式共享数据。
    std::function<Row(int)> rowAt;
    std::function<QString(QString)> image;
    QString emptyMessage;
    QString hint;
    // 连续滚动时行内容上移的小数像素；轨道仍沿用原来的比例语义。
    double rowShift = 0;
    int firstRow = 0;
};
struct Canvas {
    std::function<void(double, double, double, double, QJsonArray)> fill;
    std::function<void(QString, double, double, double, QString, double, QJsonArray)> text;
    std::function<QString(QString, double, double, QString)> fit;
    std::function<QStringList(QString, double, double, QString)> wrap;
    std::function<double(QString, double, QString)> measure;
    std::function<void(double, double, double, double, QString, QString)> hit;
    std::function<void(QString, double, double, double, double)> image;
    std::function<void(QRectF, QJsonArray, HudUi::Shape)> surface;
    std::function<void()> save;
    std::function<void(double, double, double, double)> clip;
    std::function<void()> restore;
    QJsonArray *commands = nullptr;
    std::function<void(QRectF, QString, double, QString, QJsonArray)> glassButton;
};
void appendSelectionMark(QJsonArray &commands, const QRectF &bounds, bool glass, bool checked);
enum class LiftBackground { Surface, Page };
void appendLift(QJsonArray &commands, QRectF bounds, const Reorder &drag, bool dark, bool glass,
                LiftBackground background = LiftBackground::Surface);
void appendRecordCover(QJsonArray &commands, const QRectF &bounds, bool glass);
QRectF searchBounds(double trackLeft, double trackWidth);
void paint(const Model &model, const Canvas &canvas);
}
