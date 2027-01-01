#include "WindowsFrames.h"
#include "WindowsProfile.h"
#include <QCloseEvent>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QTimer>
#include <QWindow>
#include <windows.h>
#include <shlwapi.h>
#include <wrl.h>
#include <WebView2.h>
#include <cstdlib>
#include <thread>

namespace {
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using namespace WindowsMusic;

// 进程退出会让播放服务统一结束所有在途请求。不要把 SDK 异常或网页内容写进日志。
void require(bool ok) {
    if (!ok) {
        std::_Exit(3);
    }
}

void check(HRESULT hr) {
    require(SUCCEEDED(hr));
}

QString takeString(LPWSTR text) {
    const auto result = QString::fromWCharArray(text);
    CoTaskMemFree(text);
    return result;
}

void send(const QJsonObject &frame, bool parts = false) {
    writeFrame(frame, parts, [](QByteArray bytes) {
        bytes.append('\n');
        DWORD written = 0;
        require(WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), bytes.constData(), DWORD(bytes.size()), &written,
                          nullptr) &&
                written == bytes.size());
    });
}

class Browser final : public QWindow {
  public:
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;
    std::function<void()> cancelled;

    void attach(ICoreWebView2Controller *value, bool login) {
        controller = value;
        check(controller->get_CoreWebView2(&web));
        ComPtr<ICoreWebView2Settings> settings;
        check(web->get_Settings(&settings));
        check(settings->put_AreDevToolsEnabled(FALSE));
        check(settings->put_AreDefaultContextMenusEnabled(FALSE));
        check(settings->put_AreHostObjectsAllowed(FALSE));
        check(settings->put_IsWebMessageEnabled(!login));
        check(controller->put_IsVisible(TRUE));
        fit();
    }

    void reveal() {
        show();
        raise();
        requestActivate();
        // Windows 可能拒绝后台进程抢焦点，仍允许用户点击窗口。
        controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    }

    void release() {
        hide();
        if (controller) {
            controller->Close();
            controller.Reset();
            web.Reset();
        }
    }

    void fit() {
        if (controller) {
            RECT area{};
            GetClientRect(reinterpret_cast<HWND>(winId()), &area);
            check(controller->put_Bounds(area));
        }
    }

    void resizeEvent(QResizeEvent *) override {
        fit();
    }

    void moveEvent(QMoveEvent *) override {
        if (controller) {
            controller->NotifyParentWindowPositionChanged();
        }
    }

    void closeEvent(QCloseEvent *event) override {
        event->ignore();
        cancelled();
    }
};

class Host final : public QObject {
  public:
    Host() {
        QFile page(QCoreApplication::applicationDirPath() + "/MusicKitJS/player.html");
        require(page.open(QIODevice::ReadOnly));
        html = page.readAll();
        require(!html.isEmpty() && html.size() < FrameLimit);
        main.cancelled = [this] { notify("cancel"); };
        popup.cancelled = [this] { closePopup(); };
    }

    ~Host() override {
        popup.release();
        main.release();
        environment.Reset();
        if (browser) {
            // 不阻塞退出。仍被浏览器占用或异常退出的匿名目录由下次启动回收。
            if (WaitForSingleObject(browser, 0) == WAIT_OBJECT_0) {
                storage.cleanup();
            }
            CloseHandle(browser);
        }
    }

    void accept(const QJsonObject &command) {
        require(command["v"] == 1);
        if (!initialized) {
            require(command["op"] == "init" && command["profile"].isString());
            initialized = true;
            setup(command["profile"].toString());
            return;
        }
        require(command["id"].toInteger() > 0 && command["args"].isArray() && command["op"].isString() &&
                waiting.size() + running.size() < 32);
        if (ready) {
            execute(command);
        } else {
            waiting.append(command);
        }
    }

  private:
    ComPtr<ICoreWebView2Environment> environment;
    Browser main;
    Browser popup;
    QByteArray html;
    Profile storage;
    HANDLE browser = nullptr;
    QList<QJsonObject> waiting;
    QHash<qint64, QString> running;
    bool initialized = false;
    bool opening = false;
    bool ready = false;
    bool popupOpened = false;
    qint64 login = 0;

    void setup(const QString &profile) {
        const auto local = QCoreApplication::arguments().contains("--isolated-test")
                               ? QDir::tempPath()
                               : QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        require(!local.isEmpty() && storage.open(local + "/RhineMusicDatabase/MusicKitJS", profile));
        const auto path = QDir::toNativeSeparators(storage.folder).toStdWString();
        auto created = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this](HRESULT hr, ICoreWebView2Environment *env) -> HRESULT {
                check(hr);
                environment = env;
                ComPtr<ICoreWebView2Environment7> paths;
                check(environment.As(&paths));
                LPWSTR actual = nullptr;
                check(paths->get_UserDataFolder(&actual));
                require(QFileInfo(takeString(actual)) == QFileInfo(storage.folder));
                create(main, [this] {
                    if (!storage.persistent()) {
                        UINT32 pid = 0;
                        check(main.web->get_BrowserProcessId(&pid));
                        browser = OpenProcess(SYNCHRONIZE, FALSE, pid);
                    }
                    bind();
                    preparePlayback();
                });
                return S_OK;
            });
        check(CreateCoreWebView2EnvironmentWithOptions(nullptr, path.c_str(), nullptr, created.Get()));
    }

    void create(Browser &window, std::function<void()> done) {
        const bool auth = &window == &popup;
        window.setTitle("Apple Music");
        window.setFlags(Qt::Window | Qt::WindowStaysOnTopHint);
        window.resize(auth ? QSize(620, 720) : QSize(440, 272));
        const auto handle = reinterpret_cast<HWND>(window.winId());
        auto created = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [&window, auth, done](HRESULT hr, ICoreWebView2Controller *controller) -> HRESULT {
                check(hr);
                window.attach(controller, auth);
                done();
                return S_OK;
            });
        check(environment->CreateCoreWebView2Controller(handle, created.Get()));
    }

    void preparePlayback() {
        // Qt 中的点击不会把用户手势传给隐藏的 WebView2。仅允许本地播放器来源自动起播。
        // 旧运行时或系统策略不支持时保留页面内点击确认。
        ComPtr<ICoreWebView2_13> view;
        ComPtr<ICoreWebView2Profile> profile;
        ComPtr<ICoreWebView2Profile4> permissions;
        const auto origin = QString::fromLatin1(Page).chopped(1).toStdWString();
        if (SUCCEEDED(main.web.As(&view)) && SUCCEEDED(view->get_Profile(&profile)) &&
            SUCCEEDED(profile.As(&permissions)) &&
            SUCCEEDED(permissions->SetPermissionState(
                COREWEBVIEW2_PERMISSION_KIND_AUTOPLAY, origin.c_str(), COREWEBVIEW2_PERMISSION_STATE_ALLOW,
                Callback<ICoreWebView2SetPermissionStateCompletedHandler>([this](HRESULT) -> HRESULT {
                    load();
                    return S_OK;
                }).Get()))) {
            return;
        }
        load();
    }

    void load() {
        ready = false;
        opening = true;
        check(main.web->Navigate(QString::fromLatin1(Page).toStdWString().c_str()));
    }

    void bind() {
        EventRegistrationToken token{};
        check(main.web->add_NavigationStarting(
            Callback<ICoreWebView2NavigationStartingEventHandler>(
                [this](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) -> HRESULT {
                    LPWSTR uri = nullptr;
                    check(args->get_Uri(&uri));
                    const bool allow = takeString(uri) == Page && opening;
                    if (allow) {
                        opening = false;
                    }
                    return args->put_Cancel(!allow);
                })
                .Get(),
            &token));
        // 在 WebView2 内直接响应回环地址，既不监听端口，也不允许从本机其他服务加载同源脚本。
        check(main.web->AddWebResourceRequestedFilter(L"http://127.0.0.1:18769/*",
                                                      COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL));
        check(main.web->add_WebResourceRequested(
            Callback<ICoreWebView2WebResourceRequestedEventHandler>(
                [this](ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *args) -> HRESULT {
                    ComPtr<ICoreWebView2WebResourceRequest> request;
                    check(args->get_Request(&request));
                    LPWSTR uri = nullptr;
                    check(request->get_Uri(&uri));
                    COREWEBVIEW2_WEB_RESOURCE_CONTEXT context{};
                    check(args->get_ResourceContext(&context));
                    const bool allowed =
                        takeString(uri) == Page && context == COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT;
                    ComPtr<IStream> stream;
                    if (allowed) {
                        stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE *>(html.constData()),
                                                        UINT(html.size())));
                        require(stream.Get() != nullptr);
                    }
                    ComPtr<ICoreWebView2WebResourceResponse> response;
                    check(environment->CreateWebResourceResponse(
                        stream.Get(), allowed ? 200 : 403, allowed ? L"OK" : L"Forbidden",
                        L"Content-Type: text/html; charset=utf-8\r\nCache-Control: "
                        L"no-store\r\nX-Content-Type-Options: nosniff",
                        &response));
                    return args->put_Response(response.Get());
                })
                .Get(),
            &token));
        check(main.web->add_WebMessageReceived(
            Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                [this](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) -> HRESULT {
                    LPWSTR source = nullptr;
                    check(args->get_Source(&source));
                    if (takeString(source) != Page) {
                        return S_OK;
                    }
                    LPWSTR json = nullptr;
                    check(args->get_WebMessageAsJson(&json));
                    const auto message = QJsonDocument::fromJson(takeString(json).toUtf8()).object();
                    if (message["v"] == 1) {
                        receive(message);
                    }
                    return S_OK;
                })
                .Get(),
            &token));
        check(main.web->add_NewWindowRequested(
            Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                [this](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) -> HRESULT {
                    openPopup(args);
                    return S_OK;
                })
                .Get(),
            &token));
        check(main.web->add_ProcessFailed(
            Callback<ICoreWebView2ProcessFailedEventHandler>([](ICoreWebView2 *,
                                                                ICoreWebView2ProcessFailedEventArgs *args)
                                                                 -> HRESULT {
                COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
                check(args->get_ProcessFailedKind(&kind));
                require(kind != COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED &&
                        kind != COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED);
                return S_OK;
            }).Get(),
            &token));
    }

    // 同一环境内创建授权窗口，保留 window.opener 和 SDK 的官方回调。登录页面不连接 IPC。
    void openPopup(ICoreWebView2NewWindowRequestedEventArgs *args) {
        LPWSTR uri = nullptr;
        check(args->get_Uri(&uri));
        const auto target = takeString(uri);
        if (!login || popupOpened || !loginUrl(target)) {
            check(args->put_Handled(TRUE));
            return;
        }
        popupOpened = true;
        ComPtr<ICoreWebView2Deferral> deferral;
        check(args->GetDeferral(&deferral));
        ComPtr<ICoreWebView2NewWindowRequestedEventArgs> pending = args;
        create(popup, [this, pending, deferral, id = login] {
            if (login != id) {
                check(pending->put_Handled(TRUE));
                check(deferral->Complete());
                popup.release();
                return;
            }
            EventRegistrationToken token{};
            check(popup.web->add_NavigationStarting(
                Callback<ICoreWebView2NavigationStartingEventHandler>(
                    [](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *navigation) -> HRESULT {
                        LPWSTR url = nullptr;
                        check(navigation->get_Uri(&url));
                        return navigation->put_Cancel(!loginUrl(takeString(url)));
                    })
                    .Get(),
                &token));
            check(popup.web->add_NewWindowRequested(
                Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                    [](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *request) -> HRESULT {
                        return request->put_Handled(TRUE);
                    })
                    .Get(),
                &token));
            check(popup.web->add_WindowCloseRequested(
                Callback<ICoreWebView2WindowCloseRequestedEventHandler>([this, id](ICoreWebView2 *,
                                                                                   IUnknown *) -> HRESULT {
                    QTimer::singleShot(0, this, [this, id] {
                        if (login == id) {
                            closePopup();
                        }
                    });
                    return S_OK;
                }).Get(),
                &token));
            check(pending->put_NewWindow(popup.web.Get()));
            check(pending->put_Handled(TRUE));
            check(deferral->Complete());
            popup.reveal();
        });
    }

    void closePopup() {
        popup.release();
        if (login) {
            notify("popupClosed");
        }
    }

    void post(const QJsonObject &data) {
        LPWSTR source = nullptr;
        check(main.web->get_Source(&source));
        require(takeString(source) == Page);
        const auto json = QJsonDocument(data).toJson(QJsonDocument::Compact);
        check(main.web->PostWebMessageAsJson(QString::fromUtf8(json).toStdWString().c_str()));
    }

    void notify(const QString &event) {
        post({{"v", 1}, {"event", event}});
    }

    void execute(QJsonObject command) {
        const auto id = command["id"].toInteger();
        const auto operation = command["op"].toString();
        require(!running.contains(id));
        if (operation == "loginBegin") {
            if (login) {
                send({{"v", 1}, {"id", id}, {"error", "CANCELLED"}});
                return;
            }
            login = id;
            popupOpened = false;
        }
        command["restore"] = storage.persistent() && operation != "loginBegin";
        running.insert(id, operation);
        post(command);
    }

    void finish(const QJsonObject &message) {
        const auto id = message["id"].toInteger();
        if (!running.contains(id)) {
            return;
        }
        const auto op = running.take(id);
        const auto reply = response(id, op, message["result"].toObject());
        if (id == login) {
            login = 0;
            closePopup();
        }
        if (op == "logout") {
            ComPtr<ICoreWebView2_13> view;
            ComPtr<ICoreWebView2Profile> profile;
            ComPtr<ICoreWebView2Profile2> data;
            check(main.web.As(&view));
            check(view->get_Profile(&profile));
            check(profile.As(&data));
            check(data->ClearBrowsingDataAll(
                Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>([reply](HRESULT hr) -> HRESULT {
                    check(hr);
                    send(reply);
                    return S_OK;
                }).Get()));
            return;
        }
        send(reply, op == "detail" || op == "discover");
    }

    void receive(const QJsonObject &message) {
        const auto event = message["event"].toString();
        if (event == "ready" && !ready && !opening) {
            ready = true;
            const auto queued = std::exchange(waiting, {});
            for (const auto &command : queued) {
                execute(command);
            }
            return;
        }
        if (!ready) {
            return;
        }
        const bool idle = running.isEmpty() && !login;
        if (event == "reply") {
            finish(message);
        } else if (event == "show" && !login) {
            main.reveal();
        } else if (event == "hide") {
            main.hide();
        } else if (event == "fatal") {
            std::_Exit(playbackExit(message["error"]));
        } else if (event == "revoked") {
            send({{"v", 1}, {"event", "revoked"}});
        } else if (event == "renew") {
            if (!idle) {
                notify("renewDeferred");
                return;
            }
            load();
            if (message["generation"].isDouble()) {
                send({{"v", 1}, {"event", "renewPaused"}, {"generation", message["generation"]}});
            }
        } else if (event == "state" && message["state"].isObject() && message["generation"].isDouble() &&
                   message["seq"].isDouble()) {
            const auto state = playbackState(message["state"].toObject());
            if (idle && message["renew"].toBool() && state["ended"].toBool()) {
                load();
            }
            send({{"v", 1},
                  {"event", "state"},
                  {"generation", message["generation"]},
                  {"seq", message["seq"]},
                  {"state", state}});
        }
    }
};

