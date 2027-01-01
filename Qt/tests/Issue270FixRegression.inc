// Independent runtime acceptance tests for PR270 fix contract R270-02..09.
// Included from NativeHostChecks.cpp inside the anonymous namespace; no product code is modified.

static void issue270FixPump(int milliseconds) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < milliseconds) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(2);
    }
}

static bool issue270FixExpect(bool condition, const QString &message, bool &ok) {
    if (condition) {
        qInfo().noquote() << "PASS: issue270-fix" << message;
    } else {
        qCritical().noquote() << "FAIL: issue270-fix" << message;
        ok = false;
    }
    return condition;
}

static QString issue270FixMiB(qint64 bytes) {
    return QString::number(double(bytes) / 1048576.0, 'f', 2) + QStringLiteral(" MiB (" ) + QString::number(bytes) + QStringLiteral(" B)");
}

static QJsonArray issue270FixPreviousManifests() {
    QJsonArray previous;
    auto &registry = ProviderRegistry::instance();
    for (const auto &id : registry.ids()) {
        const auto manifest = registry.manifest(id);
        if (!manifest.isEmpty()) {
            previous.append(QJsonObject{{"manifest", manifest}});
        }
    }
    return previous;
}

static void issue270FixInstallProvider(const QString &root, const QJsonArray &previous, const QString &provider,
                                       bool mv, bool like) {
    auto manifests = previous;
    QJsonObject capabilities{{"mv", mv}, {"mutations", QJsonObject{{"likeSong", like}}}};
    QJsonObject operations{{"mv", mv}, {"mvVersions", mv}, {"like", like}};
    manifests.append(QJsonObject{{"manifest", QJsonObject{
        {"id", provider},
        {"display", QJsonObject{{"name", "Issue270 fix fixture"}}},
        {"capabilities", capabilities},
        {"operations", operations}}}});
    ProviderRegistry::instance().load(root, manifests);
}

static QJsonObject issue270FixTrack(const QString &provider, const QString &id, const QString &title) {
    return QJsonObject{{QStringLiteral("kind"), QStringLiteral("song")},
                       {QStringLiteral("provider"), provider},
                       {QStringLiteral("id"), id},
                       {QStringLiteral("key"), id},
                       {QStringLiteral("title"), title},
                       {QStringLiteral("artist"), QStringLiteral("Fixture Artist")}};
}

static QJsonObject issue270FixPlaybackState(double position, bool playing) {
    return QJsonObject{{QStringLiteral("requested"), true},
                       {QStringLiteral("playing"), playing},
                       {QStringLiteral("position"), position},
                       {QStringLiteral("duration"), 227900.0},
                       {QStringLiteral("seekable"), true}};
}

template <typename Tag, typename Tag::type Member>
struct Issue270FixRob {
    friend typename Tag::type issue270FixGet(Tag) { return Member; }
};
struct Issue270FixArchiveTimerTag {
    using type = QTimer Engine::*;
    friend type issue270FixGet(Issue270FixArchiveTimerTag);
};
template struct Issue270FixRob<Issue270FixArchiveTimerTag, &Engine::m_archiveSpineTimer>;
struct Issue270FixMvTimerTag {
    using type = QTimer MvController::*;
    friend type issue270FixGet(Issue270FixMvTimerTag);
};
template struct Issue270FixRob<Issue270FixMvTimerTag, &MvController::m_timer>;
struct Issue270FixMvVideoTag {
    using type = QMediaPlayer MvController::*;
    friend type issue270FixGet(Issue270FixMvVideoTag);
};
template struct Issue270FixRob<Issue270FixMvVideoTag, &MvController::m_video>;
struct Issue270FixMvRecoveryTimerTag {
    using type = QTimer MvController::*;
    friend type issue270FixGet(Issue270FixMvRecoveryTimerTag);
};
template struct Issue270FixRob<Issue270FixMvRecoveryTimerTag, &MvController::m_recoveryTimer>;
struct Issue270FixMvWatchdogTag {
    using type = QTimer MvController::*;
    friend type issue270FixGet(Issue270FixMvWatchdogTag);
};
template struct Issue270FixRob<Issue270FixMvWatchdogTag, &MvController::m_videoWatchdog>;
struct Issue270FixMvDesktopTimerTag {
    using type = QTimer MvController::*;
    friend type issue270FixGet(Issue270FixMvDesktopTimerTag);
};
template struct Issue270FixRob<Issue270FixMvDesktopTimerTag, &MvController::m_desktopTimer>;
struct Issue270FixMvControlsTimerTag {
    using type = QTimer MvController::*;
    friend type issue270FixGet(Issue270FixMvControlsTimerTag);
};
template struct Issue270FixRob<Issue270FixMvControlsTimerTag, &MvController::m_controlsTimer>;
struct Issue270FixMvWallpaperAttachedTag {
    using type = bool MvController::*;
    friend type issue270FixGet(Issue270FixMvWallpaperAttachedTag);
};
template struct Issue270FixRob<Issue270FixMvWallpaperAttachedTag, &MvController::m_wallpaperAttached>;
struct Issue270FixMvErrorTag {
    using type = bool MvController::*;
    friend type issue270FixGet(Issue270FixMvErrorTag);
};
template struct Issue270FixRob<Issue270FixMvErrorTag, &MvController::m_error>;
struct Issue270FixMvUpdateWatchdogTag {
    using type = void (MvController::*)();
    friend type issue270FixGet(Issue270FixMvUpdateWatchdogTag);
};
template struct Issue270FixRob<Issue270FixMvUpdateWatchdogTag, &MvController::updateVideoWatchdog>;
struct Issue270FixMvHandleFailureTag {
    using type = void (MvController::*)(const QString &, bool, int);
    friend type issue270FixGet(Issue270FixMvHandleFailureTag);
};
template struct Issue270FixRob<Issue270FixMvHandleFailureTag, &MvController::handleVideoFailure>;
struct Issue270FixMvRefreshTag {
    using type = void (MvController::*)(bool, bool);
    friend type issue270FixGet(Issue270FixMvRefreshTag);
};
template struct Issue270FixRob<Issue270FixMvRefreshTag, &MvController::refresh>;
struct Issue270FixMvSelectVideoTag {
    using type = void (MvController::*)(QJsonObject, bool);
    friend type issue270FixGet(Issue270FixMvSelectVideoTag);
};
template struct Issue270FixRob<Issue270FixMvSelectVideoTag, &MvController::selectVideo>;
struct Issue270FixMvResolveVideoTag {
    using type = void (MvController::*)(bool);
    friend type issue270FixGet(Issue270FixMvResolveVideoTag);
};
template struct Issue270FixRob<Issue270FixMvResolveVideoTag, &MvController::resolveVideo>;
struct Issue270FixMvClearSourceTag {
    using type = void (MvController::*)();
    friend type issue270FixGet(Issue270FixMvClearSourceTag);
};
template struct Issue270FixRob<Issue270FixMvClearSourceTag, &MvController::clearVideoSource>;
struct Issue270FixMvSyncTag {
    using type = void (MvController::*)();
    friend type issue270FixGet(Issue270FixMvSyncTag);
};
template struct Issue270FixRob<Issue270FixMvSyncTag, &MvController::sync>;
struct Issue270FixMiniTrackKeyTag {
    using type = QString DesktopMiniPlayer::*;
    friend type issue270FixGet(Issue270FixMiniTrackKeyTag);
};
template struct Issue270FixRob<Issue270FixMiniTrackKeyTag, &DesktopMiniPlayer::m_trackKey>;
struct Issue270FixMiniLikeTrackKeyTag {
    using type = QString DesktopMiniPlayer::*;
    friend type issue270FixGet(Issue270FixMiniLikeTrackKeyTag);
};
template struct Issue270FixRob<Issue270FixMiniLikeTrackKeyTag, &DesktopMiniPlayer::m_likeTrackKey>;
struct Issue270FixMiniLikeInFlightTag {
    using type = bool DesktopMiniPlayer::*;
    friend type issue270FixGet(Issue270FixMiniLikeInFlightTag);
};
template struct Issue270FixRob<Issue270FixMiniLikeInFlightTag, &DesktopMiniPlayer::m_likeInFlight>;
struct Issue270FixMiniFeedbackTag {
    using type = QString DesktopMiniPlayer::*;
    friend type issue270FixGet(Issue270FixMiniFeedbackTag);
};
template struct Issue270FixRob<Issue270FixMiniFeedbackTag, &DesktopMiniPlayer::m_feedback>;
struct Issue270FixMiniStatusTag {
    using type = QString DesktopMiniPlayer::*;
    friend type issue270FixGet(Issue270FixMiniStatusTag);
};
template struct Issue270FixRob<Issue270FixMiniStatusTag, &DesktopMiniPlayer::m_status>;

class Issue270FixUpdateCounter : public QObject {
public:
    int updateRequests = 0;
    int paints = 0;
protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::UpdateRequest) ++updateRequests;
        else if (event->type() == QEvent::Paint) ++paints;
        return QObject::eventFilter(watched, event);
    }
};

static void issue270FixHookDismissSignals(Engine &engine, DesktopMiniPlayer &mini) {
    const QMetaObject *mo = engine.metaObject();
    for (int i = mo->methodOffset(); i < mo->methodCount(); ++i) {
        const QMetaMethod method = mo->method(i);
        if (method.methodType() != QMetaMethod::Signal) continue;
        const QByteArray signature = method.methodSignature();
        if (signature == "miniPlayerRequested()" || method.parameterCount() != 0) continue;
        const QByteArray lower = signature.toLower();
        const bool interesting = lower.contains("mini") || lower.contains("restore") || lower.contains("leave") ||
                                  lower.contains("dismiss") || lower.contains("exit") || lower.contains("deactivate");
        if (!interesting) continue;
        const QByteArray signal = QByteArray("2") + signature;
        if (QObject::connect(&engine, signal.constData(), &mini, SLOT(leaveMini()))) {
            qInfo().noquote() << "issue270-fix wired dynamic engine dismiss signal" << signature << "-> DesktopMiniPlayer::leaveMini";
        }
    }
}

