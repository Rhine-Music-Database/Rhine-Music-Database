#include "../support/QtTestDiscovery.h"
#include "DesktopLyricsLayout.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>

class DesktopLyricsLayoutTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(extract_content_and_build_frame, "桌面歌词行提取、空行占位、行数截断与锁按钮排版") {
        const QJsonObject untimed{{"timing", "none"}, {"lines", QJsonArray{QJsonObject{{"text", "A"}}}}};
        QVERIFY(!DesktopLyrics::contentAt(untimed, 0).has_value());

        const QJsonObject doc{
            {"timing", "line"},
            {"lines", QJsonArray{
                          QJsonObject{{"text", "   "}, {"translation", "间奏"}},
                          QJsonObject{{"text", "  Hello World  "}, {"translation", "你好世界"}},
                      }},
        };
        QVERIFY(!DesktopLyrics::contentAt(doc, -1).has_value());
        QVERIFY(!DesktopLyrics::contentAt(doc, 2).has_value());

        const auto blank = DesktopLyrics::contentAt(doc, 0, {}, true);
        QVERIFY(blank.has_value());
        QCOMPARE(blank->text, QStringLiteral("•••"));
        QCOMPARE(blank->translation, QStringLiteral("间奏"));

        const auto noTrans = DesktopLyrics::contentAt(doc, 1, {}, false);
        QVERIFY(noTrans.has_value());
        QCOMPARE(noTrans->text, QStringLiteral("Hello World"));
        QVERIFY(noTrans->translation.isEmpty());

        // 自定义固定字宽度量，验证超长行按 maximumLineRows 截断并加省略号。
        DesktopLyrics::TextMetrics metrics;
        metrics.width = [](const QString &text, double size, const QString &) {
            return text.size() * (size * 0.5);
        };
        metrics.wrap = [](const QString &text, double, double, const QString &) {
            return text.split(QLatin1Char('\n'));
        };

        DesktopLyrics::Style style;
        style.maximumLineRows = 2;
        const DesktopLyrics::Content multiLine{
            QStringLiteral("Row 1\nRow 2\nRow 3 should be truncated"),
            QStringLiteral("译文"),
            {},
        };
        const auto frame = DesktopLyrics::buildFrame(multiLine, metrics, 800.0, style);
        QVERIFY(frame.size.width() > 0 && frame.size.height() >= DesktopLyrics::LockButtonSize);
        QCOMPARE(frame.runs.size(), 3);
        QVERIFY(frame.runs.at(1).text.endsWith(QStringLiteral("…")));

        // 空帧锁按钮矩形为空，有效帧返回合法矩形。
        QVERIFY(DesktopLyrics::lockButtonRect(QSizeF(0, 0)).isEmpty());
        const auto lockRect = DesktopLyrics::lockButtonRect(frame.size);
        QVERIFY(!lockRect.isEmpty());
        QVERIFY(lockRect.right() <= frame.size.width());
    }

    RHINE_TEST(place_and_clamp_multi_screen, "多显示器负坐标锚点匹配、边界裁剪与拖拽屏幕选择") {
        const QRect leftMonitor(-1920, 0, 1920, 1080);
        const QRect mainMonitor(0, 0, 1920, 1080);
        const QVector<QRect> screens{leftMonitor, mainMonitor};
        const QVector<QRect> availables{QRect(-1920, 25, 1920, 1015), QRect(0, 25, 1920, 1015)};

        // 底部中心锚点位于左侧负坐标屏幕底边时应准确命中索引 0。
        QCOMPARE(DesktopLyrics::screenIndexForAnchor(QPoint(-960, 1080), screens), 0);
        QCOMPARE(DesktopLyrics::screenIndexForAnchor(QPoint(960, 1080), screens), 1);

        // 锚点定位与左上角反推互为一致，且越界坐标裁剪回可用区。
        const QSizeF size(400, 100);
        const QPoint topLeft = DesktopLyrics::placeAtAnchor(size, QPoint(-960, 900), availables.at(0));
        QCOMPARE(DesktopLyrics::anchorFromTopLeft(topLeft, size), QPoint(-960, 900));

        const QPoint clamped = DesktopLyrics::clampTopLeft(QPoint(-3000, -500), size, availables.at(0));
        QCOMPARE(clamped, availables.at(0).topLeft());

        // 拖拽目标屏幕优先使用鼠标指针所在屏。
        const QRect dragTarget = DesktopLyrics::targetBoundsForDrag(QPoint(-500, 500), QRect(100, 100, 400, 100),
                                                                    screens, availables);
        QCOMPARE(dragTarget, availables.at(0));

        // 位置序列化与反序列化边界。
        QCOMPARE(DesktopLyrics::formatPosition(QPoint(-120, 45)), QStringLiteral("-120,45"));
        QCOMPARE(DesktopLyrics::parsePosition(QStringLiteral("-120,45")), std::optional<QPoint>(QPoint(-120, 45)));
        QVERIFY(!DesktopLyrics::parsePosition(QStringLiteral("")).has_value());
        QVERIFY(!DesktopLyrics::parsePosition(QStringLiteral("abc,def")).has_value());
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(DesktopLyricsLayoutTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    DesktopLyricsLayoutTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "DesktopLyricsLayoutChecks.moc"