// GUI 线程只接收完整的 JSON 命令。父进程关闭管道时立即释放两个控制器。
void readCommands(Host *host) {
    QByteArray pending;
    char chunk[16384];
    DWORD n = 0;
    while (ReadFile(GetStdHandle(STD_INPUT_HANDLE), chunk, sizeof(chunk), &n, nullptr) && n) {
        pending.append(chunk, n);
        while (true) {
            auto end = pending.indexOf('\n');
            if (end < 0) {
                require(pending.size() <= FrameLimit);
                break;
            }
            require(end <= FrameLimit);
            const auto command = QJsonDocument::fromJson(pending.left(end)).object();
            pending.remove(0, end + 1);
            if (command["v"] == 1 && command["op"] == "shutdown") {
                QMetaObject::invokeMethod(host, [] { QCoreApplication::exit(0); }, Qt::QueuedConnection);
                return;
            }
            QMetaObject::invokeMethod(host, [host, command] { host->accept(command); }, Qt::QueuedConnection);
        }
    }
    QMetaObject::invokeMethod(host, [] { QCoreApplication::exit(0); }, Qt::QueuedConnection);
}
}

int main(int argc, char **argv) {
    // 禁止继承的 WebView2 环境覆盖账号目录。组策略覆盖由创建后的实际路径校验兜底。
    qunsetenv("WEBVIEW2_USER_DATA_FOLDER");
    check(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    int result = 0;
    {
        QGuiApplication app(argc, argv);
        app.setQuitOnLastWindowClosed(false);
        Host host;
        std::thread reader(readCommands, &host);
        result = app.exec();
        CancelSynchronousIo(reader.native_handle());
        reader.join();
    }
    CoUninitialize();
    return result;
}