// R270-02: MvController must pause while the mini player is active, ignore late replies,
// stop launching resolves, and resume after leaving. Uses the real DesktopMiniPlayer activeChanged wiring.
static bool checkIssue270FixMvMini(const QString &root) {
    bool ok = true;
    const QString provider = QStringLiteral("issue270-fix-mv");
    Engine engine(root, true);
    // Engine construction reloads the registry and queues initial library callbacks; drain first.
    issue270FixPump(120);
    const QJsonArray previous = issue270FixPreviousManifests();
    const auto restoreRegistry = qScopeGuard([&] { ProviderRegistry::instance().load(root, previous); });
    issue270FixInstallProvider(root, previous, provider, true, false);
    auto &music = engine.app->music;
    auto &player = music.player;
    music.provider = music.api.provider = provider;
    music.status.clear();
    qInfo().noquote() << "issue270-fix mv fixture: registryContains=" << ProviderRegistry::instance().contains(provider)
                      << "descriptorMv=" << ProviderRegistry::instance().descriptor(provider).value(QStringLiteral("capabilities")).toObject().value(QStringLiteral("mv")).toBool();

    // Serve a tiny real WAV over loopback HTTP so QMediaPlayer can leave StoppedState;
    // playbackStateChanged then gives a direct runtime count of play() transitions.
    const QByteArray mediaPayload = issue269Wave(QByteArrayLiteral("MV Fixture"), QByteArrayLiteral("Fixture Artist"));
    QTcpServer mediaServer;
    const bool mediaListening = mediaServer.listen(QHostAddress::LocalHost, 0);
    if (mediaListening) {
        QObject::connect(&mediaServer, &QTcpServer::newConnection, &engine, [&mediaServer, &mediaPayload] {
            while (QTcpSocket *socket = mediaServer.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, &mediaPayload] {
                    if (socket->property("issue270Responded").toBool()) return;
                    const QByteArray buffered = socket->property("issue270Request").toByteArray() + socket->readAll();
                    socket->setProperty("issue270Request", buffered);
                    if (!buffered.contains("\r\n\r\n")) return;
                    socket->setProperty("issue270Responded", true);
                    const QByteArray header =
                        "HTTP/1.1 200 OK\r\n"
                        "Content-Type: audio/wav\r\n"
                        "Accept-Ranges: bytes\r\n"
                        "Content-Length: " + QByteArray::number(mediaPayload.size()) + "\r\n"
                        "Connection: close\r\n\r\n";
                    socket->write(header + mediaPayload);
                    socket->disconnectFromHost();
                });
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }
    const QString stallUrl = mediaListening
        ? QStringLiteral("http://127.0.0.1:%1/issue270-fix.wav").arg(mediaServer.serverPort())
        : QStringLiteral("http://127.0.0.1:9/issue270-fix.wav");
    qInfo().noquote() << "issue270-fix mv fixture: mediaServer=" << mediaListening << "bytes=" << mediaPayload.size() << "url=" << stallUrl;

    const QJsonObject track1 = issue270FixTrack(provider, QStringLiteral("mv-track-1"), QStringLiteral("MV Track One"));
    const QJsonObject track2 = issue270FixTrack(provider, QStringLiteral("mv-track-2"), QStringLiteral("MV Track Two"));
    const QJsonObject track3 = issue270FixTrack(provider, QStringLiteral("mv-track-3"), QStringLiteral("MV Track Three"));
    player.queue.replace(QJsonArray{track1}, track1);
    player.current = track1;
    player.loading = false;
    player.failed = false;
    player.state = issue270FixPlaybackState(12000.0, true);
    emit player.changed();

    int resolveCalls = 0;
    int versionCalls = 0;
    QList<QJsonObject> resolveRequests;
    QList<MusicApi::Reply> pending;
    const auto resolve = [&](const QJsonObject &request, MusicApi::Reply reply) {
        ++resolveCalls;
        resolveRequests.append(request);
        pending.append(std::move(reply));
    };
    const auto versions = [&](const QJsonObject &, MusicApi::Reply reply) {
        ++versionCalls;
        MusicReply result;
        result.value = QJsonObject{{"versions", QJsonArray{}}};
        reply(result);
    };
    MvController mv(&engine.host, &music.player, nullptr, resolve, versions);
    QTimer &mvTimer = mv.*issue270FixGet(Issue270FixMvTimerTag{});
    int timerTimeouts = 0;
    QObject::connect(&mvTimer, &QTimer::timeout, &engine, [&timerTimeouts] { ++timerTimeouts; });
    QMediaPlayer &video = mv.*issue270FixGet(Issue270FixMvVideoTag{});
    int videoSourceChanges = 0;
    int videoPlaybackChanges = 0;
    QObject::connect(&video, &QMediaPlayer::sourceChanged, &engine, [&videoSourceChanges](const QUrl &) { ++videoSourceChanges; });
    QObject::connect(&video, &QMediaPlayer::playbackStateChanged, &engine, [&videoPlaybackChanges](QMediaPlayer::PlaybackState) { ++videoPlaybackChanges; });
    int clockCalls = 0;
    MvController::RehearsalClock rehearsal;
    rehearsal.position = [] { return 0.0; };
    rehearsal.playing = [&clockCalls] { ++clockCalls; return false; };
    mv.setRehearsalClock(rehearsal);

    const QJsonObject mvReplyObject{{QStringLiteral("id"), QStringLiteral("mv-fixture-1")},
                                    {QStringLiteral("title"), QStringLiteral("MV Fixture")},
                                    {QStringLiteral("url"), stallUrl}};
    const auto finishPending = [&](const QJsonObject &payload) {
        if (pending.isEmpty()) return false;
        const MusicApi::Reply reply = pending.takeFirst();
        MusicReply result;
        result.value = payload;
        reply(result);
        return true;
    };

    mv.setEnabled(true);
    issue270FixExpect(resolveCalls == 1 && versionCalls == 1,
                      QStringLiteral("启用后立即解析当前曲目：resolve=%1 versions=%2").arg(resolveCalls).arg(versionCalls), ok);
    issue270FixExpect(finishPending(mvReplyObject), QStringLiteral("首个 MV 解析回调已投递"), ok);
    issue270FixPump(60);
    issue270FixExpect(!mv.source().isEmpty() && mvTimer.isActive(),
                      QStringLiteral("非 Mini 基础状态：source=%1 timerActive=%2")
                          .arg(mv.source().toString(), mvTimer.isActive() ? QStringLiteral("true") : QStringLiteral("false")), ok);
    const bool reachedPlaying = waitFor([&] { return video.playbackState() == QMediaPlayer::PlayingState; }, 1200);
    qInfo().noquote() << "issue270-fix mv media readiness: reachedPlaying=" << reachedPlaying
                      << "state=" << int(video.playbackState()) << "videoPlaybackChanges=" << videoPlaybackChanges;
    clockCalls = 0;
    timerTimeouts = 0;
    issue270FixPump(620);
    qInfo().noquote() << "issue270-fix mv non-mini baseline tick: timerTimeouts=" << timerTimeouts << "clockCalls=" << clockCalls
                      << "videoSource=" << video.source().toString() << "videoState=" << int(video.playbackState())
                      << "videoSourceChanges=" << videoSourceChanges << "videoPlaybackChanges=" << videoPlaybackChanges;
    issue270FixExpect(timerTimeouts >= 2 && clockCalls >= 2,
                      QStringLiteral("非 Mini 时 250ms timer 确实触发：timeouts=%1 clock=%2").arg(timerTimeouts).arg(clockCalls), ok);

    // A resolve already in flight when mini is entered must be ignored when its reply lands.
    player.current = track2;
    emit player.changed();
    issue270FixExpect(resolveCalls == 2 && pending.size() == 1 && mv.source().isEmpty(),
                      QStringLiteral("切到第二首后进入 Mini 前留下一个待完成 resolve：resolve=%1 pending=%2").arg(resolveCalls).arg(pending.size()), ok);

    QWindow mainWindow;
    mainWindow.resize(800, 600);
    mainWindow.show();
    issue270FixPump(40);
    DesktopMiniPlayer mini(&mainWindow, &engine);
    mini.setAttribute(Qt::WA_DontShowOnScreen, true);
    QObject::connect(&mini, &DesktopMiniPlayer::activeChanged, &engine, [&mv](bool active) { mv.setMiniPlayerActive(active); });
    issue270FixExpect(mini.enterMini(), QStringLiteral("Mini 进入成功"), ok);
    issue270FixPump(40);
    issue270FixExpect(mini.isActive() && engine.performance().value("miniPlayerActive").toBool() &&
                          !engine.performance().value("visible").toBool(),
                      QStringLiteral("进入 Mini 后 engine visible=false miniPlayerActive=true"), ok);

    clockCalls = 0;
    timerTimeouts = 0;
    videoSourceChanges = 0;
    videoPlaybackChanges = 0;
    const bool lateDelivered = finishPending(mvReplyObject);
    issue270FixPump(760);
    qInfo().noquote() << "issue270-fix mv late-callback in mini: delivered=" << lateDelivered
                      << "sourceEmpty=" << mv.source().isEmpty()
                      << "timerActive=" << mvTimer.isActive()
                      << "timerTimeouts=" << timerTimeouts << "clockCalls=" << clockCalls
                      << "videoSourceChanged=" << videoSourceChanges << "videoPlaybackStateChanged=" << videoPlaybackChanges
                      << "videoPlaybackState=" << int(video.playbackState());
    issue270FixExpect(lateDelivered && mv.source().isEmpty() && !mvTimer.isActive() && timerTimeouts == 0 && clockCalls == 0
                          && videoSourceChanges == 0 && videoPlaybackChanges == 0,
                      QStringLiteral("Mini 期間已投递的 MVP callback 被忽略且 timer/sync/播放不啟動：sourceEmpty=%1 timerActive=%2 timeouts=%3 clock=%4 videoSourceChanges=%5 videoPlaybackChanges=%6")
                          .arg(mv.source().isEmpty()).arg(mvTimer.isActive()).arg(timerTimeouts).arg(clockCalls)
                          .arg(videoSourceChanges).arg(videoPlaybackChanges), ok);

    const int resolveBeforeMiniSwitch = resolveCalls;
    timerTimeouts = 0;
    clockCalls = 0;
    videoSourceChanges = 0;
    videoPlaybackChanges = 0;
    player.current = track3;
    emit player.changed();
    issue270FixPump(780);
    qInfo().noquote() << "issue270-fix mv switch while mini: resolveDelta=" << (resolveCalls - resolveBeforeMiniSwitch)
                      << "pending=" << pending.size() << "timerActive=" << mvTimer.isActive()
                      << "timeouts=" << timerTimeouts << "clockCalls=" << clockCalls
                      << "videoSourceChanged=" << videoSourceChanges << "videoPlaybackStateChanged=" << videoPlaybackChanges;
    issue270FixExpect(resolveCalls == resolveBeforeMiniSwitch && timerTimeouts == 0 && clockCalls == 0
                          && videoSourceChanges == 0 && videoPlaybackChanges == 0,
                      QStringLiteral("Mini 期間切歌不新增 resolve/timer/播放：resolveDelta=%1 timeouts=%2 clock=%3 videoSourceChanges=%4 videoPlaybackChanges=%5")
                          .arg(resolveCalls - resolveBeforeMiniSwitch).arg(timerTimeouts).arg(clockCalls)
                          .arg(videoSourceChanges).arg(videoPlaybackChanges), ok);

    mini.leaveMini();
    issue270FixPump(60);
    emit player.changed();
    issue270FixPump(30);
    for (int i = 0; i < 4 && !pending.isEmpty(); ++i) {
        finishPending(mvReplyObject);
        issue270FixPump(50);
    }
    issue270FixExpect(!mv.source().isEmpty() && mvTimer.isActive(),
                      QStringLiteral("離開 Mini 後恢復：sourceEmpty=%1 timerActive=%2 pending=%3")
                          .arg(mv.source().isEmpty()).arg(mvTimer.isActive()).arg(pending.size()), ok);
    timerTimeouts = 0;
    clockCalls = 0;
    issue270FixPump(620);
    issue270FixExpect(timerTimeouts >= 2 && clockCalls >= 2,
                      QStringLiteral("離開 Mini 後 250ms timer 恢復觸發：timeouts=%1 clock=%2").arg(timerTimeouts).arg(clockCalls), ok);

    // With a completed source, entering mini must stop an already-running timer.
    issue270FixExpect(!mini.isActive() && mini.enterMini(), QStringLiteral("第二次進入 Mini 成功"), ok);
    issue270FixPump(30);
    const bool timerActiveAfterEnter = mvTimer.isActive();
    timerTimeouts = 0;
    clockCalls = 0;
    videoSourceChanges = 0;
    videoPlaybackChanges = 0;
    issue270FixPump(780);
    qInfo().noquote() << "issue270-fix mv established-source mini tick: timerActiveImmediately=" << timerActiveAfterEnter
                      << "timerActiveAfter=" << mvTimer.isActive() << "timeouts=" << timerTimeouts << "clockCalls=" << clockCalls
                      << "videoSourceChanged=" << videoSourceChanges << "videoPlaybackStateChanged=" << videoPlaybackChanges
                      << "videoPlaybackState=" << int(video.playbackState());
    issue270FixExpect(!timerActiveAfterEnter && !mvTimer.isActive() && timerTimeouts == 0 && clockCalls == 0
                          && videoSourceChanges == 0 && videoPlaybackChanges == 0,
                      QStringLiteral("已有播放源時進入 Mini 立即停錶且不觸發播放：activeImmediate=%1 activeAfter=%2 timeouts=%3 clock=%4 videoSourceChanges=%5 videoPlaybackChanges=%6")
                          .arg(timerActiveAfterEnter).arg(mvTimer.isActive()).arg(timerTimeouts).arg(clockCalls)
                          .arg(videoSourceChanges).arg(videoPlaybackChanges), ok);

    mini.leaveMini();
    issue270FixPump(60);
    emit player.changed();
    issue270FixPump(30);
    for (int i = 0; i < 4 && !pending.isEmpty(); ++i) {
        finishPending(mvReplyObject);
        issue270FixPump(50);
    }
    timerTimeouts = 0;
    clockCalls = 0;
    issue270FixPump(520);
    qInfo().noquote() << "issue270-fix mv final leave recovery: sourceEmpty=" << mv.source().isEmpty()
                      << "timerActive=" << mvTimer.isActive() << "timeouts=" << timerTimeouts << "clockCalls=" << clockCalls;
    issue270FixExpect(!mv.source().isEmpty() && mvTimer.isActive() && timerTimeouts >= 1,
                      QStringLiteral("最終離開 Mini 恢復播放源與定時器"), ok);
    if (mini.isActive()) mini.leaveMini();
    mv.setEnabled(false);
    qInfo().noquote() << "issue270-fix mv summary: resolveCalls=" << resolveCalls << "versionCalls=" << versionCalls;
    return ok;
}

// R270-03: tray restore, tray mini action, and the window shortcut must all be mini-aware.
static bool checkIssue270FixTrayShortcut(const QString &root) {
    bool ok = true;
    const bool originalQuit = QGuiApplication::quitOnLastWindowClosed();
    Engine engine(root, true);
    QWindow mainWindow;
    mainWindow.resize(800, 600);
    mainWindow.show();
    issue270FixPump(60);
    engine.setWindow(&mainWindow);
    issue270FixPump(30);
    DesktopMiniPlayer mini(&mainWindow, &engine);
    mini.setAttribute(Qt::WA_DontShowOnScreen, true);
    DesktopTray tray(&mainWindow, &engine);
    QObject::connect(&engine, &Engine::miniPlayerRequested, &mini, [&mini] { mini.enterMini(); });
    issue270FixHookDismissSignals(engine, mini);

    auto *icon = tray.findChild<QSystemTrayIcon *>(QStringLiteral("desktopTrayIcon"));
    QAction *trayMini = tray.findChild<QAction *>(QStringLiteral("trayMiniPlayerAction"));
    issue270FixExpect(icon != nullptr && trayMini != nullptr,
                      QStringLiteral("托盤物件就緒：icon=%1 trayMiniAction=%2").arg(icon != nullptr).arg(trayMini != nullptr), ok);
    issue270FixExpect(mainWindow.isVisible(), QStringLiteral("主窗已顯示"), ok);
    if (icon && trayMini) {
        trayMini->trigger();
        issue270FixPump(60);
        issue270FixExpect(mini.isActive() && !mainWindow.isVisible() && engine.performance().value("miniPlayerActive").toBool(),
                          QStringLiteral("托盤迷你播放器選單經 engine.miniPlayerRequested 進入 Mini：active=%1 mainVisible=%2 engineMini=%3")
                              .arg(mini.isActive()).arg(mainWindow.isVisible()).arg(engine.performance().value("miniPlayerActive").toBool()), ok);
        QMetaObject::invokeMethod(icon, "activated", Qt::DirectConnection,
                                  Q_ARG(QSystemTrayIcon::ActivationReason, QSystemTrayIcon::Trigger));
        issue270FixPump(80);
        const bool visible = engine.performance().value("visible").toBool();
        const bool miniActiveFlag = engine.performance().value("miniPlayerActive").toBool();
        qInfo().noquote() << "issue270-fix tray restore: miniActive=" << mini.isActive() << "mainVisible=" << mainWindow.isVisible()
                          << "engineVisible=" << visible << "engineMini=" << miniActiveFlag;
        issue270FixExpect(!mini.isActive() && !mini.isVisible() && mainWindow.isVisible() && visible && !miniActiveFlag,
                          QStringLiteral("托盤圖示啟動恢復完整視窗並退出 Mini：miniActive=%1 mainVisible=%2 engineVisible=%3 engineMini=%4")
                              .arg(mini.isActive()).arg(mainWindow.isVisible()).arg(visible).arg(miniActiveFlag), ok);

        if (!mini.isActive()) issue270FixExpect(mini.enterMini(), QStringLiteral("托盤恢復後再次進入 Mini 以測快捷鍵"), ok);
        issue270FixPump(40);
        issue270FixExpect(mini.isActive(), QStringLiteral("快捷鍵測試前 Mini 處於啟用"), ok);
        emit engine.app->shortcuts.activated(QStringLiteral("window"));
        issue270FixPump(80);
        const bool visible2 = engine.performance().value("visible").toBool();
        const bool miniActiveFlag2 = engine.performance().value("miniPlayerActive").toBool();
        qInfo().noquote() << "issue270-fix shortcut restore: miniActive=" << mini.isActive() << "mainVisible=" << mainWindow.isVisible()
                          << "engineVisible=" << visible2 << "engineMini=" << miniActiveFlag2;
        issue270FixExpect(!mini.isActive() && !mini.isVisible() && mainWindow.isVisible() && visible2 && !miniActiveFlag2,
                          QStringLiteral("Ctrl+Alt+M(window) 在 Mini 中恢復完整視窗：miniActive=%1 mainVisible=%2 engineVisible=%3 engineMini=%4")
                              .arg(mini.isActive()).arg(mainWindow.isVisible()).arg(visible2).arg(miniActiveFlag2), ok);
    }
    if (mini.isActive()) mini.leaveMini();
    QGuiApplication::setQuitOnLastWindowClosed(originalQuit);
    return ok;
}

// R270-10 supplemental: exercise the real async like pipeline (non-Apple provider branch).
static bool checkIssue270FixLikeAsync(const QString &root) {
    bool ok = true;
    const bool originalQuit = QGuiApplication::quitOnLastWindowClosed();
    const QString provider = QStringLiteral("issue270-fix-like-async");
    Engine engine(root, true);
    issue270FixPump(140);
    const QJsonArray previous = issue270FixPreviousManifests();
    const auto restoreRegistry = qScopeGuard([&] { ProviderRegistry::instance().load(root, previous); });
    issue270FixInstallProvider(root, previous, provider, false, true);
    auto &music = engine.app->music;
    auto &player = music.player;
    music.provider = music.api.provider = provider;
    music.uid = QStringLiteral("42");
    music.likedIDs = QJsonArray{};
    music.writeLoading = false;
    music.status.clear();
    int mutateCalls = 0;
    QStringList routes;
    bool failNextMutate = false;
    engine.host.fixture = [&](const QString &route, const QJsonObject &) -> QJsonObject {
        routes.append(route);
        if (route.endsWith(QStringLiteral("/mutate")))
            ++mutateCalls;
        if (failNextMutate) {
            return QJsonObject{{"body", QJsonObject{{"code", 200}, {"value", QJsonObject{{"body", QJsonObject{{"code", 500}}}}}}}};
        }
        return QJsonObject{{"body", QJsonObject{{"code", 200}, {"value", QJsonObject{}}}}};
    };
#ifdef RHINE_MUSICKIT
    const bool appleBranchCompiled = true;
#else
    const bool appleBranchCompiled = false;
#endif
    qInfo().noquote() << "issue270-fix async like fixture: provider=" << provider
                      << "appleBranchCompiled=" << appleBranchCompiled
                      << "likeCapability=" << ProviderRegistry::instance().descriptor(provider).value(QStringLiteral("capabilities")).toObject().value(QStringLiteral("mutations")).toObject().value(QStringLiteral("likeSong")).toBool()
                      << "canMutateLike=" << music.canMutate(QStringLiteral("/like"))
                      << "uid=" << music.uid;
    const QJsonObject track1 = issue270FixTrack(provider, QStringLiteral("async-like-1"), QStringLiteral("Async Like One"));
    const QJsonObject track2 = issue270FixTrack(provider, QStringLiteral("async-like-2"), QStringLiteral("Async Like Two"));
    player.queue.replace(QJsonArray{track1, track2}, track1);
    player.current = track1;
    player.loading = false;
    player.failed = false;
    player.state = issue270FixPlaybackState(9000.0, true);
    emit player.changed();

    QWindow mainWindow;
    mainWindow.resize(800, 600);
    mainWindow.show();
    issue270FixPump(40);
    DesktopMiniPlayer mini(&mainWindow, &engine);
    mini.setAttribute(Qt::WA_DontShowOnScreen, true);
    auto *like = mini.findChild<QAbstractButton *>(QStringLiteral("miniLikeButton"));
    if (!like) {
        issue270FixExpect(false, QStringLiteral("找不到 miniLikeButton"), ok);
        QGuiApplication::setQuitOnLastWindowClosed(originalQuit);
        return false;
    }
    issue270FixExpect(mini.enterMini(), QStringLiteral("進入 Mini 以測 async like"), ok);
    issue270FixPump(50);
    issue270FixExpect(like->isEnabled(), QStringLiteral("async like 按鈕可用"), ok);

    const int mutateBeforeFirst = mutateCalls;
    like->click();
    const bool writingAfterClick = music.writeLoading;
    const bool firstSettled = waitFor([&] { return !music.writeLoading && mutateCalls > mutateBeforeFirst; }, 1500);
    issue270FixPump(100);
    const bool likedAfterSuccess = music.songLiked(track1).value_or(false);
    const QString successAccessible = mini.accessibleDescription();
    const QString successTooltip = mini.toolTip();
    qInfo().noquote() << "issue270-fix async like success: writingAfterClick=" << writingAfterClick
                      << "settled=" << firstSettled << "writeLoadingNow=" << music.writeLoading
                      << "mutateCalls=" << mutateCalls << "status=" << music.status
                      << "liked=" << likedAfterSuccess;
    issue270FixExpect(writingAfterClick, QStringLiteral("點擊後立即進入寫入中（async mutate 尚未完成）"), ok);
    issue270FixExpect(firstSettled && mutateCalls == mutateBeforeFirst + 1,
                      QStringLiteral("async like 經真實 Host/API/MusicMutation 完成：settled=%1 mutateDelta=%2").arg(firstSettled).arg(mutateCalls - mutateBeforeFirst), ok);
    const QString successStatus = QStringLiteral("已同步至Issue270 fix fixture");
    issue270FixExpect(music.status == successStatus,
                      QStringLiteral("async like 成功狀態由 mutation 更新：status=%1").arg(music.status), ok);
    issue270FixExpect(likedAfterSuccess, QStringLiteral("async like 成功後歌曲為已喜愛"), ok);
    issue270FixExpect(successAccessible.contains(successStatus) || successTooltip.contains(successStatus),
                      QStringLiteral("async like 成功狀態在 Mini 可見：accessible=%1 tooltip=%2").arg(successAccessible, successTooltip), ok);

    issue270FixPump(40);
    player.current = track2;
    emit player.changed();
    issue270FixPump(30);
    issue270FixExpect(like->isEnabled(), QStringLiteral("第二首 async like 按鈕可用"), ok);
    failNextMutate = true;
    const int mutateBeforeSecond = mutateCalls;
    like->click();
    const bool writingSecond = music.writeLoading;
    const bool secondSettled = waitFor([&] { return !music.writeLoading && mutateCalls > mutateBeforeSecond; }, 1500);
    failNextMutate = false;
    issue270FixPump(100);
    const bool likedAfterFailure = music.songLiked(track2).value_or(false);
    const QString failureAccessible = mini.accessibleDescription();
    const QString failureTooltip = mini.toolTip();
    qInfo().noquote() << "issue270-fix async like failure: writingAfterClick=" << writingSecond
                      << "settled=" << secondSettled << "writeLoadingNow=" << music.writeLoading
                      << "mutateDelta=" << (mutateCalls - mutateBeforeSecond)
                      << "status=" << music.status << "liked=" << likedAfterFailure;
    issue270FixExpect(writingSecond, QStringLiteral("第二首點擊後立即進入寫入中"), ok);
    issue270FixExpect(secondSettled && mutateCalls > mutateBeforeSecond,
                      QStringLiteral("第二首 async mutate 完成：settled=%1 mutateDelta=%2").arg(secondSettled).arg(mutateCalls - mutateBeforeSecond), ok);
    const QString failureStatus = QStringLiteral("Issue270 fix fixture返回 500");
    issue270FixExpect(music.status == failureStatus,
                      QStringLiteral("async like nested failure 狀態更新：status=%1").arg(music.status), ok);
    issue270FixExpect(!likedAfterFailure, QStringLiteral("async like 失敗後歌曲不標記為已喜愛"), ok);
    issue270FixExpect(failureAccessible.contains(failureStatus) || failureTooltip.contains(failureStatus),
                      QStringLiteral("async like 失敗狀態在 Mini 可見：accessible=%1 tooltip=%2").arg(failureAccessible, failureTooltip), ok);
    qInfo().noquote() << "issue270-fix async like note: appleBranchCompiled=" << appleBranchCompiled
                      << "routes=" << routes.join(QStringLiteral(", "));

    if (mini.isActive()) mini.leaveMini();
    QGuiApplication::setQuitOnLastWindowClosed(originalQuit);
    return ok;
}

// R270-10 supplemental: load the real MvWindow.qml and activate the WindowChrome mini button.
static bool checkIssue270FixMvWindowRuntime(const QString &root) {
    bool ok = true;
    Engine engine(root, true);
    issue270FixPump(120);
    MvController mv(&engine.host, &engine.app->music.player);
    int miniRequests = 0;
    QObject::connect(&engine, &Engine::miniPlayerRequested, &engine, [&miniRequests] { ++miniRequests; });
    QStringList qmlWarnings;
    QStringList componentErrors;
    bool windowCreated = false;
    bool isQuickWindow = false;
    bool buttonFound = false;
    bool buttonVisible = false;
    bool buttonEnabled = false;
    bool activateCallable = false;
    bool activateInvoked = false;
    bool activateInvokeFallback = false;
    QString activateError;
    {
        QQmlEngine qmlEngine;
        qmlEngine.addImportPath(QLibraryInfo::path(QLibraryInfo::QmlImportsPath));
        QObject::connect(&qmlEngine, &QQmlEngine::warnings, &engine,
                         [&qmlWarnings](const QList<QQmlError> &errors) {
                             for (const QQmlError &error : errors)
                                 qmlWarnings.append(error.toString());
                         });
        qmlEngine.rootContext()->setContextProperty(QStringLiteral("rhine"), &engine);
        qmlEngine.rootContext()->setContextProperty(QStringLiteral("rhineMv"), &mv);
        qmlEngine.rootContext()->setContextProperty(QStringLiteral("rhineFontFamily"), QStringLiteral("sans-serif"));
        QQmlComponent component(&qmlEngine, QUrl(QStringLiteral("qrc:/qt/qml/RhineMusic/MvWindow.qml")));
        if (component.status() == QQmlComponent::Loading)
            waitFor([&] { return component.status() != QQmlComponent::Loading; }, 1500);
        if (component.status() == QQmlComponent::Error) {
            for (const QQmlError &error : component.errors())
                componentErrors.append(error.toString());
        } else {
            std::unique_ptr<QObject> windowObject(component.create());
            auto *window = qobject_cast<QQuickWindow *>(windowObject.get());
            isQuickWindow = window != nullptr;
            windowCreated = windowObject != nullptr;
            if (window) {
                QQmlEngine::setObjectOwnership(window, QQmlEngine::CppOwnership);
                issue270FixPump(120);
                QQuickItem *button = nullptr;
                QStringList itemNames;
                std::function<void(QQuickItem *)> visit = [&](QQuickItem *item) {
                    if (!item) return;
                    if (!item->objectName().isEmpty() && itemNames.size() < 80)
                        itemNames.append(item->objectName());
                    if (item->objectName() == QStringLiteral("windowButton_miniPlayer")) {
                        if (!button) button = item;
                        return;
                    }
                    for (QQuickItem *child : item->childItems()) visit(child);
                };
                visit(window->contentItem());
                if (!button) {
                    const auto allItems = window->findChildren<QQuickItem *>();
                    for (QQuickItem *item : allItems) {
                        if (item->objectName() == QStringLiteral("windowButton_miniPlayer")) {
                            button = item;
                            break;
                        }
                    }
                }
                buttonFound = button != nullptr;
                if (!buttonFound) {
                    qInfo().noquote() << "issue270-fix MvWindow visual items:" << itemNames.join(QStringLiteral(","));
                    qInfo().noquote() << "issue270-fix MvWindow platform:" << QGuiApplication::platformName()
                                      << "customChromeProperty=" << window->property("customChrome")
                                      << "contentItem=" << (window->contentItem() != nullptr)
                                      << "qobjectChildren=" << window->children().size();
                }
                if (button) {
                    buttonVisible = button->property("visible").toBool() || button->isVisible();
                    buttonEnabled = button->isEnabled();
                    QQmlEngine::setObjectOwnership(button, QQmlEngine::CppOwnership);
                    QJSValue wrapper = qmlEngine.newQObject(button);
                    QJSValue activate = wrapper.property(QStringLiteral("activate"));
                    activateCallable = activate.isCallable();
                    if (activateCallable) {
                        QJSValue result = activate.call();
                        if (result.isError()) {
                            activateError = result.toString();
                        } else {
                            activateInvoked = true;
                        }
                    }
                    if (!activateInvoked) {
                        activateInvokeFallback = QMetaObject::invokeMethod(button, "activate", Qt::DirectConnection);
                        activateInvoked = activateInvoked || activateInvokeFallback;
                    }
                    issue270FixPump(100);
                }
            } else if (windowObject) {
                activateError = QStringLiteral("MvWindow root is not QQuickWindow");
            }
        }
    }
    qInfo().noquote() << "issue270-fix MvWindow runtime: windowCreated=" << windowCreated
                      << "isQuickWindow=" << isQuickWindow
                      << "componentErrors=" << componentErrors.size()
                      << "qmlWarnings=" << qmlWarnings.size()
                      << "buttonFound=" << buttonFound << "buttonVisible=" << buttonVisible
                      << "buttonEnabled=" << buttonEnabled << "activateCallable=" << activateCallable
                      << "activateInvoked=" << activateInvoked << "fallback=" << activateInvokeFallback
                      << "miniRequests=" << miniRequests;
    for (const QString &error : componentErrors)
        qInfo().noquote() << "issue270-fix MvWindow component error:" << error;
    for (const QString &warning : qmlWarnings.mid(0, 12))
        qInfo().noquote() << "issue270-fix MvWindow qml warning:" << warning;
    if (!activateError.isEmpty())
        qInfo().noquote() << "issue270-fix MvWindow activate error:" << activateError;
    issue270FixExpect(windowCreated && isQuickWindow, QStringLiteral("MvWindow.qml 可建立 QQuickWindow"), ok);
    issue270FixExpect(buttonFound, QStringLiteral("執行期找到 windowButton_miniPlayer（WindowChrome delegate）"), ok);
    issue270FixExpect(buttonVisible && buttonEnabled, QStringLiteral("mini 按鈕可見且啟用"), ok);
    issue270FixExpect(activateInvoked, QStringLiteral("可呼叫按鈕 activate()：callable=%1 fallback=%2 error=%3").arg(activateCallable).arg(activateInvokeFallback).arg(activateError), ok);
    issue270FixExpect(miniRequests == 1, QStringLiteral("按鈕 activate 觸發 Engine::miniPlayerRequested 一次：actual=%1").arg(miniRequests), ok);
    return ok;
}


// R270-02 (re-review): inject late QMediaPlayer / Host / timer / version / clock events and
// direct private method calls while Mini is active; then verify leave applies pending state
// and real recovery still works outside Mini.
static bool checkIssue270FixMvLateEvents(const QString &root) {
    bool ok = true;
    const QString provider = QStringLiteral("issue270-fix-mv-late");
    Engine engine(root, true);
    issue270FixPump(120);
    const QJsonArray previous = issue270FixPreviousManifests();
    const auto restoreRegistry = qScopeGuard([&] { ProviderRegistry::instance().load(root, previous); });
    issue270FixInstallProvider(root, previous, provider, true, false);
    auto &music = engine.app->music;
    auto &player = music.player;
    music.provider = music.api.provider = provider;
    music.status.clear();

    const QByteArray mediaPayload = issue269Wave(QByteArrayLiteral("MV Late Fixture"), QByteArrayLiteral("Fixture Artist"));
    QTcpServer mediaServer;
    const bool mediaListening = mediaServer.listen(QHostAddress::LocalHost, 0);
    if (mediaListening) {
        QObject::connect(&mediaServer, &QTcpServer::newConnection, &engine, [&mediaServer, &mediaPayload] {
            while (QTcpSocket *socket = mediaServer.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, &mediaPayload] {
                    if (socket->property("issue270LateResponded").toBool()) return;
                    const QByteArray buffered = socket->property("issue270LateRequest").toByteArray() + socket->readAll();
                    if (!buffered.contains("\r\n\r\n")) {
                        socket->setProperty("issue270LateRequest", buffered);
                        return;
                    }
                    socket->setProperty("issue270LateResponded", true);
                    QByteArray response = "HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\nAccept-Ranges: bytes\r\nContent-Length: " +
                                         QByteArray::number(mediaPayload.size()) + "\r\nConnection: close\r\n\r\n" + mediaPayload;
                    socket->write(response);
                    socket->disconnectFromHost();
                });
            }
        });
    }
    const QString mediaUrl = QStringLiteral("http://127.0.0.1:%1/issue270-fix-late.wav").arg(mediaListening ? mediaServer.serverPort() : 9);
    const QJsonObject track1 = issue270FixTrack(provider, QStringLiteral("mv-late-1"), QStringLiteral("Late Track One"));
    const QJsonObject track2 = issue270FixTrack(provider, QStringLiteral("mv-late-2"), QStringLiteral("Late Track Two"));
    player.queue.replace(QJsonArray{track1, track2}, track1);
    player.current = track1;
    player.loading = false;
    player.failed = false;
    player.state = issue270FixPlaybackState(12000, true);
    emit player.changed();

    int resolveCalls = 0;
    int versionCalls = 0;
    QList<MusicApi::Reply> pending;
    QList<MusicApi::Reply> pendingVersions;
    bool holdVersions = true;
    const auto resolve = [&](const QJsonObject &, MusicApi::Reply reply) {
        ++resolveCalls;
        pending.append(std::move(reply));
    };
    const auto versions = [&](const QJsonObject &, MusicApi::Reply reply) {
        ++versionCalls;
        if (holdVersions) {
            pendingVersions.append(std::move(reply));
            return;
        }
        MusicReply result;
        result.value = QJsonObject{{"versions", QJsonArray{}}};
        reply(result);
    };
    const auto finishPending = [&](const QJsonObject &payload) {
        if (pending.isEmpty()) return false;
        auto reply = pending.takeFirst();
        MusicReply result;
        result.value = payload;
        reply(result);
        return true;
    };
    const auto finishPendingVersion = [&](const QJsonObject &payload) {
        if (pendingVersions.isEmpty()) return false;
        auto reply = pendingVersions.takeFirst();
        MusicReply result;
        result.value = payload;
        reply(result);
        return true;
    };

    int oldPosCalls = 0;
    int oldPlayCalls = 0;
    MvController::RehearsalClock oldClock;
    oldClock.position = [&oldPosCalls] { ++oldPosCalls; return 1111.0; };
    oldClock.end = [] { return 227900.0; };
    oldClock.playing = [&oldPlayCalls] { ++oldPlayCalls; return true; };
    int pendingPosCalls = 0;
    int pendingPlayCalls = 0;
    MvController::RehearsalClock pendingClock;
    pendingClock.position = [&pendingPosCalls] { ++pendingPosCalls; return 4321.0; };
    pendingClock.end = [] { return 227900.0; };
    pendingClock.playing = [&pendingPlayCalls] { ++pendingPlayCalls; return false; };

    MvController mv(&engine.host, &music.player, nullptr, resolve, versions);
    QTimer &mvTimer = mv.*issue270FixGet(Issue270FixMvTimerTag{});
    QTimer &recoveryTimer = mv.*issue270FixGet(Issue270FixMvRecoveryTimerTag{});
    QTimer &watchdogTimer = mv.*issue270FixGet(Issue270FixMvWatchdogTag{});
    QTimer &desktopTimer = mv.*issue270FixGet(Issue270FixMvDesktopTimerTag{});
    QTimer &controlsTimer = mv.*issue270FixGet(Issue270FixMvControlsTimerTag{});
    QMediaPlayer &video = mv.*issue270FixGet(Issue270FixMvVideoTag{});
    bool &errorFlag = mv.*issue270FixGet(Issue270FixMvErrorTag{});
    bool &wallAttached = mv.*issue270FixGet(Issue270FixMvWallpaperAttachedTag{});
    const auto updateWatchdog = issue270FixGet(Issue270FixMvUpdateWatchdogTag{});
    const auto handleFailure = issue270FixGet(Issue270FixMvHandleFailureTag{});
    const auto refresh = issue270FixGet(Issue270FixMvRefreshTag{});
    const auto selectVideo = issue270FixGet(Issue270FixMvSelectVideoTag{});
    const auto resolveVideo = issue270FixGet(Issue270FixMvResolveVideoTag{});
    const auto clearSource = issue270FixGet(Issue270FixMvClearSourceTag{});
    const auto syncNow = issue270FixGet(Issue270FixMvSyncTag{});

    int mvTimerTimeouts = 0;
    int recoveryTimeouts = 0;
    int watchdogTimeouts = 0;
    int desktopTimeouts = 0;
    int controlsTimeouts = 0;
    int videoSourceChanges = 0;
    int videoPlaybackChanges = 0;
    int changedCount = 0;
    int playbackCount = 0;
    int spectrumCount = 0;
    int videoClearedCount = 0;
    QObject::connect(&mvTimer, &QTimer::timeout, &engine, [&mvTimerTimeouts] { ++mvTimerTimeouts; });
    QObject::connect(&recoveryTimer, &QTimer::timeout, &engine, [&recoveryTimeouts] { ++recoveryTimeouts; });
    QObject::connect(&watchdogTimer, &QTimer::timeout, &engine, [&watchdogTimeouts] { ++watchdogTimeouts; });
    QObject::connect(&desktopTimer, &QTimer::timeout, &engine, [&desktopTimeouts] { ++desktopTimeouts; });
    QObject::connect(&controlsTimer, &QTimer::timeout, &engine, [&controlsTimeouts] { ++controlsTimeouts; });
    QObject::connect(&video, &QMediaPlayer::sourceChanged, &engine, [&videoSourceChanges](const QUrl &) { ++videoSourceChanges; });
    QObject::connect(&video, &QMediaPlayer::playbackStateChanged, &engine, [&videoPlaybackChanges](QMediaPlayer::PlaybackState) { ++videoPlaybackChanges; });
    QObject::connect(&mv, &MvController::changed, &engine, [&changedCount] { ++changedCount; });
    QObject::connect(&mv, &MvController::playbackChanged, &engine, [&playbackCount] { ++playbackCount; });
    QObject::connect(&mv, &MvController::spectrumChanged, &engine, [&spectrumCount] { ++spectrumCount; });
    QObject::connect(&mv, &MvController::videoCleared, &engine, [&videoClearedCount] { ++videoClearedCount; });

    mv.setRehearsalClock(oldClock);
    mv.setEnabled(true);
    issue270FixExpect(resolveCalls == 1 && versionCalls == 1 && pending.size() == 1 && pendingVersions.size() == 1,
                      QStringLiteral("late-events 起始 resolve/版本請求建立：resolve=%1 version=%2 pendingVideo=%3 pendingVersion=%4")
                          .arg(resolveCalls).arg(versionCalls).arg(pending.size()).arg(pendingVersions.size()), ok);
    const QJsonObject mvPayload{{"id", QStringLiteral("mv-fixture-1")},
                                {"title", QStringLiteral("MV Fixture")},
                                {"url", mediaUrl}};
    issue270FixExpect(finishPending(mvPayload), QStringLiteral("late-events 完成第一個 MV resolve"), ok);
    issue270FixPump(60);
    issue270FixExpect(!mv.source().isEmpty() && mvTimer.isActive(),
                      QStringLiteral("late-events Mini 前有真實 source 且 m_timer 活躍：source=%1 active=%2")
                          .arg(mv.source().toString()).arg(mvTimer.isActive()), ok);

    // Force every timer active with a short interval before entering Mini; the product must stop all five
    // and they must not fire while events arrive in Mini.
    mvTimer.start(150);
    recoveryTimer.start(150);
    watchdogTimer.start(150);
    desktopTimer.start(150);
    controlsTimer.start(150);
    issue270FixExpect(mvTimer.isActive() && recoveryTimer.isActive() && watchdogTimer.isActive() &&
                          desktopTimer.isActive() && controlsTimer.isActive(),
                      QStringLiteral("late-events 進 Mini 前五個 timer 均已啟動"), ok);

    QWindow mainWindow;
    mainWindow.resize(800, 600);
    mainWindow.show();
    issue270FixPump(40);
    DesktopMiniPlayer mini(&mainWindow, &engine);
    mini.setAttribute(Qt::WA_DontShowOnScreen, true);
    QObject::connect(&mini, &DesktopMiniPlayer::activeChanged, &engine, [&mv](bool active) { mv.setMiniPlayerActive(active); });
    issue270FixExpect(mini.enterMini(), QStringLiteral("late-events 進入 Mini"), ok);
    const bool timersStoppedOnEnter = !mvTimer.isActive() && !recoveryTimer.isActive() && !watchdogTimer.isActive() &&
                                      !desktopTimer.isActive() && !controlsTimer.isActive();
    issue270FixExpect(mini.isActive() && timersStoppedOnEnter,
                      QStringLiteral("進入 Mini 後五個 timer 立即停止"), ok);
    issue270FixPump(30);

    const int baseResolve = resolveCalls;
    const int baseVersion = versionCalls;
    const int baseMvTimeouts = mvTimerTimeouts;
    const int baseRecoveryTimeouts = recoveryTimeouts;
    const int baseWatchdogTimeouts = watchdogTimeouts;
    const int baseDesktopTimeouts = desktopTimeouts;
    const int baseControlsTimeouts = controlsTimeouts;
    const int baseVideoSourceChanges = videoSourceChanges;
    const int baseVideoPlaybackChanges = videoPlaybackChanges;
    const int baseChanged = changedCount;
    const int basePlayback = playbackCount;
    const int baseSpectrum = spectrumCount;
    const int baseVideoCleared = videoClearedCount;
    const QUrl baseSource = mv.source();
    const QUrl baseVideoSource = video.source();
    const QString baseTitle = mv.title();
    const QString baseStatus = mv.status();
    const QString baseVersionStatus = mv.versionStatus();
    const QStringList baseLabels = mv.versionLabels();
    const QVariantList baseSpectrumValues = mv.spectrum();
    const bool baseError = errorFlag;
    const bool baseWallAttached = wallAttached;
    const int basePending = pending.size();
    const int basePendingVersions = pendingVersions.size();
    const int baseOldPos = oldPosCalls;
    const int baseOldPlay = oldPlayCalls;

    // Inject every late event listed by review while Mini is active.
    emit video.mediaStatusChanged(QMediaPlayer::LoadedMedia);
    emit video.hasVideoChanged(true);
    emit video.errorOccurred(QMediaPlayer::ResourceError, QStringLiteral("issue270-fix injected late error"));
    const bool savedWall = wallAttached;
    wallAttached = true;
    QJsonArray levels;
    levels.append(0.5);
    levels.append(0.25);
    emit engine.host.audioSpectrumChanged(levels);
    wallAttached = savedWall;
    emit player.changed();
    engine.host.bumpEpoch();
    emit engine.host.invalidated();

    QJsonObject lateVersion;
    lateVersion["id"] = QStringLiteral("late-v");
    lateVersion["title"] = QStringLiteral("Late Version");
    lateVersion["artist"] = QStringLiteral("Late Artist");
    lateVersion["associated"] = true;
    QJsonObject lateVersionsPayload;
    lateVersionsPayload["versions"] = QJsonArray{lateVersion};
    lateVersionsPayload["warning"] = QStringLiteral("Late warning");
    const bool lateVersionDelivered = finishPendingVersion(lateVersionsPayload);
    issue270FixExpect(lateVersionDelivered && pendingVersions.isEmpty(),
                      QStringLiteral("Mini 中送達晚到 versions callback（pendingVersion=%1）").arg(basePendingVersions), ok);

    mv.setRehearsalClock(pendingClock);
    const double positionInMini = mv.position();
    const bool playingInMini = mv.playing();
    const int oldPosAfterRead = oldPosCalls;
    const int oldPlayAfterRead = oldPlayCalls;
    issue270FixExpect(positionInMini == 1111.0 && playingInMini && pendingPosCalls == 0 && pendingPlayCalls == 0,
                      QStringLiteral("Mini 中 pending 時鐘未套用仍讀舊鐘：position=%1 playing=%2 pendingPos=%3 pendingPlay=%4")
                          .arg(positionInMini).arg(playingInMini).arg(pendingPosCalls).arg(pendingPlayCalls), ok);

    // Directly call every newly guarded method while Mini is active.
    (mv.*updateWatchdog)();
    (mv.*handleFailure)(QStringLiteral("issue270-fix injected failure"), true, 0);
    (mv.*refresh)(true, false);
    (mv.*selectVideo)(track2, true);
    (mv.*resolveVideo)(true);
    (mv.*clearSource)();
    (mv.*syncNow)();
    issue270FixPump(700);

    const bool allTimersStopped = !mvTimer.isActive() && !recoveryTimer.isActive() && !watchdogTimer.isActive() &&
                                  !desktopTimer.isActive() && !controlsTimer.isActive();
    const bool noTimerTimeouts = mvTimerTimeouts == baseMvTimeouts && recoveryTimeouts == baseRecoveryTimeouts &&
                                 watchdogTimeouts == baseWatchdogTimeouts && desktopTimeouts == baseDesktopTimeouts &&
                                 controlsTimeouts == baseControlsTimeouts;
    issue270FixExpect(allTimersStopped && noTimerTimeouts,
                      QStringLiteral("Mini 700ms 注入期間 timer 未重啟/未 timeout：mv=%1 recovery=%2 watchdog=%3 desktop=%4 controls=%5")
                          .arg(mvTimerTimeouts - baseMvTimeouts).arg(recoveryTimeouts - baseRecoveryTimeouts)
                          .arg(watchdogTimeouts - baseWatchdogTimeouts).arg(desktopTimeouts - baseDesktopTimeouts)
                          .arg(controlsTimeouts - baseControlsTimeouts), ok);
    issue270FixExpect(resolveCalls == baseResolve && versionCalls == baseVersion && pending.size() == basePending,
                      QStringLiteral("Mini 中注入事件/方法未新增 MV resolve 或 versions：resolveDelta=%1 versionDelta=%2 pending=%3")
                          .arg(resolveCalls - baseResolve).arg(versionCalls - baseVersion).arg(pending.size()), ok);
    const bool noSignals = changedCount == baseChanged && playbackCount == basePlayback &&
                           spectrumCount == baseSpectrum && videoClearedCount == baseVideoCleared &&
                           videoSourceChanges == baseVideoSourceChanges && videoPlaybackChanges == baseVideoPlaybackChanges;
    issue270FixExpect(noSignals,
                      QStringLiteral("Mini 中注入事件未發 changed/playback/spectrum/videoCleared/video 變更：changed=%1 playback=%2 spectrum=%3 cleared=%4 src=%5 state=%6")
                          .arg(changedCount - baseChanged).arg(playbackCount - basePlayback).arg(spectrumCount - baseSpectrum)
                          .arg(videoClearedCount - baseVideoCleared).arg(videoSourceChanges - baseVideoSourceChanges)
                          .arg(videoPlaybackChanges - baseVideoPlaybackChanges), ok);
    issue270FixExpect(mv.source() == baseSource && video.source() == baseVideoSource && !mv.source().isEmpty(),
                      QStringLiteral("Mini 中 source 保持：mvSource=%1 videoSource=%2").arg(mv.source().toString(), video.source().toString()), ok);
    issue270FixExpect(mv.title() == baseTitle && mv.status() == baseStatus &&
                          mv.versionStatus() == baseVersionStatus && mv.versionLabels() == baseLabels &&
                          mv.spectrum() == baseSpectrumValues && errorFlag == baseError && wallAttached == baseWallAttached,
                      QStringLiteral("Mini 中 title/status/version/spectrum/error 未變：title=%1 status=%2 versionStatus=%3 labels=%4 spectrum=%5 error=%6")
                          .arg(mv.title(), mv.status(), mv.versionStatus()).arg(mv.versionLabels().size())
                          .arg(mv.spectrum().size()).arg(errorFlag), ok);
    issue270FixExpect(oldPosCalls == oldPosAfterRead && oldPlayCalls == oldPlayAfterRead &&
                          pendingPosCalls == 0 && pendingPlayCalls == 0,
                      QStringLiteral("Mini 中注入與直接呼叫未觸碰舊鐘或 pending 時鐘：oldPosDelta=%1 oldPlayDelta=%2 pendingPos=%3 pendingPlay=%4")
                          .arg(oldPosCalls - oldPosAfterRead).arg(oldPlayCalls - oldPlayAfterRead)
                          .arg(pendingPosCalls).arg(pendingPlayCalls), ok);

    // Leave Mini: pending clock must apply immediately; real resolve/version callbacks must work again.
    holdVersions = true;
    const int resolveBeforeLeave = resolveCalls;
    const int versionBeforeLeave = versionCalls;
    const int oldPosBeforeLeave = oldPosCalls;
    const int oldPlayBeforeLeave = oldPlayCalls;
    mini.leaveMini();
    issue270FixPump(20);
    const double positionAfterLeave = mv.position();
    const bool playingAfterLeave = mv.playing();
    issue270FixExpect(positionAfterLeave == 4321.0 && !playingAfterLeave && pendingPosCalls > 0 && pendingPlayCalls > 0 &&
                          oldPosCalls == oldPosBeforeLeave && oldPlayCalls == oldPlayBeforeLeave,
                      QStringLiteral("離開 Mini 立即套用 pending 時鐘：position=%1 playing=%2 pendingPos=%3 pendingPlay=%4 oldPosDelta=%5 oldPlayDelta=%6")
                          .arg(positionAfterLeave).arg(playingAfterLeave).arg(pendingPosCalls).arg(pendingPlayCalls)
                          .arg(oldPosCalls - oldPosBeforeLeave).arg(oldPlayCalls - oldPlayBeforeLeave), ok);
    issue270FixExpect(controlsTimer.isActive() && !mvTimer.isActive() && !watchdogTimer.isActive() && !recoveryTimer.isActive(),
                      QStringLiteral("離開 Mini 後 controlsTimer 啟動，等待 resolve 前其餘 timer 未啟動：controls=%1 mv=%2 watchdog=%3 recovery=%4")
                          .arg(controlsTimer.isActive()).arg(mvTimer.isActive()).arg(watchdogTimer.isActive()).arg(recoveryTimer.isActive()), ok);
    issue270FixExpect(resolveCalls == resolveBeforeLeave + 1 && versionCalls == versionBeforeLeave + 1 &&
                          pending.size() == 1 && pendingVersions.size() == 1,
                      QStringLiteral("離開 Mini refresh 發出新 resolve/versions：resolveDelta=%1 versionDelta=%2 pendingVideo=%3 pendingVersion=%4")
                          .arg(resolveCalls - resolveBeforeLeave).arg(versionCalls - versionBeforeLeave)
                          .arg(pending.size()).arg(pendingVersions.size()), ok);

    QJsonObject leaveVersion;
    leaveVersion["id"] = QStringLiteral("late-v");
    leaveVersion["title"] = QStringLiteral("Late Version");
    leaveVersion["artist"] = QStringLiteral("Late Artist");
    leaveVersion["associated"] = true;
    QJsonObject leaveVersionPayload;
    leaveVersionPayload["versions"] = QJsonArray{leaveVersion};
    leaveVersionPayload["warning"] = QStringLiteral("版本 fixture 提示");
    const bool leaveVersionDelivered = finishPendingVersion(leaveVersionPayload);
    issue270FixPump(20);
    issue270FixExpect(leaveVersionDelivered && mv.versionLabels().join(QStringLiteral("|")).contains(QStringLiteral("Late Version")) &&
                          mv.versionStatus() == QStringLiteral("版本 fixture 提示"),
                      QStringLiteral("離開 Mini 後晚到 versions 生效：labels=%1 versionStatus=%2")
                          .arg(mv.versionLabels().join(QStringLiteral(" | ")), mv.versionStatus()), ok);

    const bool leaveVideoDelivered = finishPending(mvPayload);
    issue270FixPump(80);
    issue270FixExpect(leaveVideoDelivered && !mv.source().isEmpty() && mvTimer.isActive() && pending.isEmpty() && !errorFlag,
                      QStringLiteral("離開 Mini 完成 resolve 後恢復 source/m_timer：source=%1 timerActive=%2 pending=%3 error=%4")
                          .arg(mv.source().toString()).arg(mvTimer.isActive()).arg(pending.size()).arg(errorFlag), ok);

    // Outside Mini, a real QMediaPlayer error must start recovery, issue one resolve, then settle.
    const int resolveBeforeRuntimeError = resolveCalls;
    emit video.errorOccurred(QMediaPlayer::ResourceError, QStringLiteral("issue270-fix runtime error"));
    const bool errorVisible = errorFlag && recoveryTimer.isActive() && !mvTimer.isActive() && !watchdogTimer.isActive();
    const QString recoveryStatus = mv.status();
    issue270FixExpect(errorVisible && recoveryStatus.contains(QStringLiteral("正在尝试恢复")),
                      QStringLiteral("非 Mini errorOccurred 進入恢復：error=%1 recoveryActive=%2 mvTimer=%3 watchdog=%4 status=%5")
                          .arg(errorFlag).arg(recoveryTimer.isActive()).arg(mvTimer.isActive()).arg(watchdogTimer.isActive()).arg(recoveryStatus), ok);
    const bool recoveryRequested = waitFor([&] { return resolveCalls == resolveBeforeRuntimeError + 1; }, 2000);
    issue270FixExpect(recoveryRequested && pending.size() == 1,
                      QStringLiteral("恢復 timer 觸發 resolveVideo(true)：resolveDelta=%1 pending=%2")
                          .arg(resolveCalls - resolveBeforeRuntimeError).arg(pending.size()), ok);
    if (recoveryRequested && pending.size() == 1) {
        finishPending(mvPayload);
        issue270FixPump(80);
        issue270FixExpect(!mv.source().isEmpty() && mvTimer.isActive() && !errorFlag,
                          QStringLiteral("恢復 resolve 後 source/timer 回穩：source=%1 timerActive=%2 error=%3")
                              .arg(mv.source().toString()).arg(mvTimer.isActive()).arg(errorFlag), ok);
    }

    // The same events must have real effects outside Mini (guard is Mini-specific, not disabling features).
    const int changedBeforeLoaded = changedCount;
    emit video.mediaStatusChanged(QMediaPlayer::LoadedMedia);
    issue270FixPump(20);
    issue270FixExpect(changedCount > changedBeforeLoaded,
                      QStringLiteral("非 Mini mediaStatusChanged 正常處理：changedDelta=%1").arg(changedCount - changedBeforeLoaded), ok);
    const int changedBeforeHasVideo = changedCount;
    emit video.hasVideoChanged(true);
    issue270FixPump(20);
    issue270FixExpect(changedCount > changedBeforeHasVideo,
                      QStringLiteral("非 Mini hasVideoChanged 正常處理：changedDelta=%1").arg(changedCount - changedBeforeHasVideo), ok);
    const int playbackBeforePlayerChanged = playbackCount;
    emit player.changed();
    issue270FixPump(20);
    issue270FixExpect(playbackCount > playbackBeforePlayerChanged,
                      QStringLiteral("非 Mini player.changed 正常處理：playbackDelta=%1").arg(playbackCount - playbackBeforePlayerChanged), ok);
    const int spectrumBeforeNonMini = spectrumCount;
    const bool wallBeforeNonMini = wallAttached;
    wallAttached = true;
    QJsonArray outsideLevels;
    outsideLevels.append(0.25);
    outsideLevels.append(0.75);
    emit engine.host.audioSpectrumChanged(outsideLevels);
    wallAttached = wallBeforeNonMini;
    issue270FixPump(20);
    issue270FixExpect(mv.spectrum().size() == 2 && spectrumCount > spectrumBeforeNonMini,
                      QStringLiteral("非 Mini audioSpectrumChanged 正常處理：spectrum=%1 countDelta=%2")
                          .arg(mv.spectrum().size()).arg(spectrumCount - spectrumBeforeNonMini), ok);
    holdVersions = false;
    const int resolveBeforeInvalidated = resolveCalls;
    engine.host.bumpEpoch();
    emit engine.host.invalidated();
    issue270FixExpect(resolveCalls == resolveBeforeInvalidated + 1 && pending.size() == 1,
                      QStringLiteral("非 Mini epoch invalidated 觸發 refresh：resolveDelta=%1 pending=%2")
                          .arg(resolveCalls - resolveBeforeInvalidated).arg(pending.size()), ok);
    if (resolveCalls == resolveBeforeInvalidated + 1 && pending.size() == 1) {
        finishPending(mvPayload);
        issue270FixPump(60);
        issue270FixExpect(!mv.source().isEmpty() && mvTimer.isActive(),
                          QStringLiteral("非 Mini invalidated refresh 完成後恢復 source/timer"), ok);
    }

    if (mini.isActive()) mini.leaveMini();
    mv.setEnabled(false);
    issue270FixPump(20);
    while (!pending.isEmpty()) finishPending(QJsonObject{});
    while (!pendingVersions.isEmpty()) {
        auto reply = pendingVersions.takeFirst();
        MusicReply result;
        result.value = QJsonObject{{"versions", QJsonArray{}}};
        reply(result);
    }
    return ok;
}


