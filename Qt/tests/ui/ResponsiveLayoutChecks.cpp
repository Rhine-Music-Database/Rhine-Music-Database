#include "../support/QtTestDiscovery.h"
#include "ResponsiveHudLayout.h"

#include <QCoreApplication>
#include <cmath>

class ResponsiveLayoutTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(resize_and_insets, "横竖屏断点切换、右侧系统安全区与极端窗口宽度边界") {
        ResponsiveHudLayout layout;

        // 桌面宽屏不进入紧凑移动布局。
        layout.resize(1920.0, 1920.0, 0.0);
        QVERIFY(!layout.compact());
        QCOMPARE(layout.sourceWidth(1920.0), 1920.0);

        // 手机竖屏（393x852）进入紧凑布局，设计宽为 393。
        const double phoneStage = 393.0 * 1080.0 / 852.0;
        layout.resize(phoneStage, 393.0, 0.0);
        QVERIFY(layout.compact());
        QCOMPARE(layout.sourceWidth(phoneStage), ResponsiveHudLayout::SourceWidth);
        QVERIFY(std::abs(layout.pageWidth() - 393.0) < 0.01);
        QVERIFY(layout.unit() > 0.0 && std::isfinite(layout.unit()));
        QVERIFY(!layout.searchArea().isEmpty());
        QVERIFY(!layout.settingsViewport().isEmpty());

        // 带右侧系统占用（如灵动岛/横屏分屏安全区）时，全幅设计宽度扩展，内容列不越界。
        layout.resize(phoneStage + 48.0, 441.0, 48.0);
        QVERIFY(layout.compact());
        QVERIFY(layout.pageWidth() > 393.0);
        QVERIFY(std::isfinite(layout.pageWidth()));
        QVERIFY(std::isfinite(layout.unit()));

        // 极端极窄或零尺寸输入不得产生 NaN / Inf。
        layout.resize(0.0, 0.0, 0.0);
        QVERIFY(std::isfinite(layout.unit()));
        QVERIFY(std::isfinite(layout.pageWidth()));
        layout.resize(10.0, 10.0, 50.0);
        QVERIFY(std::isfinite(layout.unit()));
        QVERIFY(std::isfinite(layout.pageWidth()));
    }

    RHINE_TEST(scroll_and_reduced_motion, "移动端列表窗口化、搜索滚动与减少动效指示器边界") {
        ResponsiveHudLayout layout;
        const double phoneStage = 393.0 * 1080.0 / 852.0;
        layout.resize(phoneStage, 393.0, 0.0);
        layout.prepare(QStringLiteral("search"), false, false, 0.0);

        // 空列表与非空列表的可见行窗口计算。
        const auto emptyWin = layout.resultWindow(0, true, false, false);
        QCOMPARE(emptyWin.first, 0);
        QVERIFY(emptyWin.second <= 0);

        const auto populatedWin = layout.resultWindow(200, true, false, false);
        QVERIFY(populatedWin.first >= 0);
        QVERIFY(populatedWin.second >= populatedWin.first);
        QVERIFY(populatedWin.second <= 200);

        // 搜索滚动偏移：负偏移裁剪到 0，reset 归零。
        layout.setSearchOffset(-100.0);
        QCOMPARE(layout.searchOffset(), 0.0);
        layout.resetSearchScroll();
        QCOMPARE(layout.searchOffset(), 0.0);

        // 减少动态效果开启时，标签指示器立即跳到目标值；关闭时按时间插值过渡。
        layout.setMotion(1.0, true);
        QCOMPARE(layout.tabIndicator(QStringLiteral("main"), 0.0), 0.0);
        layout.setMotion(1.05, true);
        QCOMPARE(layout.tabIndicator(QStringLiteral("main"), 2.0), 2.0);

        layout.setMotion(2.0, false);
        QCOMPARE(layout.tabIndicator(QStringLiteral("anim"), 0.0), 0.0);
        layout.setMotion(2.01, false);
        const double mid = layout.tabIndicator(QStringLiteral("anim"), 100.0);
        QVERIFY(mid >= 0.0 && mid <= 100.0);

        // 空闲状态下停止惯性与回顶均安全返回 false。
        QVERIFY(!layout.stopFlick());
        QVERIFY(!layout.scrollToTop());
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(ResponsiveLayoutTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    ResponsiveLayoutTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "ResponsiveLayoutChecks.moc"
