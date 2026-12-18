#include "InputFocusCheck.h"

#include "Engine.h"

#include <QCoreApplication>
#include <cstdio>
#include <QKeyEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>

namespace {

int failures = 0;

void expect(bool ok, const char *what)
{
    if (ok) {
        std::fprintf(stderr, "PASS %s\n", what);
    } else {
        ++failures;
        std::fprintf(stderr, "FAIL %s\n", what);
    }
}

void sendKey(QQuickWindow *window, int key, const QString &text)
{
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, text);
    QCoreApplication::sendEvent(window, &press);
    QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, text);
    QCoreApplication::sendEvent(window, &release);
}

void sendSpace(QQuickWindow *window)
{
    sendKey(window, Qt::Key_Space, QStringLiteral(" "));
}

void sendEscape(QQuickWindow *window)
{
    sendKey(window, Qt::Key_Escape, QString());
}

QString modalOf(Engine &engine)
{
    return engine.state().value(QStringLiteral("modal")).toString();
}

}

int runInputFocusCheck(Engine &engine, QQuickWindow *window)
{
    if (!window) {
        std::fprintf(stderr, "input focus check: no window\n");
        return 1;
    }
    window->resize(393, 852);
    window->show();
    window->requestActivate();

    auto *search = window->findChild<QQuickItem *>(QStringLiteral("musicSearchInput"));
    auto *account = window->findChild<QQuickItem *>(QStringLiteral("accountField"));
    auto *inputLayer = window->findChild<QQuickItem *>(QStringLiteral("inputLayer"));
    if (!search || !account || !inputLayer) {
        std::fprintf(stderr, "input focus check: QML items missing\n");
        return 1;
    }

    QTimer::singleShot(1500, window, [&engine, window, search, account, inputLayer] {
        // A. 搜索页：键盘 Esc 关页（不走鼠标点底栏，那条路径自己会 forceActiveFocus）。
        engine.action(QStringLiteral("search"));
        QTimer::singleShot(500, window, [&engine, window, search, account, inputLayer] {
            expect(modalOf(engine) == QStringLiteral("search"), "search page opens");
            search->forceActiveFocus(Qt::MouseFocusReason);
            QTimer::singleShot(200, window, [&engine, window, search, account, inputLayer] {
                expect(window->activeFocusItem() == search, "search field owns focus");
                const int typedBefore = engine.keyEventCount();
                sendSpace(window);
                expect(engine.keyEventCount() == typedBefore, "Space stays in search field while editing");

                sendEscape(window);
                QTimer::singleShot(500, window, [&engine, window, search, account, inputLayer] {
                    expect(modalOf(engine).isEmpty(), "Escape closes search page");
                    expect(window->activeFocusItem() != search,
                           "hidden search field released focus after Escape");
                    expect(window->activeFocusItem() == inputLayer, "focus returns to inputLayer after Escape");
                    const int before = engine.keyEventCount();
                    sendSpace(window);
                    expect(engine.keyEventCount() == before + 1, "Space reaches Engine after Escape");

                    // B. 表单弹窗：正常路径在本地 provider 下被屏蔽，只有测试动作能打开。
                    engine.action(QStringLiteral("test:open-form"));
                    expect(modalOf(engine).isEmpty(), "test:open-form is inert before test actions are enabled");
                    engine.enableTestActions();
                    engine.action(QStringLiteral("test:open-form"));
                    QTimer::singleShot(500, window, [&engine, window, account, inputLayer] {
                        expect(modalOf(engine) == QStringLiteral("playlist-form"),
                               "test action opens playlist-form");
                        account->forceActiveFocus(Qt::MouseFocusReason);
                        QTimer::singleShot(200, window, [&engine, window, account, inputLayer] {
                            expect(window->activeFocusItem() == account, "form field owns focus");
                            sendEscape(window);
                            QTimer::singleShot(500, window, [&engine, window, account, inputLayer] {
                                expect(modalOf(engine).isEmpty(), "Escape closes playlist-form");
                                expect(window->activeFocusItem() != account,
                                       "hidden form field released focus after Escape");
                                expect(window->activeFocusItem() == inputLayer,
                                       "focus returns to inputLayer after form Escape");
                                const int before = engine.keyEventCount();
                                sendSpace(window);
                                expect(engine.keyEventCount() == before + 1,
                                       "Space reaches Engine after form Escape");
                                std::fprintf(stderr, "INPUT_FOCUS_CHECK %s\n", failures == 0 ? "PASSED" : "FAILED");
                                QCoreApplication::exit(failures == 0 ? 0 : 1);
                            });
                        });
                    });
                });
            });
        });
    });
    return QCoreApplication::exec();
}