// R270-05: layout thresholds, empty/loading/failure, close event, media keys, real window states.
static bool checkIssue270FixMiniEdges(const QString &root) {
    bool ok = true;
    const bool originalQuit = QGuiApplication::quitOnLastWindowClosed();
    const auto expect = [&ok](bool condition, const QString &message) { return issue270FixExpect(condition, message, ok); };
    QTemporaryDir temp;
    if (!expect(temp.isValid(), QStringLiteral("隔離夾具目錄可用"))) return false;
    auto writeWave = [&](const QString &name, const QByteArray &bytes) {
        const QString path = temp.filePath(QStringLiteral("fixtures/") + name);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() ? path : QString();
    };
    const QString audioPath = writeWave(QStringLiteral("270a.wav"), issue269Wave(QByteArrayLiteral("Alpha"), QByteArrayLiteral("Rhine Artist")));
    const QString betaPath = writeWave(QStringLiteral("270b.wav"), issue269Wave(QByteArrayLiteral("Beta"), QByteArrayLiteral("Second Artist")));
    if (!expect(!audioPath.isEmpty() && !betaPath.isEmpty(), QStringLiteral("兩首隔離 WAV 已寫入"))) return false;

    Engine engine(root, true);
    auto &music = engine.app->music;
    auto &player = music.player;
    music.provider = QStringLiteral("local");
    music.providerVariant.clear();
    music.api.provider = QStringLiteral("local");
    music.status.clear();
    music.collections = std::make_unique<LocalCollections>(QStringLiteral("local"), temp.filePath(QStringLiteral("collections.json")));
    music.local = std::make_unique<LocalMusicLibrary>(temp.filePath(QStringLiteral("index")), false);
    QObject::connect(music.local.get(), &LocalMusicLibrary::changed, &music, [&music] { if (music.isLocal()) music.refreshLocal(); });
    music.importLocal(QStringList{audioPath, betaPath});
    if (!expect(waitFor([&] { return !music.local->busy && music.local->songs().size() == 2; }, 10000),
                QStringLiteral("兩首真實本地曲目已索引"))) return false;
    QJsonObject alpha, beta;
    for (const auto &entry : music.local->songs()) {
        const QJsonObject song = entry.toObject();
        if (song.value(QStringLiteral("title")).toString() == QStringLiteral("Alpha")) alpha = song;
        if (song.value(QStringLiteral("title")).toString() == QStringLiteral("Beta")) beta = song;
    }
    if (!expect(!alpha.isEmpty() && !beta.isEmpty(), QStringLiteral("Alpha/Beta 身分可區分"))) return false;
    music.refreshLocal();
    music.refreshArchive();
    alpha[QStringLiteral("title")] = QStringLiteral("Edge Fixture Title");
    alpha[QStringLiteral("artist")] = QStringLiteral("Rhine Artist");
    alpha[QStringLiteral("quality")] = QStringLiteral("Lossless");
    player.queue.replace(QJsonArray{alpha, beta}, alpha);
    player.current = alpha;
    player.loading = false;
    player.failed = false;
    player.state = issue270FixPlaybackState(15000.0, true);
    emit player.changed();
    const auto pin = [&](double position, bool playing) {
        player.state = issue270FixPlaybackState(position, playing);
        emit player.changed();
    };

    QWindow mainWindow;
    mainWindow.resize(800, 600);
    mainWindow.show();
    issue270FixPump(50);
    DesktopMiniPlayer mini(&mainWindow, &engine);
    mini.setAttribute(Qt::WA_DontShowOnScreen, true);
    auto *back = mini.findChild<QAbstractButton *>(QStringLiteral("miniBackButton"));
    auto *previous = mini.findChild<QAbstractButton *>(QStringLiteral("miniPreviousButton"));
    auto *play = mini.findChild<QAbstractButton *>(QStringLiteral("miniPlayButton"));
    auto *next = mini.findChild<QAbstractButton *>(QStringLiteral("miniNextButton"));
    auto *like = mini.findChild<QAbstractButton *>(QStringLiteral("miniLikeButton"));
    if (!expect(back && previous && play && next && like, QStringLiteral("五個 Mini 按鈕都存在"))) return false;
    expect(mini.enterMini(), QStringLiteral("進入 Mini 以測邊界"));
    issue270FixPump(40);
    const auto resizeMini = [&](int w, int h) {
        mini.resize(w, h);
        issue270FixPump(24);
    };
    const auto prevRect = [&] { return previous->geometry(); };

    resizeMini(460, 199);
    const QRect p460x199 = prevRect();
    qInfo().noquote() << "issue270-fix layout 460x199 compact previous=" << p460x199;
    expect(std::abs(p460x199.center().y() - 99) <= 2, QStringLiteral("h=199 走 compact 中線：prevCenterY=%1").arg(p460x199.center().y()));
    resizeMini(460, 200);
    const QRect p460x200 = prevRect();
    qInfo().noquote() << "issue270-fix layout 460x200 large previous=" << p460x200;
    expect(p460x200.left() > 160 && p460x200.width() < 42,
           QStringLiteral("h=200&&w=460 走 large：prev=%1,%2 %3x%4").arg(p460x200.x()).arg(p460x200.y()).arg(p460x200.width()).arg(p460x200.height()));
    resizeMini(459, 200);
    const QRect p459x200 = prevRect();
    qInfo().noquote() << "issue270-fix layout 459x200 centered previous=" << p459x200;
    expect(p459x200.left() < 145 && p459x200.width() >= 42,
           QStringLiteral("w=459 不進入 large 而走 centered：prev=%1,%2 %3x%4").arg(p459x200.x()).arg(p459x200.y()).arg(p459x200.width()).arg(p459x200.height()));
    resizeMini(480, 300);
    const QRect p480x300 = prevRect();
    qInfo().noquote() << "issue270-fix layout 480x300 large previous=" << p480x300;
    expect(p480x300.left() > 150 && p480x300.width() < 42,
           QStringLiteral("w=h*1.6=480 走 large：prev=%1,%2 %3x%4").arg(p480x300.x()).arg(p480x300.y()).arg(p480x300.width()).arg(p480x300.height()));
    resizeMini(479, 300);
    const QRect p479x300 = prevRect();
    qInfo().noquote() << "issue270-fix layout 479x300 centered previous=" << p479x300;
    expect(p479x300.left() < 150 && p479x300.width() >= 44,
           QStringLiteral("w=479 走 centered：prev=%1,%2 %3x%4").arg(p479x300.x()).arg(p479x300.y()).arg(p479x300.width()).arg(p479x300.height()));
    resizeMini(320, 200);
    const QRect p320x200 = prevRect();
    qInfo().noquote() << "issue270-fix layout 320x200 centered previous=" << p320x200;
    expect(p320x200.center().y() > 150, QStringLiteral("320x200 走 centered 控制區在下：prevCenterY=%1").arg(p320x200.center().y()));
    resizeMini(320, 199);
    const QRect p320x199 = prevRect();
    qInfo().noquote() << "issue270-fix layout 320x199 compact previous=" << p320x199;
    expect(std::abs(p320x199.center().y() - 99) <= 2, QStringLiteral("320x199 走 compact 中線：prevCenterY=%1").arg(p320x199.center().y()));
    resizeMini(200, 40);
    expect(mini.width() == 320 && mini.height() == 64,
           QStringLiteral("低於最小尺寸被夾到 320x64：實測 %1x%2").arg(mini.width()).arg(mini.height()));

    // h=330 boundary: only h>=330 paints the time row; sample above the track at h=329.
    resizeMini(520, 329);
    pin(0.0, true);
    QImage h329Before = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    pin(60000.0, true);
    QImage h329After = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    const int changed329 = issue269ChangedPixels(h329Before, h329After, QRect(36, 230, 220, 10));
    resizeMini(520, 330);
    pin(0.0, true);
    QImage h330Before = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    pin(60000.0, true);
    QImage h330After = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    const int changed330 = issue269ChangedPixels(h330Before, h330After, QRect(36, 230, 220, 10));
    qInfo().noquote() << "issue270-fix h=330 time boundary: changed329=" << changed329 << "changed330=" << changed330;
    expect(changed330 > 0 && changed329 == 0,
           QStringLiteral("h=330 顯示時間列、h=329 不顯示：changed330=%1 changed329=%2").arg(changed330).arg(changed329));

    resizeMini(400, 64);
    pin(15000.0, true);
    player.current = QJsonObject{};
    emit player.changed();
    qInfo().noquote() << "issue270-fix empty track: accessible=" << mini.accessibleDescription() << "tooltip=" << mini.toolTip()
                      << "playEnabled=" << play->isEnabled() << "likeTip=" << like->toolTip();
    expect(mini.accessibleDescription().contains(QStringLiteral("未在播放")) && !play->isEnabled() && !previous->isEnabled() &&
               !next->isEnabled() && like->toolTip() == QStringLiteral("暂无歌曲") &&
               mini.windowTitle() == QStringLiteral("Rhine Mini 播放器"),
           QStringLiteral("空曲目：標題/按鈕禁用/喜歡提示/視窗標題正確"));
    player.current = alpha;
    player.loading = true;
    player.failed = false;
    emit player.changed();
    expect(mini.accessibleDescription().contains(QStringLiteral("加载中…")) && mini.toolTip().contains(QStringLiteral("加载中…")),
           QStringLiteral("loading 狀態進入無障礙與 tooltip：") + mini.accessibleDescription());
    player.loading = false;
    player.failed = true;
    emit player.changed();
    expect(mini.accessibleDescription().contains(QStringLiteral("播放失败")) && mini.toolTip().contains(QStringLiteral("播放失败")),
           QStringLiteral("failure 狀態進入無障礙與 tooltip：") + mini.accessibleDescription());
    player.failed = false;
    emit player.changed();
    pin(15000.0, true);

    // Close event must be ignored and exit Mini, restoring the main window.
    QCloseEvent closeEvent;
    QCoreApplication::sendEvent(&mini, &closeEvent);
    issue270FixPump(60);
    qInfo().noquote() << "issue270-fix closeEvent: accepted=" << closeEvent.isAccepted() << "miniActive=" << mini.isActive()
                      << "miniVisible=" << mini.isVisible() << "mainVisible=" << mainWindow.isVisible()
                      << "engineVisible=" << engine.performance().value("visible").toBool();
    expect(!closeEvent.isAccepted() && !mini.isActive() && !mini.isVisible() && mainWindow.isVisible() &&
               engine.performance().value("visible").toBool(),
           QStringLiteral("QCloseEvent 被忽略並乾淨退出 Mini、恢復主窗"));

    // Re-enter for media keys. Real local fixture drives next/previous; toggle is verified via host mediaChanged.
    expect(mini.enterMini(), QStringLiteral("重新進入 Mini 以測媒體鍵"));
    issue270FixPump(40);
    QKeyEvent mediaNext(QEvent::KeyPress, Qt::Key_MediaNext, Qt::NoModifier);
    QCoreApplication::sendEvent(&mini, &mediaNext);
    const bool nextMoved = waitFor([&] { return player.current.value(QStringLiteral("id")).toString() == beta.value(QStringLiteral("id")).toString(); }, 3000);
    qInfo().noquote() << "issue270-fix media next: moved=" << nextMoved << "current=" << player.current.value(QStringLiteral("title")).toString();
    expect(nextMoved, QStringLiteral("Key_MediaNext 切到下一首"));
    QKeyEvent mediaPrevious(QEvent::KeyPress, Qt::Key_MediaPrevious, Qt::NoModifier);
    QCoreApplication::sendEvent(&mini, &mediaPrevious);
    const bool previousMoved = waitFor([&] { return player.current.value(QStringLiteral("id")).toString() == alpha.value(QStringLiteral("id")).toString(); }, 3000);
    qInfo().noquote() << "issue270-fix media previous: moved=" << previousMoved << "current=" << player.current.value(QStringLiteral("title")).toString();
    expect(previousMoved, QStringLiteral("Key_MediaPrevious 回到上一首"));
    int mediaChanges = 0;
    QObject::connect(&engine.host, &Host::mediaChanged, &engine, [&mediaChanges] { ++mediaChanges; });
    QKeyEvent mediaToggle(QEvent::KeyPress, Qt::Key_MediaTogglePlayPause, Qt::NoModifier);
    QCoreApplication::sendEvent(&mini, &mediaToggle);
    issue270FixPump(80);
    qInfo().noquote() << "issue270-fix media toggle: hostMediaChanged=" << mediaChanges;
    expect(mediaChanges > 0, QStringLiteral("Key_MediaTogglePlayPause 路由到 host.mediaControl（mediaChanged=%1）").arg(mediaChanges));
    if (mini.isActive()) mini.leaveMini();
    issue270FixPump(50);

    // Real window visibility states: maximize, fullscreen, and minimized recovery.
    const auto stateText = [&](QWindow::Visibility visibility) {
        return QStringLiteral("visibility=%1 states=0x%2").arg(int(visibility)).arg(int(mainWindow.windowStates()));
    };
    mainWindow.showNormal();
    issue270FixPump(40);
    mainWindow.showMaximized();
    issue270FixPump(80);
    const QWindow::Visibility beforeMaxVis = mainWindow.visibility();
    const bool beforeMax = beforeMaxVis == QWindow::Maximized || mainWindow.windowStates().testFlag(Qt::WindowMaximized);
    qInfo().noquote() << "issue270-fix maximize before:" << stateText(beforeMaxVis);
    if (beforeMax) {
        expect(mini.enterMini(), QStringLiteral("最大化前進入 Mini"));
        issue270FixPump(30);
        expect(!mainWindow.isVisible(), QStringLiteral("Mini 期間最大化主窗被隱藏"));
        mini.leaveMini();
        issue270FixPump(60);
        const bool afterMax = mainWindow.isVisible() && (mainWindow.visibility() == QWindow::Maximized || mainWindow.windowStates().testFlag(Qt::WindowMaximized));
        qInfo().noquote() << "issue270-fix maximize after:" << stateText(mainWindow.visibility()) << "visible=" << mainWindow.isVisible();
        expect(afterMax, QStringLiteral("離開 Mini 還原 Maximized 可見主窗"));
    } else {
        qInfo().noquote() << "UNSUPPORTED: issue270-fix maximize state not observable on platform" << QGuiApplication::platformName();
    }
    mainWindow.showNormal();
    issue270FixPump(40);
    mainWindow.showFullScreen();
    issue270FixPump(80);
    const QWindow::Visibility beforeFullVis = mainWindow.visibility();
    const bool beforeFull = beforeFullVis == QWindow::FullScreen || mainWindow.windowStates().testFlag(Qt::WindowFullScreen);
    qInfo().noquote() << "issue270-fix fullscreen before:" << stateText(beforeFullVis);
    if (beforeFull) {
        expect(mini.enterMini(), QStringLiteral("全螢幕前進入 Mini"));
        issue270FixPump(30);
        expect(!mainWindow.isVisible(), QStringLiteral("Mini 期間全螢幕主窗被隱藏"));
        mini.leaveMini();
        issue270FixPump(60);
        const bool afterFull = mainWindow.isVisible() && (mainWindow.visibility() == QWindow::FullScreen || mainWindow.windowStates().testFlag(Qt::WindowFullScreen));
        qInfo().noquote() << "issue270-fix fullscreen after:" << stateText(mainWindow.visibility()) << "visible=" << mainWindow.isVisible();
        expect(afterFull, QStringLiteral("離開 Mini 還原 FullScreen 可見主窗"));
    } else {
        qInfo().noquote() << "UNSUPPORTED: issue270-fix fullscreen state not observable on platform" << QGuiApplication::platformName();
    }
    mainWindow.showNormal();
    issue270FixPump(40);
    mainWindow.showMinimized();
    issue270FixPump(80);
    const QWindow::Visibility beforeMinVis = mainWindow.visibility();
    const bool beforeMin = beforeMinVis == QWindow::Minimized || mainWindow.windowStates().testFlag(Qt::WindowMinimized) || !mainWindow.isVisible();
    qInfo().noquote() << "issue270-fix minimize before:" << stateText(beforeMinVis);
    if (beforeMin) {
        expect(mini.enterMini(), QStringLiteral("最小化狀態進入 Mini"));
        issue270FixPump(30);
        mini.leaveMini();
        issue270FixPump(60);
        const bool restored = mainWindow.isVisible() && mainWindow.visibility() != QWindow::Minimized && !mainWindow.windowStates().testFlag(Qt::WindowMinimized);
        qInfo().noquote() << "issue270-fix minimize after:" << stateText(mainWindow.visibility()) << "visible=" << mainWindow.isVisible();
        expect(restored, QStringLiteral("由最小化進入 Mini 後離開會還原為可見普通視窗"));
    } else {
        qInfo().noquote() << "UNSUPPORTED: issue270-fix minimize state not observable on platform" << QGuiApplication::platformName();
    }
    mainWindow.showNormal();
    issue270FixPump(30);
    if (mini.isActive()) mini.leaveMini();
    QGuiApplication::setQuitOnLastWindowClosed(originalQuit);
    return ok;
}

