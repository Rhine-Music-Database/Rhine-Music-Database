#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>

namespace {
void issue270Pump(int milliseconds) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < milliseconds) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(4);
    }
}

QImage issue270Frame(DesktopMiniPlayer &mini) {
    return mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
}

QRect issue270LyricRect() { return QRect(68, 33, 126, 16); }

QJsonObject issue270Line(int startMs, const QString &text) {
    return QJsonObject{{QStringLiteral("startMs"), startMs}, {QStringLiteral("text"), text}};
}

QJsonObject issue270Document(const QString &language, const QJsonArray &lines, double offsetMs = 0.0) {
    QStringList plain;
    for (const auto &line : lines) plain.append(line.toObject().value(QStringLiteral("text")).toString());
    return QJsonObject{{QStringLiteral("version"), 1},
                       {QStringLiteral("timing"), QStringLiteral("line")},
                       {QStringLiteral("language"), language},
                       {QStringLiteral("offsetMs"), offsetMs},
                       {QStringLiteral("plainText"), plain.join(QLatin1Char('\n'))},
                       {QStringLiteral("lines"), lines}};
}
}

bool checkIssue270CompactLyrics(const QString &root) {
    bool ok = true;
    const auto expect = [&ok](bool condition, const QString &message) {
        if (condition) qInfo().noquote() << "PASS: issue270 compact lyrics" << message;
        else { qCritical().noquote() << "FAIL: issue270 compact lyrics" << message; ok = false; }
        return condition;
    };
    QTemporaryDir temp;
    if (!expect(temp.isValid(), QStringLiteral("隔离歌词夹具目录可用"))) return false;
    const auto writeWave = [&](const QString &name, const QByteArray &bytes) {
        const QString path = temp.filePath(QStringLiteral("fixtures/") + name);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() ? path : QString();
    };
    const QString alphaPath = writeWave(QStringLiteral("269-alpha.wav"), issue269Wave("Alpha", "Rhine Artist"));
    const QString betaPath = writeWave(QStringLiteral("269-beta.wav"), issue269Wave("Beta", "Second Artist"));
    if (!expect(!alphaPath.isEmpty() && !betaPath.isEmpty(), QStringLiteral("两首隔离 WAV 可写"))) return false;

    Engine engine(root, true);
    if (!expect(engine.app != nullptr, QStringLiteral("离线 Engine 可创建"))) return false;
    auto &music = engine.app->music;
    music.provider = QStringLiteral("local");
    music.providerVariant.clear();
    music.api.provider = QStringLiteral("local");
    music.status.clear();
    music.collections = std::make_unique<LocalCollections>(QStringLiteral("local"), temp.filePath(QStringLiteral("lyrics-collections.json")));
    music.local = std::make_unique<LocalMusicLibrary>(temp.filePath(QStringLiteral("lyrics-index")), false);
    QObject::connect(music.local.get(), &LocalMusicLibrary::changed, &music, [&music] { if (music.isLocal()) music.refreshLocal(); });
    music.importLocal(QStringList{alphaPath, betaPath});
    if (!expect(waitFor([&] { return !music.local->busy && music.local->songs().size() == 2; }, 10000),
               QStringLiteral("两首真实本地曲目已索引"))) return false;
    QJsonObject alpha, beta;
    for (const auto &entry : music.local->songs()) {
        const QJsonObject song = entry.toObject();
        if (song.value(QStringLiteral("title")).toString() == QStringLiteral("Alpha")) alpha = song;
        if (song.value(QStringLiteral("title")).toString() == QStringLiteral("Beta")) beta = song;
    }
    if (!expect(!alpha.isEmpty() && !beta.isEmpty(), QStringLiteral("Alpha/Beta 曲目可区分"))) return false;
    music.refreshLocal();
    music.refreshArchive();
    alpha[QStringLiteral("title")] = QStringLiteral("Magic Theorem (Instrumental) - Extended Version");
    alpha[QStringLiteral("artist")] = QStringLiteral("Rhine Artist");
    alpha[QStringLiteral("quality")] = QStringLiteral("Lossless");
    // The bridge strips this marker only in real builds; the fixture keeps it as a content tag.
    alpha[QStringLiteral("localLyrics")] = QStringLiteral("ALPHA_LYRIC_MARK");
    beta[QStringLiteral("localLyrics")] = QStringLiteral("BETA_LYRIC_MARK");

    const QString longLine = QStringLiteral("Every distant star remembers the melody we lost tonight");
    const QString alphaLanguage = QStringLiteral("alpha-test");
    const QString betaLanguage = QStringLiteral("beta-test");
    const QJsonObject alphaDocument = issue270Document(alphaLanguage, QJsonArray{
        issue270Line(0, QStringLiteral("Opening quiet line")),
        issue270Line(1000, QStringLiteral("First timed verse")),
        issue270Line(3500, QString()),
        issue270Line(4500, QStringLiteral("Hold")),
        issue270Line(5500, QStringLiteral("Second timed verse")),
        issue270Line(7500, longLine),
        issue270Line(10000, QStringLiteral("Final line")),
        issue270Line(18000, QStringLiteral("Closing quiet line")),
    });
    const QJsonObject betaDocument = issue270Document(betaLanguage, QJsonArray{
        issue270Line(0, QStringLiteral("Beta opening")),
        issue270Line(1000, QStringLiteral("Beta refrain")),
        issue270Line(2000, QStringLiteral("Beta closing")),
    }, -500.0);
    int lyricRequests = 0;
    engine.host.fixture = [&](QString route, QJsonObject parameters) {
        QJsonObject document;
        if (route == QStringLiteral("/local/lyrics")) {
            ++lyricRequests;
            const QString content = parameters.value(QStringLiteral("content")).toString();
            if (content.contains(QStringLiteral("ALPHA_LYRIC_MARK"))) document = alphaDocument;
            else if (content.contains(QStringLiteral("BETA_LYRIC_MARK"))) document = betaDocument;
        }
        return QJsonObject{{QStringLiteral("body"), QJsonObject{{QStringLiteral("code"), 200},
                                                               {QStringLiteral("document"), document}}}};
    };

    auto &player = music.player;
    auto &lyrics = player.lyrics;
    // A real audio backend can end a synthetic position on its 1s poll. Hold the fixture playback
    // state from before the widget connects, so the UI is tested against the state it was given.
    QJsonObject heldPlaybackState;
    bool holdPlaybackState = false;
    const auto restoreHeldPlayback = [&] {
        if (!holdPlaybackState) return;
        if (player.state != heldPlaybackState) player.state = heldPlaybackState;
        const double heldPosition = heldPlaybackState.value(QStringLiteral("position")).toDouble();
        if (lyrics.status == QStringLiteral("ready") && std::abs(lyrics.positionMs - heldPosition) > 0.001) {
            lyrics.sync(heldPosition);
        }
    };
    QObject::connect(&player, &MusicPlayer::changed, &player, restoreHeldPlayback);
    QObject::connect(&lyrics, &LyricsController::changed, &player, restoreHeldPlayback);
    player.queue.replace(QJsonArray{alpha, beta}, alpha);
    player.current = alpha;
    player.loading = false;
    player.failed = false;
    const auto publishState = [&](double position, bool requested, bool playing, bool buffering) {
        player.state = QJsonObject{{QStringLiteral("requested"), requested}, {QStringLiteral("playing"), playing},
                                   {QStringLiteral("buffering"), buffering}, {QStringLiteral("position"), position},
                                   {QStringLiteral("duration"), 227900.0}, {QStringLiteral("seekable"), true}};
        heldPlaybackState = player.state;
        holdPlaybackState = true;
        emit player.changed();
        QCoreApplication::processEvents();
    };
    publishState(15000.0, false, false, false);

    QWindow mainWindow;
    mainWindow.resize(800, 600);
    DesktopMiniPlayer mini(&mainWindow, &engine);
    mini.setAttribute(Qt::WA_DontShowOnScreen, true);
    auto *back = mini.findChild<QAbstractButton *>(QStringLiteral("miniBackButton"));
    if (!expect(back != nullptr, QStringLiteral("可定位 Mini 返回按钮"))) return false;
    const QString originalTheme = engine.host.preference(QStringLiteral("theme"));
    const QString originalCase = engine.host.preference(QStringLiteral("case-appearance"));
    const auto chooseAppearance = [&](const QString &theme, const QString &caseAppearance) {
        const bool wasOffline = engine.host.offline;
        engine.host.offline = false;
        engine.host.setPreference(QStringLiteral("theme"), theme);
        engine.host.setPreference(QStringLiteral("case-appearance"), caseAppearance);
        engine.host.offline = wasOffline;
        issue270Pump(35);
    };
    const auto restoreAppearance = [&] {
        chooseAppearance(originalTheme.isEmpty() ? QStringLiteral("dark") : originalTheme,
                         originalCase.isEmpty() ? QStringLiteral("classic") : originalCase);
    };
    if (!expect(mini.enterMini() && mini.isActive() && mini.isVisible(), QStringLiteral("进入真实 Mini 渲染路径"))) return false;
    chooseAppearance(QStringLiteral("dark"), QStringLiteral("classic"));
    const QImage artistClassic = issue270Frame(mini);
    chooseAppearance(QStringLiteral("dark"), QStringLiteral("glass"));
    const QImage artistGlass = issue270Frame(mini);
    chooseAppearance(QStringLiteral("dark"), QStringLiteral("classic"));
    const QImage artistClassicAgain = issue270Frame(mini);
    expect(issue269ChangedPixels(artistClassic, artistClassicAgain, issue270LyricRect()) == 0,
           QStringLiteral("显式切回 classic 后原歌手像素基线稳定"));

    // Both shapes retain the classic secondary area while lyric data exists for the current track.
    QImage squareArtist, wideArtist;
    const auto dragTo = [&](QSize target) {
        const QPoint origin = mini.pos();
        const QPointF start = mini.mapFromGlobal(mini.mapToGlobal(QPoint(mini.width() - 3, mini.height() - 3)));
        const QPointF startGlobal = mini.mapToGlobal(start.toPoint());
        sendMiniMouse(mini, QEvent::MouseButtonPress, start, startGlobal, Qt::LeftButton, Qt::LeftButton);
        const QPointF targetGlobal = origin + QPoint(target.width(), target.height());
        sendMiniMouse(mini, QEvent::MouseMove, mini.mapFromGlobal(targetGlobal.toPoint()), targetGlobal, Qt::NoButton, Qt::LeftButton);
        sendMiniMouse(mini, QEvent::MouseButtonRelease, mini.mapFromGlobal(targetGlobal.toPoint()), targetGlobal, Qt::LeftButton, Qt::NoButton);
        issue270Pump(55);
    };
    dragTo(QSize(300, 300));
    expect(mini.size() == QSize(300, 300), QStringLiteral("真实角拖可到 square 300×300，实测 %1×%2").arg(mini.width()).arg(mini.height()));
    squareArtist = issue270Frame(mini);
    dragTo(QSize(520, 300));
    expect(mini.size() == QSize(520, 300), QStringLiteral("真实角拖可到 wide 520×300，实测 %1×%2").arg(mini.width()).arg(mini.height()));
    wideArtist = issue270Frame(mini);
    dragTo(QSize(300, 300));
    dragTo(QSize(400, 64));
    if (!expect(mini.size() == QSize(400, 64), QStringLiteral("回到 compact 400×64，实测 %1×%2").arg(mini.width()).arg(mini.height()))) {
        restoreAppearance();
        return false;
    }
    const QImage beforeLyrics = issue270Frame(mini);

    // A status override has a stable baseline captured before any lyric was loaded.
    music.writeLoading = true;
    emit music.changed();
    issue270Pump(35);
    const QImage classicSyncStatus = issue270Frame(mini);
    const QString syncDescription = mini.accessibleDescription();
    music.writeLoading = false;
    emit music.changed();
    issue270Pump(35);
    expect(issue269ChangedPixels(artistClassic, classicSyncStatus, issue270LyricRect()) > 0 && syncDescription.contains(QStringLiteral("同步中")),
           QStringLiteral("同步状态确实改变经典副标题并暴露给辅助技术"));

    const QString alphaKey = LyricsController::trackKey(alpha);
    const QString betaKey = LyricsController::trackKey(beta);
    publishState(0.0, false, false, false);
    lyrics.load(alpha);
    const bool alphaReady = waitFor([&] { return lyrics.status == QStringLiteral("ready") && lyrics.currentKey == alphaKey; }, 3000);
    if (!expect(alphaReady && lyricRequests > 0 && lyrics.document().value(QStringLiteral("language")).toString() == alphaLanguage,
                QStringLiteral("真实 local 歌词路由装载 Alpha timed document，status=%1 requests=%2 key=%3")
                    .arg(lyrics.status).arg(lyricRequests).arg(lyrics.currentKey))) {
        restoreAppearance();
        return false;
    }
    auto syncState = [&](double position, bool requested, bool playing, bool buffering = false) {
        player.state = QJsonObject{{QStringLiteral("requested"), requested}, {QStringLiteral("playing"), playing},
                                   {QStringLiteral("buffering"), buffering}, {QStringLiteral("position"), position},
                                   {QStringLiteral("duration"), 227900.0}, {QStringLiteral("seekable"), true}};
        heldPlaybackState = player.state;
        holdPlaybackState = true;
        lyrics.sync(position);
        emit player.changed();
        issue270Pump(28);
    };
    syncState(7600.0, true, true);
    const QImage longStart = issue270Frame(mini);
    expect(lyrics.index == 5 && lyrics.document().value(QStringLiteral("language")).toString() == alphaLanguage,
           QStringLiteral("7600ms 选中长句索引=5，实测 index=%1").arg(lyrics.index));
    expect(mini.accessibleDescription().contains(QStringLiteral("Rhine Artist")) &&
               mini.accessibleDescription().contains(longLine),
           QStringLiteral("播放时无障碍保留歌手并报告当前长句：%1").arg(mini.accessibleDescription()));
    QImage longMoved = longStart;
    int longChanged = 0;
    const bool longScrolled = waitFor([&] {
        longMoved = issue270Frame(mini);
        longChanged = issue269ChangedPixels(longStart, longMoved, issue270LyricRect());
        return longChanged > 0;
    }, 1300);
    expect(longScrolled, QStringLiteral("长句在实际 playing 时从最终绘制像素连续滚动，首帧差=%1").arg(longChanged));

    // Force a line change from a nonzero scrolling offset. A short line must start at rest and stay there.
    syncState(4700.0, true, true);
    const QImage holdStart = issue270Frame(mini);
    expect(lyrics.index == 3 && mini.accessibleDescription().contains(QStringLiteral("Hold")),
           QStringLiteral("短行 Hold 在 4700ms 激活：%1").arg(mini.accessibleDescription()));
    issue270Pump(430);
    const QImage holdLater = issue270Frame(mini);
    const int holdChanged = issue269ChangedPixels(holdStart, holdLater, issue270LyricRect());
    expect(holdChanged == 0, QStringLiteral("同字体实测短行 Hold 不滚动：430ms 像素差=%1").arg(holdChanged));
    expect(issue269ChangedPixels(artistClassic, holdStart, issue270LyricRect()) > 0,
           QStringLiteral("短行虽静止但确实替代了原歌手副标题"));

    // Paused means requested can still be true, but no pixel motion is permitted.
    syncState(7600.0, true, false);
    const QImage pausedStart = issue270Frame(mini);
    expect(mini.accessibleDescription().contains(longLine), QStringLiteral("暂停时仍显示当前长句（不是隐藏为歌手）"));
    issue270Pump(430);
    const QImage pausedLater = issue270Frame(mini);
    const int pausedChanged = issue269ChangedPixels(pausedStart, pausedLater, issue270LyricRect());
    expect(pausedChanged == 0, QStringLiteral("暂停(requested=true, playing=false) 430ms 无位移：像素差=%1").arg(pausedChanged));

    // Resume at the same position; it must move again without waiting for a line/song change.
    syncState(7600.0, true, true);
    const QImage resumeStart = issue270Frame(mini);
    QImage resumeLater = resumeStart;
    int resumeChanged = 0;
    const bool resumed = waitFor([&] {
        resumeLater = issue270Frame(mini);
        resumeChanged = issue269ChangedPixels(resumeStart, resumeLater, issue270LyricRect());
        return resumeChanged > 0;
    }, 1000);
    expect(resumed, QStringLiteral("恢复实际 playing 后继续滚动：差=%1").arg(resumeChanged));

    syncState(7600.0, true, true, true);
    const QImage bufferStart = issue270Frame(mini);
    issue270Pump(380);
    const QImage bufferLater = issue270Frame(mini);
    const int bufferChanged = issue269ChangedPixels(bufferStart, bufferLater, issue270LyricRect());
    expect(bufferChanged == 0, QStringLiteral("缓冲中冻结当前位置：380ms 像素差=%1").arg(bufferChanged));
    syncState(7600.0, true, false);
    const QImage statusRestoreBaseline = issue270Frame(mini);

    music.writeLoading = true;
    emit music.changed();
    issue270Pump(35);
    const QImage syncDuringLyric = issue270Frame(mini);
    const QString syncDuringText = mini.accessibleDescription();
    const int syncVsBase = issue269ChangedPixels(classicSyncStatus, syncDuringLyric, issue270LyricRect());
    expect(syncVsBase == 0 && syncDuringText.contains(QStringLiteral("同步中")) && !syncDuringText.contains(longLine),
           QStringLiteral("同步状态完整覆盖歌词并与无词同状态像素一致：差=%1 text=%2").arg(syncVsBase).arg(syncDuringText));
    music.writeLoading = false;
    emit music.changed();
    issue270Pump(35);
    const QImage afterSyncRestore = issue270Frame(mini);
    const int restoreSyncChanged = issue269ChangedPixels(statusRestoreBaseline, afterSyncRestore, issue270LyricRect());
    expect(restoreSyncChanged == 0 && mini.accessibleDescription().contains(longLine),
           QStringLiteral("清除同步状态后恢复暂停长句，无残留状态/位移：差=%1").arg(restoreSyncChanged));

    for (const auto &stateCase : QList<QPair<QString, QString>>{{QStringLiteral("loading"), QStringLiteral("加载中…")},
                                                                 {QStringLiteral("failed"), QStringLiteral("播放失败")}}) {
        const bool loadingCase = stateCase.first == QStringLiteral("loading");
        if (loadingCase) player.loading = true; else player.failed = true;
        emit player.changed();
        issue270Pump(35);
        const QImage overrideFrame = issue270Frame(mini);
        const QString overrideText = mini.accessibleDescription();
        const int overrideChanged = issue269ChangedPixels(statusRestoreBaseline, overrideFrame, issue270LyricRect());
        expect(overrideChanged > 0 && overrideText.contains(stateCase.second) && !overrideText.contains(longLine),
               QStringLiteral("%1 状态覆盖歌词并保持旧状态文案：差=%2 text=%3").arg(stateCase.first).arg(overrideChanged).arg(overrideText));
        if (loadingCase) player.loading = false; else player.failed = false;
        emit player.changed();
        issue270Pump(35);
        const QImage recovered = issue270Frame(mini);
        const int recoveredChanged = issue269ChangedPixels(statusRestoreBaseline, recovered, issue270LyricRect());
        expect(recoveredChanged == 0, QStringLiteral("清除 %1 后恢复原暂停歌词位置：差=%2").arg(stateCase.first).arg(recoveredChanged));
    }

    // Glass is a different palette, so prove a visual lyric change there too against its own artist baseline.
    chooseAppearance(QStringLiteral("dark"), QStringLiteral("glass"));
    const QImage glassLong = issue270Frame(mini);
    expect(issue269ChangedPixels(artistGlass, glassLong, issue270LyricRect()) > 0 && mini.accessibleDescription().contains(longLine),
           QStringLiteral("glass 主题同样绘制歌词并保留辅助文案"));
    chooseAppearance(QStringLiteral("dark"), QStringLiteral("classic"));

    // While timed lyrics are loaded, non-compact shapes must keep artist and old pixels unchanged.
    dragTo(QSize(300, 300));
    const QImage squareHeld = issue270Frame(mini);
    const int squareDelta = issue269ChangedPixels(squareArtist, squareHeld, QRect(24, 198, 252, 17));
    expect(mini.size() == QSize(300, 300) && squareDelta == 0 && mini.accessibleDescription().contains(QStringLiteral("Rhine Artist")) &&
               !mini.accessibleDescription().contains(longLine),
           QStringLiteral("square 不改写副标题/文案：像素差=%1 text=%2").arg(squareDelta).arg(mini.accessibleDescription()));
    dragTo(QSize(520, 300));
    const QImage wideHeld = issue270Frame(mini);
    const int wideDelta = issue269ChangedPixels(wideArtist, wideHeld, QRect(260, 66, 232, 18));
    expect(mini.size() == QSize(520, 300) && wideDelta == 0 && mini.accessibleDescription().contains(QStringLiteral("Rhine Artist")) &&
               !mini.accessibleDescription().contains(longLine),
           QStringLiteral("wide 不改写副标题/文案：像素差=%1 text=%2").arg(wideDelta).arg(mini.accessibleDescription()));
    // Reassert the paused playback state after the native resize drags, then switch back compact.
    dragTo(QSize(300, 300));
    dragTo(QSize(400, 64));
    syncState(7600.0, true, false);
    const QImage backCompact = issue270Frame(mini);
    expect(mini.size() == QSize(400, 64) && mini.accessibleDescription().contains(longLine) &&
               issue269ChangedPixels(artistClassic, backCompact, issue270LyricRect()) > 0,
           QStringLiteral("由 wide 回 compact 恢复歌词绘制且不误留歌手：text=%1").arg(mini.accessibleDescription()));

    // Timing index changes, including backward jumps, empty timed rows, and final line holding.
    struct TimingCase { double position; QString display; };
    const QList<TimingCase> timingCases{
        {0.0, QStringLiteral("Opening quiet line")}, {1000.0, QStringLiteral("First timed verse")},
        {800.0, QStringLiteral("Opening quiet line")}, {5800.0, QStringLiteral("Second timed verse")},
        {12000.0, QStringLiteral("Final line")}, {20000.0, QStringLiteral("Closing quiet line")},
    };
    for (const auto &entry : timingCases) {
        syncState(entry.position, true, false);
        const bool hit = mini.accessibleDescription().contains(entry.display);
        expect(hit, QStringLiteral("播放位置 %1ms 应显示 %2，实测 index=%3 text=%4")
                         .arg(entry.position, 0, 'f', 0).arg(entry.display).arg(lyrics.index).arg(mini.accessibleDescription()));
    }
    syncState(4000.0, true, false);
    expect(mini.accessibleDescription().contains(QStringLiteral("First timed verse")) || mini.accessibleDescription().contains(QStringLiteral("Hold")),
           QStringLiteral("空定时行 4000ms 不渲染空白，选择相邻非空行：%1").arg(mini.accessibleDescription()));

    // Per-track offset and global offset semantics must survive real render, not just controller fields.
    syncState(1500.0, true, false);
    expect(mini.accessibleDescription().contains(QStringLiteral("First timed verse")), QStringLiteral("偏移前 1500ms 为 First"));
    lyrics.adjustOffset(-1000.0);
    issue270Pump(25);
    expect(std::abs(lyrics.offsetMs + 1000.0) < 0.01 && mini.accessibleDescription().contains(QStringLiteral("Opening quiet line")),
           QStringLiteral("单曲 offset -1000 后 1500ms 回 Opening，实测 offset=%1 text=%2").arg(lyrics.offsetMs).arg(mini.accessibleDescription()));
    lyrics.adjustOffset(2000.0);
    issue270Pump(25);
    expect(std::abs(lyrics.offsetMs - 1000.0) < 0.01 && mini.accessibleDescription().contains(QStringLiteral("First timed verse")),
           QStringLiteral("再调 +2000 累计 offset=+1000 后回 First"));
    lyrics.resetOffset();
    issue270Pump(25);
    expect(std::abs(lyrics.offsetMs) < 0.01 && mini.accessibleDescription().contains(QStringLiteral("First timed verse")),
           QStringLiteral("resetOffset 回零并重新定位"));
    lyrics.adjustOffset(-1000.0);
    lyrics.applyGlobalOffset();
    issue270Pump(25);
    expect(std::abs(lyrics.globalOffsetMs() + 1000.0) < 0.01, QStringLiteral("applyGlobalOffset 保存 -1000ms"));

    // Beta has document offset -500ms; a new track inherits only global offset (-1000), not Alpha's index/text.
    publishState(2200.0, true, false, false);
    player.current = beta;
    lyrics.load(beta);
    const bool betaReady = waitFor([&] { return lyrics.status == QStringLiteral("ready") && lyrics.currentKey == betaKey; }, 2500);
    if (betaReady) { lyrics.sync(2200.0); emit player.changed(); }
    issue270Pump(35);
    const QImage betaPaused = issue270Frame(mini);
    expect(betaReady && lyrics.document().value(QStringLiteral("language")).toString() == betaLanguage &&
               mini.accessibleDescription().contains(QStringLiteral("Beta opening")) &&
               !mini.accessibleDescription().contains(longLine),
           QStringLiteral("切 Beta 后 2200ms(-500文档-1000全局=700) 为 Beta opening，且不串 Alpha：%1").arg(mini.accessibleDescription()));
    lyrics.adjustOffset(1000.0);
    issue270Pump(30);
    expect(std::abs(lyrics.globalOffsetMs() + 1000.0) < 0.01 && mini.accessibleDescription().contains(QStringLiteral("Beta refrain")),
           QStringLiteral("Beta 单曲微调 +1000 后不改变 global，有效 1700ms 为 Beta refrain：%1").arg(mini.accessibleDescription()));
    lyrics.applyGlobalOffset();
    issue270Pump(25);
    expect(std::abs(lyrics.globalOffsetMs()) < 0.01 && mini.accessibleDescription().contains(QStringLiteral("Beta refrain")),
           QStringLiteral("将 Beta 新偏移 -1000 再设为全局后保留当前显示"));

    // Returning to Alpha starts at its own neutral offset and fresh index; a short line must not inherit Beta's state.
    publishState(4700.0, true, false, false);
    player.current = alpha;
    lyrics.load(alpha);
    const bool alphaReloaded = waitFor([&] { return lyrics.status == QStringLiteral("ready") && lyrics.currentKey == alphaKey; }, 2500);
    if (alphaReloaded) { lyrics.sync(4700.0); emit player.changed(); }
    issue270Pump(70);
    const QImage alphaNeutral = issue270Frame(mini);
    expect(alphaReloaded && std::abs(lyrics.offsetMs) < 0.01 && mini.accessibleDescription().contains(QStringLiteral("Hold")) &&
               mini.accessibleDescription().contains(QStringLiteral("Rhine Artist")),
           QStringLiteral("切回 Alpha 以独立 offset=0 定位 Hold，不串 Beta：%1").arg(mini.accessibleDescription()));
    issue270Pump(350);
    const QImage alphaNeutralLater = issue270Frame(mini);
    const int neutralDelta = issue269ChangedPixels(alphaNeutral, alphaNeutralLater, issue270LyricRect());
    expect(neutralDelta == 0 && mini.accessibleDescription().contains(QStringLiteral("Hold")) &&
               std::abs(lyrics.positionMs - 4700.0) < 0.01,
           QStringLiteral("切歌后的短行无旧 Beta/Alpha timer 位移残留：差=%1 text=%2")
               .arg(neutralDelta).arg(mini.accessibleDescription()));

    // Start a real scroll, then switch tracks. The old timer/offset must not leak onto Beta's short text.
    syncState(7600.0, true, true);
    const QImage beforeSwitchScroll = issue270Frame(mini);
    int scrollBeforeSwitchDelta = 0;
    const bool startedScrollingBeforeSwitch = waitFor([&] {
        scrollBeforeSwitchDelta = issue269ChangedPixels(beforeSwitchScroll, issue270Frame(mini), issue270LyricRect());
        return scrollBeforeSwitchDelta > 0;
    }, 800);
    expect(startedScrollingBeforeSwitch,
           QStringLiteral("切歌前确认 Alpha 长句已实际移动，不以静态基线误判滚动：差=%1").arg(scrollBeforeSwitchDelta));
    publishState(1000.0, true, false, false);
    player.current = beta;
    lyrics.load(beta);
    const bool betaStaleReady = waitFor([&] { return lyrics.status == QStringLiteral("ready") && lyrics.currentKey == betaKey; }, 2500);
    if (betaStaleReady) { lyrics.sync(1000.0); emit player.changed(); }
    issue270Pump(40);
    const QImage betaAfterScroll = issue270Frame(mini);
    expect(betaStaleReady && std::abs(lyrics.offsetMs) < 0.01 && mini.accessibleDescription().contains(QStringLiteral("Beta opening")) &&
               !mini.accessibleDescription().contains(longLine) && !mini.accessibleDescription().contains(QStringLiteral("Alpha")),
           QStringLiteral("滚动中切 Beta 后立即清除 Alpha 文案与 per-track offset：%1").arg(mini.accessibleDescription()));
    issue270Pump(320);
    const QImage betaAfterScrollLater = issue270Frame(mini);
    expect(issue269ChangedPixels(betaAfterScroll, betaAfterScrollLater, issue270LyricRect()) == 0,
           QStringLiteral("切歌后短行静止，旧滚动 timer 不再推进"));

    // Non-timed fallback/error must remove the current lyric and restore the original artist pixels.
    player.current = alpha;
    publishState(15000.0, false, false, false);
    lyrics.clear();
    lyrics.status = QStringLiteral("plain");
    emit lyrics.changed();
    emit player.changed();
    issue270Pump(40);
    const QImage plainFallback = issue270Frame(mini);
    const int plainDelta = issue269ChangedPixels(artistClassic, plainFallback, issue270LyricRect());
    expect(plainDelta == 0 && mini.accessibleDescription().contains(QStringLiteral("Rhine Artist")) &&
               !mini.accessibleDescription().contains(QStringLiteral("Final line")),
           QStringLiteral("plain 歌词回退原歌手像素/文案，不保留旧行：差=%1 text=%2").arg(plainDelta).arg(mini.accessibleDescription()));
    lyrics.status = QStringLiteral("error");
    emit lyrics.changed();
    issue270Pump(35);
    const QImage errorFallback = issue270Frame(mini);
    const int errorDelta = issue269ChangedPixels(artistClassic, errorFallback, issue270LyricRect());
    expect(errorDelta == 0 && mini.accessibleDescription().contains(QStringLiteral("Rhine Artist")),
           QStringLiteral("歌词 error 回退原歌手像素/文案：差=%1").arg(errorDelta));

    // Re-enter real loading to verify leaving/restoring full player does not resurrect stale text or offset.
    player.current = alpha;
    lyrics.load(alpha);
    const bool reenterReady = waitFor([&] { return lyrics.status == QStringLiteral("ready") && lyrics.currentKey == alphaKey; }, 2500);
    if (reenterReady) {
        syncState(7600.0, true, true);
        const bool movedBeforeLeave = waitFor([&] { return issue269ChangedPixels(issue270Frame(mini), resumeStart, issue270LyricRect()) > 0; }, 800);
        expect(movedBeforeLeave, QStringLiteral("再次装载实测长句重新开始滚动（无旧 timer 双速/卡死）"));
        back->click();
        issue270Pump(80);
        expect(!mini.isActive() && !mini.isVisible(), QStringLiteral("返回完整播放器停用 Mini"));
        publishState(7600.0, true, false, false);
        issue270Pump(100);
        const bool reentered = mini.enterMini();
        issue270Pump(40);
        syncState(7600.0, true, false);
        const QImage reenteredPaused = issue270Frame(mini);
        issue270Pump(320);
        const QImage reenteredLater = issue270Frame(mini);
        const int reenterDelta = issue269ChangedPixels(reenteredPaused, reenteredLater, issue270LyricRect());
        expect(reentered && mini.isActive() && mini.accessibleDescription().contains(longLine) &&
                   mini.accessibleDescription().contains(QStringLiteral("Rhine Artist")) && reenterDelta == 0,
               QStringLiteral("返回完整播放器后暂停重进：仍显示同曲长句、原信息保留且无隐藏 timer 位移，差=%1 text=%2")
                   .arg(reenterDelta).arg(mini.accessibleDescription()));
    } else {
        expect(false, QStringLiteral("再次装载 Alpha 未 ready，无法验证返回/重进"));
    }

    restoreAppearance();
    qInfo().noquote() << "issue270 compact lyrics acceptance:" << (ok ? "passed" : "FAILED");
    return ok;
}