// R270-07: Apple Music guidance/failure feedback must stay visible in Mini, not be swallowed.
static bool checkIssue270FixAppleFeedback(const QString &root) {
    bool ok = true;
    const bool originalQuit = QGuiApplication::quitOnLastWindowClosed();
    const QString provider = QStringLiteral("issue270-fix-like");
    Engine engine(root, true);
    // Engine construction reloads the registry and queues initial provider callbacks; drain first.
    issue270FixPump(140);
    const QJsonArray previous = issue270FixPreviousManifests();
    const auto restoreRegistry = qScopeGuard([&] { ProviderRegistry::instance().load(root, previous); });
    issue270FixInstallProvider(root, previous, provider, false, true);
    auto &music = engine.app->music;
    auto &player = music.player;
    music.provider = music.api.provider = provider;
    music.uid = QStringLiteral("42");
    music.likedIDs = QJsonArray{};
    music.writeLoading = false;
    music.status.clear();
    qInfo().noquote() << "issue270-fix like fixture: registryContains=" << ProviderRegistry::instance().contains(provider)
                      << "likeCapability=" << ProviderRegistry::instance().descriptor(provider).value(QStringLiteral("capabilities")).toObject().value(QStringLiteral("mutations")).toObject().value(QStringLiteral("likeSong")).toBool()
                      << "canMutateLike=" << music.canMutate(QStringLiteral("/like"))
                      << "uid=" << music.uid << "status=" << music.status;
    int mutateCalls = 0;
    QList<QString> routes;
    engine.host.fixture = [&](const QString &route, const QJsonObject &) -> QJsonObject {
        routes.append(route);
        if (route.endsWith(QStringLiteral("/mutate"))) ++mutateCalls;
        return QJsonObject{{"body", QJsonObject{{"code", 200}, {"value", QJsonObject{}}}}};
    };
    const QJsonObject track1 = issue270FixTrack(provider, QStringLiteral("like-1"), QStringLiteral("Like Fixture One"));
    const QJsonObject track2 = issue270FixTrack(provider, QStringLiteral("like-2"), QStringLiteral("Like Fixture Two"));
    player.queue.replace(QJsonArray{track1, track2}, track1);
    player.current = track1;
    player.loading = false;
    player.failed = false;
    player.state = issue270FixPlaybackState(9000.0, true);
    emit player.changed();

    QWindow mainWindow;
    mainWindow.resize(800, 600);
    mainWindow.show();
    issue270FixPump(40);
    DesktopMiniPlayer mini(&mainWindow, &engine);
    mini.setAttribute(Qt::WA_DontShowOnScreen, true);
    auto *like = mini.findChild<QAbstractButton *>(QStringLiteral("miniLikeButton"));
    if (!like) {
        issue270FixExpect(false, QStringLiteral("找不到 miniLikeButton"), ok);
        QGuiApplication::setQuitOnLastWindowClosed(originalQuit);
        return false;
    }
    issue270FixExpect(mini.enterMini(), QStringLiteral("進入 Mini 以測 Apple 回饋"), ok);
    issue270FixPump(50);
    qInfo().noquote() << "issue270-fix like button state: enabled=" << like->isEnabled()
                      << "tooltip=" << like->toolTip() << "musicStatus=" << music.status
                      << "writeLoading=" << music.writeLoading << "canMutate=" << music.canMutate(QStringLiteral("/like"));
    issue270FixExpect(like->isEnabled(), QStringLiteral("合成 provider 的喜歡按鈕可用"), ok);

    like->click();
    const bool writingAfterClick = music.writeLoading;
    const QString guidance = QStringLiteral("已设为喜爱，请在 Apple Music 中取消");
    emit music.favoriteFeedback(guidance);
    issue270FixPump(120);
    const QString guidanceAccessible = mini.accessibleDescription();
    const QString guidanceTooltip = mini.toolTip();
    qInfo().noquote() << "issue270-fix apple guidance: writingAfterClick=" << writingAfterClick
                      << "writeLoadingNow=" << music.writeLoading << "mutateCalls=" << mutateCalls
                      << "musicStatus=" << music.status;
    qInfo().noquote() << "issue270-fix apple guidance visible: accessible=" << guidanceAccessible;
    qInfo().noquote() << "issue270-fix apple guidance tooltip: " << guidanceTooltip;
    issue270FixExpect(writingAfterClick && mutateCalls >= 1,
                      QStringLiteral("點擊喜歡進入 async mutate 流程：writeLoadingAfterClick=%1 mutateCalls=%2").arg(writingAfterClick).arg(mutateCalls), ok);
    issue270FixExpect(guidanceAccessible.contains(guidance) || guidanceTooltip.contains(guidance),
                      QStringLiteral("Apple guidance 在 Mini 可見不被靜默吞：accessible=%1 tooltip=%2").arg(guidanceAccessible, guidanceTooltip), ok);

    // Second track with an async failure/guidance message.
    issue270FixPump(40);
    player.current = track2;
    emit player.changed();
    issue270FixPump(30);
    issue270FixExpect(like->isEnabled(), QStringLiteral("第二首喜歡按鈕可用"), ok);
    const int mutateBeforeSecond = mutateCalls;
    like->click();
    const bool writingSecond = music.writeLoading;
    const QString failure = QStringLiteral("Apple Music 同步失敗：HTTP 401");
    emit music.favoriteFeedback(failure);
    issue270FixPump(120);
    const QString failureAccessible = mini.accessibleDescription();
    const QString failureTooltip = mini.toolTip();
    qInfo().noquote() << "issue270-fix apple failure: writingAfterClick=" << writingSecond
                      << "writeLoadingNow=" << music.writeLoading << "mutateDelta=" << (mutateCalls - mutateBeforeSecond)
                      << "musicStatus=" << music.status;
    qInfo().noquote() << "issue270-fix apple failure visible: accessible=" << failureAccessible;
    qInfo().noquote() << "issue270-fix apple failure tooltip: " << failureTooltip;
    issue270FixExpect(writingSecond && mutateCalls > mutateBeforeSecond,
                      QStringLiteral("第二首點擊喜歡進入 async mutate：writeLoading=%1 mutateDelta=%2").arg(writingSecond).arg(mutateCalls - mutateBeforeSecond), ok);
    issue270FixExpect(failureAccessible.contains(failure) || failureTooltip.contains(failure),
                      QStringLiteral("Apple failure 在 Mini 可見不被靜默吞：accessible=%1 tooltip=%2").arg(failureAccessible, failureTooltip), ok);

    if (mini.isActive()) mini.leaveMini();
    QGuiApplication::setQuitOnLastWindowClosed(originalQuit);
    return ok;
}

// R270-11: Apple unlike completion signal (`已取消喜爱`) must respect songLiked tri-state.
static bool checkIssue270FixAppleUnlikeFeedback(const QString &root) {
    bool ok = true;
    const bool originalQuit = QGuiApplication::quitOnLastWindowClosed();
    const QString provider = QStringLiteral("issue270-fix-like-unlike");
    Engine engine(root, true);
    issue270FixPump(140);
    const QJsonArray previous = issue270FixPreviousManifests();
    const auto restoreRegistry = qScopeGuard([&] { ProviderRegistry::instance().load(root, previous); });
    issue270FixInstallProvider(root, previous, provider, false, true);
    auto &music = engine.app->music;
    auto &player = music.player;
    music.provider = music.api.provider = provider;
    music.uid = QStringLiteral("42");
    music.writeLoading = false;
    music.status.clear();
    music.subscriptionStates.clear();
    music.clearLikedIDs();
    const QJsonObject track = issue270FixTrack(provider, QStringLiteral("unlike-1"), QStringLiteral("Unlike Fixture"));
    player.queue.replace(QJsonArray{track}, track);
    player.current = track;
    player.loading = false;
    player.failed = false;
    player.state = issue270FixPlaybackState(9000.0, true);
    emit player.changed();

    QWindow mainWindow;
    mainWindow.resize(800, 600);
    mainWindow.show();
    issue270FixPump(40);
    DesktopMiniPlayer mini(&mainWindow, &engine);
    mini.setAttribute(Qt::WA_DontShowOnScreen, true);
    auto *like = mini.findChild<QAbstractButton *>(QStringLiteral("miniLikeButton"));
    if (!like) {
        issue270FixExpect(false, QStringLiteral("找不到 miniLikeButton"), ok);
        QGuiApplication::setQuitOnLastWindowClosed(originalQuit);
        return false;
    }
    issue270FixExpect(mini.enterMini(), QStringLiteral("進入 Mini 以測 R270-11 取消喜愛完成回饋"), ok);
    issue270FixPump(50);
    const auto trackKey = issue270FixGet(Issue270FixMiniTrackKeyTag{});
    const auto likeTrackKey = issue270FixGet(Issue270FixMiniLikeTrackKeyTag{});
    const auto likeInFlight = issue270FixGet(Issue270FixMiniLikeInFlightTag{});
    const auto feedback = issue270FixGet(Issue270FixMiniFeedbackTag{});
    const auto status = issue270FixGet(Issue270FixMiniStatusTag{});
    issue270FixExpect(!(mini.*trackKey).isEmpty(), QStringLiteral("Mini m_trackKey 已建立：%1").arg(mini.*trackKey), ok);

    auto armInFlight = [&]() {
        mini.setProperty("_rhineMiniLikeGeneration", mini.property("_rhineMiniLikeGeneration").toULongLong() + 1);
        mini.setProperty("_rhineMiniLikeChanged", true);
        mini.setProperty("_rhineMiniLikeCompletion", false);
        mini.setProperty("_rhineMiniLikeCall", false);
        (mini.*likeInFlight) = true;
        (mini.*likeTrackKey) = (mini.*trackKey);
        music.writeLoading = false;
    };
    auto seedFeedback = [&](const QString &text) {
        armInFlight();
        emit music.favoriteFeedback(text);
        issue270FixPump(40);
    };
    auto armCompleted = [&]() {
        mini.setProperty("_rhineMiniLikeCompletion", true);
        mini.setProperty("_rhineMiniLikeCall", false);
        music.writeLoading = false;
    };

    // Case 1: songLiked=false -> unlike completion feedback is accepted and clears in-flight.
    music.replaceLikedIDs(QJsonArray{});
    const std::optional<bool> likedFalse = music.songLiked(player.current);
    issue270FixExpect(likedFalse.has_value() && !*likedFalse,
                      QStringLiteral("songLiked 三態準備 false：hasValue=%1 value=%2").arg(likedFalse.has_value()).arg(likedFalse ? *likedFalse : false), ok);
    seedFeedback(QStringLiteral("舊回饋｜等待取消喜愛"));
    issue270FixExpect((mini.*feedback) == QStringLiteral("舊回饋｜等待取消喜愛"), QStringLiteral("R270-11 false 前置回饋已顯示"), ok);
    armCompleted();
    const bool falseInFlightBefore = (mini.*likeInFlight);
    const bool falseKeyMatches = (mini.*likeTrackKey) == (mini.*trackKey);
    const bool falseCompletionBefore = mini.property("_rhineMiniLikeCompletion").toBool();
    const bool falseCallBefore = mini.property("_rhineMiniLikeCall").toBool();
    const bool falseWritingBefore = music.writeLoading;
    qInfo().noquote() << "issue270-fix-11 false precondition: inFlight=" << falseInFlightBefore
                      << "keyMatches=" << falseKeyMatches << "completion=" << falseCompletionBefore
                      << "call=" << falseCallBefore << "writeLoading=" << falseWritingBefore
                      << "liked=" << (likedFalse.has_value() ? (*likedFalse ? "true" : "false") : "nullopt");
    issue270FixExpect(falseInFlightBefore && falseKeyMatches && falseCompletionBefore && !falseCallBefore && !falseWritingBefore,
                      QStringLiteral("R270-11 completed 非同步前提：m_likeInFlight=true m_likeTrackKey==m_trackKey LikeCompletion=true LikeCall=false writeLoading=false"), ok);
    emit music.favoriteFeedback(QStringLiteral("已取消喜爱"));
    issue270FixPump(80);
    const QString accessibleFalse = mini.accessibleDescription();
    const QString tooltipFalse = mini.toolTip();
    qInfo().noquote() << "issue270-fix-11 false result: feedback=" << (mini.*feedback) << "status=" << (mini.*status)
                      << "writing=" << music.writeLoading << "accessible=" << accessibleFalse;
    issue270FixExpect((mini.*feedback) == QStringLiteral("已取消喜爱") || accessibleFalse.contains(QStringLiteral("已取消喜爱")) || tooltipFalse.contains(QStringLiteral("已取消喜爱")),
                      QStringLiteral("songLiked=false 時「已取消喜爱」被接受並顯示：accessible=%1 tooltip=%2").arg(accessibleFalse, tooltipFalse), ok);
    issue270FixExpect(!(mini.*likeInFlight) && !mini.property("_rhineMiniLikeCompletion").toBool(),
                      QStringLiteral("songLiked=false 完成後 m_likeInFlight 與 LikeCompletion 清除：inFlight=%1 completion=%2").arg(mini.*likeInFlight).arg(mini.property("_rhineMiniLikeCompletion").toBool()), ok);

    // Case 2: songLiked=true -> unlike completion is rejected, existing feedback preserved.
    music.replaceLikedIDs(QJsonArray{track.value(QStringLiteral("id")).toString()});
    const std::optional<bool> likedTrue = music.songLiked(player.current);
    issue270FixExpect(likedTrue.has_value() && *likedTrue,
                      QStringLiteral("songLiked 三態準備 true：hasValue=%1 value=%2").arg(likedTrue.has_value()).arg(likedTrue ? *likedTrue : false), ok);
    const QString keepTrue = QStringLiteral("保留回饋｜liked=true 不接受取消喜愛");
    seedFeedback(keepTrue);
    armCompleted();
    emit music.favoriteFeedback(QStringLiteral("已取消喜爱"));
    issue270FixPump(80);
    const QString accessibleTrue = mini.accessibleDescription();
    const QString tooltipTrue = mini.toolTip();
    qInfo().noquote() << "issue270-fix-11 true rejected: feedback=" << (mini.*feedback) << "inFlight=" << (mini.*likeInFlight)
                      << "completion=" << mini.property("_rhineMiniLikeCompletion").toBool() << "accessible=" << accessibleTrue;
    issue270FixExpect((mini.*feedback) == keepTrue && accessibleTrue.contains(keepTrue) && tooltipTrue.contains(keepTrue) &&
                      !accessibleTrue.contains(QStringLiteral("已取消喜爱")) && !tooltipTrue.contains(QStringLiteral("已取消喜爱")),
                      QStringLiteral("songLiked=true 時「已取消喜爱」被丟棄且舊回饋保留：accessible=%1 tooltip=%2").arg(accessibleTrue, tooltipTrue), ok);
    issue270FixExpect((mini.*likeInFlight) && mini.property("_rhineMiniLikeCompletion").toBool(),
                      QStringLiteral("songLiked=true 丟棄後仍保留 in-flight/completion：inFlight=%1 completion=%2").arg(mini.*likeInFlight).arg(mini.property("_rhineMiniLikeCompletion").toBool()), ok);

    // Case 3: songLiked=nullopt -> unlike completion is rejected, existing feedback preserved.
    music.clearLikedIDs();
    const std::optional<bool> likedUnknown = music.songLiked(player.current);
    issue270FixExpect(!likedUnknown.has_value(), QStringLiteral("songLiked 三態準備 nullopt：hasValue=%1").arg(likedUnknown.has_value()), ok);
    const QString keepUnknown = QStringLiteral("保留回饋｜liked=nullopt 不接受取消喜愛");
    seedFeedback(keepUnknown);
    armCompleted();
    emit music.favoriteFeedback(QStringLiteral("已取消喜爱"));
    issue270FixPump(80);
    const QString accessibleUnknown = mini.accessibleDescription();
    const QString tooltipUnknown = mini.toolTip();
    qInfo().noquote() << "issue270-fix-11 nullopt rejected: feedback=" << (mini.*feedback) << "inFlight=" << (mini.*likeInFlight)
                      << "completion=" << mini.property("_rhineMiniLikeCompletion").toBool() << "accessible=" << accessibleUnknown;
    issue270FixExpect((mini.*feedback) == keepUnknown && accessibleUnknown.contains(keepUnknown) && tooltipUnknown.contains(keepUnknown) &&
                      !accessibleUnknown.contains(QStringLiteral("已取消喜爱")) && !tooltipUnknown.contains(QStringLiteral("已取消喜爱")),
                      QStringLiteral("songLiked=nullopt 時「已取消喜爱」被丟棄且舊回饋保留：accessible=%1 tooltip=%2").arg(accessibleUnknown, tooltipUnknown), ok);
    issue270FixExpect((mini.*likeInFlight) && mini.property("_rhineMiniLikeCompletion").toBool(),
                      QStringLiteral("songLiked=nullopt 丟棄後仍保留 in-flight/completion：inFlight=%1 completion=%2").arg(mini.*likeInFlight).arg(mini.property("_rhineMiniLikeCompletion").toBool()), ok);

    // Case 4: original `已设为喜爱` whitelist accepts only when songLiked=true and clears state.
    music.replaceLikedIDs(QJsonArray{track.value(QStringLiteral("id")).toString()});
    const std::optional<bool> likedForSet = music.songLiked(player.current);
    issue270FixExpect(likedForSet.has_value() && *likedForSet, QStringLiteral("已設為喜愛前提 songLiked=true"), ok);
    seedFeedback(QStringLiteral("舊回饋｜等待已設為喜愛"));
    armCompleted();
    emit music.favoriteFeedback(QStringLiteral("已设为喜爱"));
    issue270FixPump(80);
    const QString accessibleSet = mini.accessibleDescription();
    const QString tooltipSet = mini.toolTip();
    qInfo().noquote() << "issue270-fix-11 set accepted: feedback=" << (mini.*feedback) << "inFlight=" << (mini.*likeInFlight) << "accessible=" << accessibleSet;
    issue270FixExpect((mini.*feedback) == QStringLiteral("已设为喜爱") && (accessibleSet.contains(QStringLiteral("已设为喜爱")) || tooltipSet.contains(QStringLiteral("已设为喜爱"))),
                      QStringLiteral("原「已设为喜爱」在 songLiked=true 仍被接受顯示：accessible=%1 tooltip=%2").arg(accessibleSet, tooltipSet), ok);
    issue270FixExpect(!(mini.*likeInFlight) && !mini.property("_rhineMiniLikeCompletion").toBool(),
                      QStringLiteral("「已设为喜爱」完成後清除 in-flight/completion"), ok);

    // Case 5: original `已设为喜爱` rejection guard remains intact when songLiked=false.
    music.replaceLikedIDs(QJsonArray{});
    const std::optional<bool> likedSetFalse = music.songLiked(player.current);
    issue270FixExpect(likedSetFalse.has_value() && !*likedSetFalse, QStringLiteral("已設為喜愛拒絕前提 songLiked=false"), ok);
    const QString keepSetFalse = QStringLiteral("保留回饋｜liked=false 不接受已設為喜愛");
    seedFeedback(keepSetFalse);
    armCompleted();
    emit music.favoriteFeedback(QStringLiteral("已设为喜爱"));
    issue270FixPump(80);
    const QString accessibleSetFalse = mini.accessibleDescription();
    const QString tooltipSetFalse = mini.toolTip();
    issue270FixExpect((mini.*feedback) == keepSetFalse && accessibleSetFalse.contains(keepSetFalse) && tooltipSetFalse.contains(keepSetFalse) &&
                      !accessibleSetFalse.contains(QStringLiteral("已设为喜爱")) && !tooltipSetFalse.contains(QStringLiteral("已设为喜爱")),
                      QStringLiteral("「已设为喜爱」在 songLiked=false 仍被丟棄：accessible=%1 tooltip=%2").arg(accessibleSetFalse, tooltipSetFalse), ok);
    issue270FixExpect((mini.*likeInFlight) && mini.property("_rhineMiniLikeCompletion").toBool(),
                      QStringLiteral("「已设为喜爱」false 丟棄後仍保留 in-flight/completion"), ok);

    // Case 6: original `message == music.status` acceptance and mismatch rejection.
    music.clearLikedIDs();
    const QString statusMessage = QStringLiteral("同步回饋｜message equals music.status");
    music.status = statusMessage;
    seedFeedback(QStringLiteral("舊回饋｜狀態比對前"));
    armCompleted();
    emit music.favoriteFeedback(statusMessage);
    issue270FixPump(80);
    const QString accessibleStatus = mini.accessibleDescription();
    const QString tooltipStatus = mini.toolTip();
    qInfo().noquote() << "issue270-fix-11 status accepted: feedback=" << (mini.*feedback) << "musicStatus=" << music.status
                      << "inFlight=" << (mini.*likeInFlight) << "accessible=" << accessibleStatus;
    issue270FixExpect((mini.*feedback) == statusMessage && (accessibleStatus.contains(statusMessage) || tooltipStatus.contains(statusMessage)),
                      QStringLiteral("message == music.status 在 completed 路徑仍被接受顯示：accessible=%1 tooltip=%2").arg(accessibleStatus, tooltipStatus), ok);
    issue270FixExpect(!(mini.*likeInFlight) && !mini.property("_rhineMiniLikeCompletion").toBool(),
                      QStringLiteral("message == music.status 完成後清除 in-flight/completion"), ok);

    const QString keepMismatch = QStringLiteral("保留回饋｜不相符狀態不覆蓋");
    seedFeedback(keepMismatch);
    armCompleted();
    emit music.favoriteFeedback(QStringLiteral("任意非狀態回饋"));
    issue270FixPump(80);
    const QString accessibleMismatch = mini.accessibleDescription();
    const QString tooltipMismatch = mini.toolTip();
    issue270FixExpect((mini.*feedback) == keepMismatch && accessibleMismatch.contains(keepMismatch) && tooltipMismatch.contains(keepMismatch) &&
                      !accessibleMismatch.contains(QStringLiteral("任意非狀態回饋")) && !tooltipMismatch.contains(QStringLiteral("任意非狀態回饋")),
                      QStringLiteral("message != music.status 仍被丟棄且舊回饋保留：accessible=%1 tooltip=%2").arg(accessibleMismatch, tooltipMismatch), ok);
    issue270FixExpect((mini.*likeInFlight) && mini.property("_rhineMiniLikeCompletion").toBool(),
                      QStringLiteral("message != music.status 丟棄後仍保留 in-flight/completion"), ok);

    if (mini.isActive()) mini.leaveMini();
    issue270FixPump(40);
    QGuiApplication::setQuitOnLastWindowClosed(originalQuit);
    return ok;
}

// R270-06: MvWindow's WindowChrome must either wire the mini action or hide the dead button.
static bool checkIssue270FixMvWindowQml(const QString &root) {
    bool ok = true;
    QStringList candidates;
    const QDir sourceDir = QFileInfo(QString::fromUtf8(__FILE__)).absoluteDir();
    candidates << sourceDir.filePath(QStringLiteral("../qml/MvWindow.qml"));
    candidates << QDir(root).filePath(QStringLiteral("Qt/qml/MvWindow.qml"));
    candidates << QDir(root).filePath(QStringLiteral("qml/MvWindow.qml"));
    candidates << QStringLiteral("V:/Rhine-PR270-test/Qt/qml/MvWindow.qml");
    QString chosen;
    QByteArray bytes;
    for (const QString &candidate : candidates) {
        QFile file(candidate);
        if (file.open(QIODevice::ReadOnly)) {
            bytes = file.readAll();
            chosen = QFileInfo(candidate).canonicalFilePath();
            if (chosen.isEmpty()) chosen = candidate;
            break;
        }
    }
    issue270FixExpect(!bytes.isEmpty(), QStringLiteral("找到 MvWindow.qml：%1").arg(chosen), ok);
    if (bytes.isEmpty()) return false;
    const QString text = QString::fromUtf8(bytes);
    const int start = text.indexOf(QStringLiteral("WindowChrome"));
    int end = -1;
    int open = -1;
    if (start >= 0) {
        open = text.indexOf(QLatin1Char('{'), start);
        if (open >= 0) {
            int depth = 0;
            for (int i = open; i < text.size(); ++i) {
                const QChar ch = text.at(i);
                if (ch == QLatin1Char('{')) ++depth;
                else if (ch == QLatin1Char('}')) {
                    --depth;
                    if (depth == 0) { end = i; break; }
                }
            }
        }
    }
    const QString block = end > start ? text.mid(start, end - start + 1) : QString();
    const QString compact = block.simplified();
    qInfo().noquote() << "issue270-fix MvWindow WindowChrome block:" << compact.left(420);
    QString lower = block.toLower();
    // Minimize/spacing tokens are unrelated to Mini Player; strip them before matching.
    lower.remove(QStringLiteral("minimiz"));
    const bool hasHandling = lower.contains(QStringLiteral("mini"));
    issue270FixExpect(start >= 0 && open >= 0 && end > open,
                      QStringLiteral("解析到 WindowChrome 區塊（start=%1 open=%2 end=%3）").arg(start).arg(open).arg(end), ok);
    issue270FixExpect(hasHandling,
                      QStringLiteral("MvWindow 的 WindowChrome 已接線或隱藏 mini 按鈕（不得留下 dead button）"), ok);
    return ok;
}

// R270-08: archive spine timer must stop/skip while hidden or during Mini, then resume when visible.
static bool checkIssue270FixEngineArchive(const QString &root) {
    bool ok = true;
    const auto expect = [&ok](bool condition, const QString &message) { return issue270FixExpect(condition, message, ok); };
    const bool originalQuit = QGuiApplication::quitOnLastWindowClosed();
    Engine engine(root, true);
    QTimer &archiveTimer = engine.*issue270FixGet(Issue270FixArchiveTimerTag{});
    int timeouts = 0;
    QObject::connect(&archiveTimer, &QTimer::timeout, &engine, [&timeouts] { ++timeouts; });
    issue270FixPump(160);
    qInfo().noquote() << "issue270-fix archive initial settle: timeouts=" << timeouts << "active=" << archiveTimer.isActive();

    const auto resetCovers = [&] { emit engine.host.coverCacheCleared(); };
    const auto waitQuiet = [&]() { issue270FixPump(120); };

    // Visible baseline: existing visible scheduling should still work after the guard fix.
    expect(engine.performance().value("visible").toBool(), QStringLiteral("Engine 起始 visible=true"));
    timeouts = 0;
    resetCovers();
    waitQuiet();
    qInfo().noquote() << "issue270-fix archive visible reset: timeouts=" << timeouts << "active=" << archiveTimer.isActive();
    expect(timeouts >= 1, QStringLiteral("可見狀態下 coverCacheCleared 重新調度 archive timer：timeouts=%1").arg(timeouts));

    // Already scheduled while visible, then hidden before event loop runs: must be cancelled.
    waitQuiet();
    timeouts = 0;
    resetCovers();
    const bool scheduledBeforeHide = archiveTimer.isActive();
    engine.setVisible(false);
    const bool activeAfterHide = archiveTimer.isActive();
    waitQuiet();
    qInfo().noquote() << "issue270-fix archive hide pending: scheduledBeforeHide=" << scheduledBeforeHide
                      << "activeAfterHide=" << activeAfterHide << "timeouts=" << timeouts;
    expect(activeAfterHide == false && timeouts == 0,
           QStringLiteral("setVisible(false) 停止已排程的 archive timer：activeAfterHide=%1 timeouts=%2").arg(activeAfterHide).arg(timeouts));

    // Hidden reset must not schedule or run anything.
    timeouts = 0;
    resetCovers();
    waitQuiet();
    qInfo().noquote() << "issue270-fix archive hidden reset: timeouts=" << timeouts << "active=" << archiveTimer.isActive();
    expect(timeouts == 0 && !archiveTimer.isActive(),
           QStringLiteral("隱藏時 coverCacheCleared 不啟動 archive 工作：timeouts=%1 active=%2").arg(timeouts).arg(archiveTimer.isActive()));

    // Real Mini state: engine invisible + miniPlayerActive.
    engine.setVisible(true);
    issue270FixPump(80);
    engine.setVisible(false);
    engine.setMiniPlayerActive(true);
    timeouts = 0;
    resetCovers();
    waitQuiet();
    qInfo().noquote() << "issue270-fix archive mini reset: timeouts=" << timeouts << "active=" << archiveTimer.isActive();
    expect(timeouts == 0 && !archiveTimer.isActive(),
           QStringLiteral("Mini 期間 coverCacheCleared 不啟動 archive 工作：timeouts=%1 active=%2").arg(timeouts).arg(archiveTimer.isActive()));

    // Pending timer scheduled while visible must be cancelled when Mini becomes active.
    engine.setMiniPlayerActive(false);
    engine.setVisible(true);
    issue270FixPump(80);
    waitQuiet();
    timeouts = 0;
    resetCovers();
    const bool scheduledBeforeMini = archiveTimer.isActive();
    engine.setVisible(false);
    engine.setMiniPlayerActive(true);
    const bool activeAfterMini = archiveTimer.isActive();
    waitQuiet();
    qInfo().noquote() << "issue270-fix archive mini pending: scheduledBeforeMini=" << scheduledBeforeMini
                      << "activeAfterMini=" << activeAfterMini << "timeouts=" << timeouts;
    expect(scheduledBeforeMini && !activeAfterMini && timeouts == 0,
           QStringLiteral("進入 Mini 時取消已排程的 archive timer 且不觸發：scheduled=%1 activeAfter=%2 timeouts=%3")
               .arg(scheduledBeforeMini).arg(activeAfterMini).arg(timeouts));
    timeouts = 0;
    resetCovers();
    waitQuiet();
    qInfo().noquote() << "issue270-fix archive mini steady reset: timeouts=" << timeouts << "active=" << archiveTimer.isActive();
    expect(timeouts == 0 && !archiveTimer.isActive(),
           QStringLiteral("Mini 持續期間 archive 不啟動 timeout：timeouts=%1 active=%2").arg(timeouts).arg(archiveTimer.isActive()));

    // Leave mini and return visible: scheduling must work again.
    engine.setMiniPlayerActive(false);
    engine.setVisible(true);
    issue270FixPump(80);
    timeouts = 0;
    resetCovers();
    waitQuiet();
    qInfo().noquote() << "issue270-fix archive visible after mini: timeouts=" << timeouts << "active=" << archiveTimer.isActive();
    expect(timeouts >= 1, QStringLiteral("離開 Mini 回可見後 coverCacheCleared 重新調度 archive timer：timeouts=%1").arg(timeouts));

    // Directly assert visibility/mini flags remain intact after lifecycle.
    expect(engine.performance().value("visible").toBool() && !engine.performance().value("miniPlayerActive").toBool(),
           QStringLiteral("Engine 最終狀態 visible=true miniPlayerActive=false"));
    QGuiApplication::setQuitOnLastWindowClosed(originalQuit);
    return ok;
}

// R270-09: player.changed without state changes must not cause full refresh/update storm; real changes still update.
static bool checkIssue270FixMiniRefreshPerf(const QString &root) {
    bool ok = true;
    const auto expect = [&ok](bool condition, const QString &message) { return issue270FixExpect(condition, message, ok); };
    const bool originalQuit = QGuiApplication::quitOnLastWindowClosed();
    Engine engine(root, true);
    auto &music = engine.app->music;
    auto &player = music.player;
    music.provider = QStringLiteral("local");
    music.api.provider = QStringLiteral("local");
    music.providerVariant.clear();
    const QJsonObject track = issue270FixTrack(QStringLiteral("local"), QStringLiteral("refresh-1"), QStringLiteral("Refresh Fixture"));
    player.queue.replace(QJsonArray{track}, track);
    player.current = track;
    player.loading = false;
    player.failed = false;
    player.state = issue270FixPlaybackState(15000.0, true);
    emit player.changed();

    QWindow mainWindow;
    mainWindow.resize(800, 600);
    mainWindow.show();
    issue270FixPump(40);
    DesktopMiniPlayer mini(&mainWindow, &engine);
    mini.setAttribute(Qt::WA_DontShowOnScreen, true);
    Issue270FixUpdateCounter counter;
    mini.installEventFilter(&counter);
    expect(mini.enterMini(), QStringLiteral("進入 Mini 以測 refresh 高頻門檻"));
    issue270FixPump(120);
    // Let setup paints settle, then clear counters.
    counter.updateRequests = 0;
    counter.paints = 0;
    constexpr int kSignals = 40;
    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < kSignals; ++i) {
        emit player.changed();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    const qint64 unchangedNs = timer.nsecsElapsed();
    const int unchangedUpdates = counter.updateRequests;
    const int unchangedPaints = counter.paints;
    qInfo().noquote() << "issue270-fix refresh unchanged: signals=" << kSignals
                      << "UpdateRequest=" << unchangedUpdates << "Paint=" << unchangedPaints
                      << "elapsedUs=" << (unchangedNs / 1000) << "perSignalUs=" << (double(unchangedNs) / 1000.0 / kSignals);
    expect(unchangedUpdates <= 2,
           QStringLiteral("40 次無狀態變化 player.changed 不造成每訊號 update 風暴：UpdateRequest=%1（門檻 <=2）").arg(unchangedUpdates));

    player.state = issue270FixPlaybackState(75000.0, true);
    const int updatesBeforeChange = counter.updateRequests;
    const int paintsBeforeChange = counter.paints;
    emit player.changed();
    issue270FixPump(60);
    const int changedUpdates = counter.updateRequests - updatesBeforeChange;
    const int changedPaints = counter.paints - paintsBeforeChange;
    const QString descriptionAfter = mini.accessibleDescription();
    const QString tooltipAfter = mini.toolTip();
    qInfo().noquote() << "issue270-fix refresh changed: UpdateRequestDelta=" << changedUpdates << "PaintDelta=" << changedPaints;
    qInfo().noquote() << "issue270-fix refresh changed accessible:" << descriptionAfter;
    expect(descriptionAfter.contains(QStringLiteral("01:15")) && tooltipAfter.contains(QStringLiteral("01:15")),
           QStringLiteral("有狀態變化時及時刷新：accessible/tooltip 含 01:15"));
    expect(changedUpdates > 0 || changedPaints > 0,
           QStringLiteral("有狀態變化時觸發重繪：UpdateRequestDelta=%1 PaintDelta=%2").arg(changedUpdates).arg(changedPaints));
    mini.removeEventFilter(&counter);
    if (mini.isActive()) mini.leaveMini();
    QGuiApplication::setQuitOnLastWindowClosed(originalQuit);
    return ok;
}

// R270-04: 64+ distinct size/theme frost textures including three 4K cases; RSS must converge/bound.
static bool checkIssue270FixFrostPerf(const QString &root) {
    bool ok = true;
    const auto expect = [&ok](bool condition, const QString &message) { return issue270FixExpect(condition, message, ok); };
    const bool originalQuit = QGuiApplication::quitOnLastWindowClosed();
    Engine engine(root, true);
    auto &music = engine.app->music;
    auto &player = music.player;
    music.provider = QStringLiteral("local");
    music.api.provider = QStringLiteral("local");
    music.providerVariant.clear();
    const QJsonObject track = issue270FixTrack(QStringLiteral("local"), QStringLiteral("frost-1"), QStringLiteral("Frost Fixture"));
    player.queue.replace(QJsonArray{track}, track);
    player.current = track;
    player.loading = false;
    player.failed = false;
    player.state = issue270FixPlaybackState(15000.0, true);
    emit player.changed();

    const auto preferenceRead = [&](const QString &key) {
        const bool wasOffline = engine.host.offline;
        engine.host.offline = false;
        const QString value = engine.host.preference(key);
        engine.host.offline = wasOffline;
        return value;
    };
    const QString originalTheme = preferenceRead(QStringLiteral("theme"));
    const QString originalCase = preferenceRead(QStringLiteral("case-appearance"));
    const auto chooseAppearance = [&](const QString &theme, const QString &caseAppearance) {
        const bool wasOffline = engine.host.offline;
        engine.host.offline = false;
        engine.host.setPreference(QStringLiteral("theme"), theme);
        engine.host.setPreference(QStringLiteral("case-appearance"), caseAppearance);
        engine.host.offline = wasOffline;
        // Do not pump here: queued paints would pre-generate the next appearance's textures
        // and turn the timed first grab into a cache hit.
    };
    const auto restorePreferences = qScopeGuard([&] {
        chooseAppearance(originalTheme, originalCase);
    });

    QWindow mainWindow;
    mainWindow.resize(800, 600);
    mainWindow.show();
    issue270FixPump(40);
    DesktopMiniPlayer mini(&mainWindow, &engine);
    mini.setAttribute(Qt::WA_DontShowOnScreen, true);
    expect(mini.enterMini(), QStringLiteral("進入 Mini 以測 frost 記憶體"));
    issue270FixPump(80);
    const QImage initialFrame = mini.grab().toImage();
    qInfo().noquote() << "issue270-fix frost environment: platform=" << QGuiApplication::platformName()
                      << "initialSize=" << initialFrame.size() << "screens=" << QGuiApplication::screens().size();

    const qint64 baseRss = readProcessMetrics().residentBytes;
    qint64 peakRss = baseRss;
    qint64 endRss = baseRss;
    double totalMs = 0.0;
    double max4kFirstMs = 0.0;
    double max4kRepaintMs = 0.0;
    int framesMeasured = 0;
    int fourKCount = 0;
    QSet<QString> distinct;
    const struct { const char *theme; const char *caseName; } appearances[] = {
        {"dark", "glass"}, {"dark", "classic"}, {"light", "classic"}
    };
    for (int a = 0; a < 3; ++a) {
        chooseAppearance(QString::fromLatin1(appearances[a].theme), QString::fromLatin1(appearances[a].caseName));
        for (int i = 0; i < 21; ++i) {
            const int w = 320 + ((i * 53 + a * 17) % 780);
            const int h = 64 + ((i * 29 + a * 11) % 260);
            mini.resize(w, h);
            QImage frame;
            QElapsedTimer stage;
            stage.start();
            frame = mini.grab().toImage();
            const double firstMs = double(stage.nsecsElapsed()) / 1e6;
            const QSize actual = frame.size();
            frame = QImage();
            stage.restart();
            frame = mini.grab().toImage();
            const double repaintMs = double(stage.nsecsElapsed()) / 1e6;
            frame = QImage();
            totalMs += firstMs + repaintMs;
            ++framesMeasured;
            distinct.insert(QStringLiteral("%1:%2x%3").arg(a).arg(actual.width()).arg(actual.height()));
            const qint64 rss = readProcessMetrics().residentBytes;
            if (rss > peakRss) peakRss = rss;
            endRss = rss;
            if (i == 0 && a == 0) {
                qInfo().noquote() << "issue270-fix frost first sample: requested=" << QSize(w, h) << "actual=" << actual
                                  << "firstMs=" << firstMs << "repaintMs=" << repaintMs << "rss=" << issue270FixMiB(rss);
            }
        }
        const int w4k = 3840 + a;
        const int h4k = 2160 + a;
        mini.resize(w4k, h4k);
        QImage frame;
        QElapsedTimer stage;
        stage.start();
        frame = mini.grab().toImage();
        const double firstMs = double(stage.nsecsElapsed()) / 1e6;
        const QSize actual = frame.size();
        frame = QImage();
        stage.restart();
        frame = mini.grab().toImage();
        const double repaintMs = double(stage.nsecsElapsed()) / 1e6;
        frame = QImage();
        ++fourKCount;
        ++framesMeasured;
        totalMs += firstMs + repaintMs;
        max4kFirstMs = qMax(max4kFirstMs, firstMs);
        max4kRepaintMs = qMax(max4kRepaintMs, repaintMs);
        distinct.insert(QStringLiteral("%1:%2x%3").arg(a).arg(actual.width()).arg(actual.height()));
        const qint64 rss = readProcessMetrics().residentBytes;
        if (rss > peakRss) peakRss = rss;
        endRss = rss;
        qInfo().noquote() << "issue270-fix frost 4K appearance=" << appearances[a].theme << "/" << appearances[a].caseName
                          << "requested=" << QSize(w4k, h4k) << "actual=" << actual
                          << "firstMs=" << QString::number(firstMs, 'f', 2) << "repaintMs=" << QString::number(repaintMs, 'f', 2)
                          << "rss=" << issue270FixMiB(rss);
        expect(actual == QSize(w4k, h4k),
               QStringLiteral("4K 尺寸實際建立 %1x%2（實測 %3x%4）").arg(w4k).arg(h4k).arg(actual.width()).arg(actual.height()));
    }
    const qint64 peakDelta = peakRss - baseRss;
    const qint64 endDelta = endRss - baseRss;
    const double peakMiB = double(peakDelta) / 1048576.0;
    const double endMiB = double(endDelta) / 1048576.0;
    const double kBudgetMiB = 100.0;
    qInfo().noquote() << "issue270-fix frost summary: distinct=" << distinct.size() << "frames=" << framesMeasured
                      << "fourK=" << fourKCount << "totalMs=" << QString::number(totalMs, 'f', 2)
                      << "max4kFirstMs=" << QString::number(max4kFirstMs, 'f', 2)
                      << "max4kRepaintMs=" << QString::number(max4kRepaintMs, 'f', 2);
    qInfo().noquote() << "issue270-fix frost memory: base=" << issue270FixMiB(baseRss)
                      << "peakDelta=" << issue270FixMiB(peakDelta) << "endDelta=" << issue270FixMiB(endDelta);
    expect(distinct.size() >= 64 && fourKCount == 3,
           QStringLiteral("覆蓋至少 64 組尺寸/主題且含 3 個 4K：distinct=%1 fourK=%2").arg(distinct.size()).arg(fourKCount));
    expect(baseRss > 0 && peakRss > 0,
           QStringLiteral("可取得行程 RSS：base=%1 peak=%2").arg(baseRss).arg(peakRss));
    expect(peakMiB <= kBudgetMiB,
           QStringLiteral("凍霜快取常駐記憶體有界：peakDelta=%1 MiB 預算 <= %2 MiB").arg(peakMiB, 0, 'f', 2).arg(kBudgetMiB, 0, 'f', 1));
    expect(max4kFirstMs <= 5000.0 && max4kRepaintMs <= 3000.0,
           QStringLiteral("4K 首幀/重繪成本可接受：first=%1ms repaint=%2ms")
               .arg(max4kFirstMs, 0, 'f', 2).arg(max4kRepaintMs, 0, 'f', 2));
    if (mini.isActive()) mini.leaveMini();
    QGuiApplication::setQuitOnLastWindowClosed(originalQuit);
    return ok;
}
