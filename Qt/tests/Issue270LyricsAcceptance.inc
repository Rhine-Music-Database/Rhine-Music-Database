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

int issue270ChangedPixels(const QImage &before, const QImage &after) {
    return issue269ChangedPixels(before, after, QRect(QPoint(0, 0), before.size()));
}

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

QJsonObject issue270PlainDocument(const QString &language, const QString &text) {
    return QJsonObject{{QStringLiteral("version"), 1},
                       {QStringLiteral("timing"), QStringLiteral("none")},
                       {QStringLiteral("language"), language},
                       {QStringLiteral("offsetMs"), 0.0},
                       {QStringLiteral("plainText"), text},
                       {QStringLiteral("lines"), QJsonArray{}}};
}

}

bool checkIssue270CompactLyrics(const QString &root) {
    bool ok = true;
    const auto expect = [&ok](bool condition, const QString &message) {
        if (condition) qInfo().noquote() << "PASS: issue270 mini no-lyrics" << message;
        else { qCritical().noquote() << "FAIL: issue270 mini no-lyrics" << message; ok = false; }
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
    const QString alphaPath = writeWave(QStringLiteral("270-alpha.wav"), issue269Wave("Alpha", "Rhine Artist"));
    const QString betaPath = writeWave(QStringLiteral("270-beta.wav"), issue269Wave("Beta", "Second Artist"));
    if (!expect(!alphaPath.isEmpty() && !betaPath.isEmpty(), QStringLiteral("两首隔离 WAV 可写"))) return false;

    Engine engine(root, true);
    if (!expect(engine.app != nullptr, QStringLiteral("离线 Engine 可创建"))) return false;
    auto &music = engine.app->music;
    music.provider = QStringLiteral("local");
    music.providerVariant.clear();
    music.api.provider = QStringLiteral("local");
    music.status.clear();
    music.collections = std::make_unique<LocalCollections>(QStringLiteral("local"), temp.filePath(QStringLiteral("collections.json")));
    music.local = std::make_unique<LocalMusicLibrary>(temp.filePath(QStringLiteral("index")), false);
    QObject::connect(music.local.get(), &LocalMusicLibrary::changed, &music, [&music] {
        if (music.isLocal()) music.refreshLocal();
    });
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
    const QString longTitle = QStringLiteral("Magic Theorem (Instrumental) - Extended Version");
    alpha[QStringLiteral("title")] = longTitle;
    alpha[QStringLiteral("artist")] = QStringLiteral("Rhine Artist");
    alpha[QStringLiteral("quality")] = QStringLiteral("Lossless");
    beta[QStringLiteral("title")] = QStringLiteral("Beta Quiet Version");
    beta[QStringLiteral("artist")] = QStringLiteral("Second Artist");
    beta[QStringLiteral("quality")] = QStringLiteral("Lossless");
    // The bridge strips these markers only in real builds; the fixture keeps them as content tags.
    alpha[QStringLiteral("localLyrics")] = QStringLiteral("ALPHA_LYRIC_MARK");
    beta[QStringLiteral("localLyrics")] = QStringLiteral("BETA_LYRIC_MARK");

    const QString longLine = QStringLiteral("Every distant star remembers the melody we lost tonight");
    const QString shortLine = QStringLiteral("Hold");
    const QString plainLine = QStringLiteral("Beta static lyric line with no timing must stay out of Mini");
    const QString alphaLanguage = QStringLiteral("alpha-timed");
    const QString betaLanguage = QStringLiteral("beta-plain");
    const QJsonObject alphaDocument = issue270Document(alphaLanguage, QJsonArray{
        issue270Line(0, QStringLiteral("Opening quiet line")),
        issue270Line(1000, QStringLiteral("First timed verse")),
        issue270Line(4500, shortLine),
        issue270Line(5500, QStringLiteral("Second timed verse")),
        issue270Line(7500, longLine),
        issue270Line(10000, QStringLiteral("Final line")),
    });
    const QJsonObject betaDocument = issue270PlainDocument(betaLanguage, plainLine);
    int lyricRequests = 0;
    int alphaRequests = 0;
    int betaRequests = 0;
    engine.host.fixture = [&](QString route, QJsonObject parameters) {
        QJsonObject document;
        if (route == QStringLiteral("/local/lyrics")) {
            ++lyricRequests;
            const QString content = parameters.value(QStringLiteral("content")).toString();
            if (content.contains(QStringLiteral("ALPHA_LYRIC_MARK"))) {
                document = alphaDocument;
                ++alphaRequests;
            } else if (content.contains(QStringLiteral("BETA_LYRIC_MARK"))) {
                document = betaDocument;
                ++betaRequests;
            }
        }
        return QJsonObject{{QStringLiteral("body"), QJsonObject{{QStringLiteral("code"), 200},
                                                               {QStringLiteral("document"), document}}}};
    };

    auto &player = music.player;
    auto &lyrics = player.lyrics;
    // Host polling normally replaces the model state with the real output snapshot. Keep the
    // synthetic playback state intact so whole-widget snapshots differ only if Mini changes them.
    QJsonObject heldPlaybackState;
    bool holdPlaybackState = false;
    QObject::connect(&player, &MusicPlayer::changed, &player, [&] {
        if (!holdPlaybackState) return;
        if (player.state != heldPlaybackState) player.state = heldPlaybackState;
    });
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
    publishState(7600.0, true, true, false);

    QWindow mainWindow;
    mainWindow.resize(800, 600);
    DesktopMiniPlayer mini(&mainWindow, &engine);
    mini.setAttribute(Qt::WA_DontShowOnScreen, true);
    auto *back = mini.findChild<QAbstractButton *>(QStringLiteral("miniBackButton"));
    if (!expect(back != nullptr, QStringLiteral("可定位 Mini 返回按钮"))) return false;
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
        QCoreApplication::processEvents();
    };
    const auto restoreAppearance = [&] {
        chooseAppearance(originalTheme.isEmpty() ? QStringLiteral("dark") : originalTheme,
                         originalCase.isEmpty() ? QStringLiteral("classic") : originalCase);
    };
    const auto forbiddenInMini = [&](const QString &text) {
        for (const QString &word : {longLine, shortLine, plainLine, QStringLiteral("Opening quiet line"),
                                    QStringLiteral("First timed verse"), QStringLiteral("Second timed verse"),
                                    QStringLiteral("Final line"), QStringLiteral("歌词：")}) {
            if (text.contains(word, Qt::CaseInsensitive)) return word;
        }
        return QString();
    };
    if (!expect(mini.enterMini() && mini.isActive() && mini.isVisible(), QStringLiteral("进入真实 Mini 合成渲染路径"))) {
        restoreAppearance();
        return false;
    }
    QCoreApplication::processEvents();
    chooseAppearance(QStringLiteral("dark"), QStringLiteral("classic"));
    publishState(7600.0, true, true, false);
    const QImage classicBaseline = issue270Frame(mini);
    expect(mini.accessibleDescription().contains(QStringLiteral("Rhine Artist")) &&
               mini.accessibleDescription().contains(QStringLiteral("00:07 / 03:47")) &&
               forbiddenInMini(mini.accessibleDescription()).isEmpty() && forbiddenInMini(mini.toolTip()).isEmpty(),
           QStringLiteral("无歌词基线显示歌手/进度且不含歌词：") + mini.accessibleDescription());
    chooseAppearance(QStringLiteral("dark"), QStringLiteral("glass"));
    const QImage glassBaseline = issue270Frame(mini);
    expect(issue270ChangedPixels(classicBaseline, glassBaseline) > 0,
           QStringLiteral("玻璃与经典主题的无歌词基线画面确实不同"));
    chooseAppearance(QStringLiteral("dark"), QStringLiteral("classic"));

    const QString alphaKey = LyricsController::trackKey(alpha);
    const QString betaKey = LyricsController::trackKey(beta);
    publishState(0.0, false, false, false);
    lyrics.load(alpha);
    const bool alphaReady = waitFor([&] {
        return lyrics.status == QStringLiteral("ready") && lyrics.currentKey == alphaKey;
    }, 3000);
    if (!expect(alphaReady && alphaRequests > 0 && lyricRequests > 0 &&
                    lyrics.document().value(QStringLiteral("language")).toString() == alphaLanguage,
                QStringLiteral("真实 timed local 歌词已装载（并非仅伪造 controller 字段）：status=%1 requests=%2")
                    .arg(lyrics.status).arg(lyricRequests))) {
        restoreAppearance();
        return false;
    }

    publishState(7600.0, true, true, false);
    lyrics.sync(7600.0);
    emit player.changed();
    const QImage timedAtStart = issue270Frame(mini);
    expect(lyrics.index == 4 && lyrics.document().value(QStringLiteral("lines")).toArray().at(4).toObject()
                                           .value(QStringLiteral("text")).toString() == longLine,
           QStringLiteral("真实 timed 文档当前行确为长句 index=%1：%2").arg(lyrics.index).arg(longLine));
    expect(issue270ChangedPixels(classicBaseline, timedAtStart) == 0 &&
               forbiddenInMini(mini.accessibleDescription()).isEmpty() && forbiddenInMini(mini.toolTip()).isEmpty(),
           QStringLiteral("长歌词 ready 且 playing 时经典 Mini 整幅像素/无障碍/tooltip 与无歌词基线一致；差异=%1 text=%2")
               .arg(issue270ChangedPixels(classicBaseline, timedAtStart)).arg(mini.accessibleDescription()));
    int classicDrift = 0;
    int elapsed = 0;
    for (const int checkpoint : {280, 720, 1500}) {
        issue270Pump(checkpoint - elapsed);
        elapsed = checkpoint;
        classicDrift = qMax(classicDrift, issue270ChangedPixels(classicBaseline, issue270Frame(mini)));
        expect(forbiddenInMini(mini.accessibleDescription()).isEmpty() && forbiddenInMini(mini.toolTip()).isEmpty() &&
                   mini.accessibleDescription().contains(QStringLiteral("Rhine Artist")),
               QStringLiteral("经典播放歌词 %1ms 后 title/artist/进度保持且无歌词文本：%2")
                   .arg(checkpoint).arg(mini.accessibleDescription()));
    }
    expect(classicDrift == 0, QStringLiteral("经旧长句滚动窗口 1.5s 后经典 Mini 整幅像素仍与无歌词基线零差异，漂移=%1").arg(classicDrift));

    chooseAppearance(QStringLiteral("dark"), QStringLiteral("glass"));
    const QImage glassWithLyrics = issue270Frame(mini);
    const int glassDelta = issue270ChangedPixels(glassBaseline, glassWithLyrics);
    expect(glassDelta == 0 && forbiddenInMini(mini.accessibleDescription()).isEmpty() && forbiddenInMini(mini.toolTip()).isEmpty(),
           QStringLiteral("玻璃主题长歌词播放不显示/不滚动且与同主题无歌词基线零差异；差=%1 text=%2")
               .arg(glassDelta).arg(mini.accessibleDescription()));
    issue270Pump(420);
    expect(issue270ChangedPixels(glassBaseline, issue270Frame(mini)) == 0,
           QStringLiteral("玻璃主题等待歌词时间窗后无隐藏 timer 重绘"));
    chooseAppearance(QStringLiteral("dark"), QStringLiteral("classic"));

    publishState(4700.0, true, true, false);
    lyrics.sync(4700.0);
    emit player.changed();
    const QImage shortStart = issue270Frame(mini);
    expect(lyrics.index == 2 && mini.accessibleDescription().contains(QStringLiteral("Rhine Artist")) &&
               mini.accessibleDescription().contains(QStringLiteral("00:04 / 03:47")) && forbiddenInMini(mini.accessibleDescription()).isEmpty(),
           QStringLiteral("短静态行 Hold 激活时仍报告歌手而不替代副标题：") + mini.accessibleDescription());
    issue270Pump(480);
    const QImage shortLater = issue270Frame(mini);
    expect(issue270ChangedPixels(shortStart, shortLater) == 0 && forbiddenInMini(mini.toolTip()).isEmpty() &&
               mini.accessibleDescription().contains(QStringLiteral("Rhine Artist")),
           QStringLiteral("短歌词播放 480ms 不改变 Mini 状态/无障碍/画面，差=%1").arg(issue270ChangedPixels(shortStart, shortLater)));

    music.writeLoading = true;
    emit music.changed();
    QCoreApplication::processEvents();
    const QString loadingDescription = mini.accessibleDescription();
    expect(loadingDescription.contains(QStringLiteral("同步中")) && forbiddenInMini(loadingDescription).isEmpty() &&
               forbiddenInMini(mini.toolTip()).isEmpty(),
           QStringLiteral("歌词存在时写库状态仍优先且不串歌词：") + loadingDescription);
    music.writeLoading = false;
    emit music.changed();
    QCoreApplication::processEvents();
    expect(mini.accessibleDescription().contains(QStringLiteral("Rhine Artist")) &&
               forbiddenInMini(mini.accessibleDescription()).isEmpty(),
           QStringLiteral("清除同步状态回到原歌手，不恢复任何歌词：") + mini.accessibleDescription());

    publishState(2200.0, true, true, false);
    player.current = beta;
    emit player.changed();
    lyrics.load(beta);
    const bool betaReady = waitFor([&] {
        return (lyrics.status == QStringLiteral("ready") || lyrics.status == QStringLiteral("plain")) &&
               lyrics.currentKey == betaKey;
    }, 3000);
    if (betaReady) {
        lyrics.sync(2200.0);
        emit player.changed();
    }
    const QImage betaStart = issue270Frame(mini);
    qInfo().noquote() << "issue270 beta state diag" << betaReady << betaRequests << betaKey << lyrics.status << lyrics.currentKey
                      << lyrics.document().value(QStringLiteral("timing")).toString()
                      << (lyrics.document().value(QStringLiteral("plainText")).toString() == plainLine)
                      << forbiddenInMini(mini.accessibleDescription()) << forbiddenInMini(mini.toolTip());
    expect(betaReady && betaRequests > 0 && lyrics.document().value(QStringLiteral("timing")).toString() == QStringLiteral("none") &&
               lyrics.document().value(QStringLiteral("plainText")).toString() == plainLine &&
               mini.accessibleDescription().contains(QStringLiteral("Second Artist")) &&
               mini.accessibleDescription().contains(QStringLiteral("00:02 / 03:47")) &&
               forbiddenInMini(mini.accessibleDescription()).isEmpty() && forbiddenInMini(mini.toolTip()).isEmpty(),
           QStringLiteral("切 Beta 的纯静态 true local 歌词亦不进 Mini，只保留歌手/进度：") + mini.accessibleDescription());
    issue270Pump(650);
    const QImage betaLater = issue270Frame(mini);
    expect(issue270ChangedPixels(betaStart, betaLater) == 0 && forbiddenInMini(mini.accessibleDescription()).isEmpty() &&
               mini.accessibleDescription().contains(QStringLiteral("Second Artist")),
           QStringLiteral("静态歌词等待后 Mini 画面零变化且无旧 Alpha timer 残留，差=%1 text=%2")
               .arg(issue270ChangedPixels(betaStart, betaLater)).arg(mini.accessibleDescription()));

    publishState(7600.0, true, true, false);
    player.current = alpha;
    emit player.changed();
    lyrics.load(alpha);
    const bool alphaReloaded = waitFor([&] {
        return lyrics.status == QStringLiteral("ready") && lyrics.currentKey == alphaKey;
    }, 3000);
    if (alphaReloaded) {
        lyrics.sync(7600.0);
        emit player.changed();
    }
    const QImage alphaBack = issue270Frame(mini);
    issue270Pump(760);
    const QImage alphaBackLater = issue270Frame(mini);
    expect(alphaReloaded && issue270ChangedPixels(classicBaseline, alphaBack) == 0 &&
               issue270ChangedPixels(alphaBack, alphaBackLater) == 0 &&
               forbiddenInMini(mini.accessibleDescription()).isEmpty() && forbiddenInMini(mini.toolTip()).isEmpty(),
           QStringLiteral("切回 Alpha 重新装载长歌词后与无歌词基线一致且无旧 Beta/timer 残留，初始差=%1 后续差=%2")
               .arg(issue270ChangedPixels(classicBaseline, alphaBack)).arg(issue270ChangedPixels(alphaBack, alphaBackLater)));

    back->click();
    issue270Pump(80);
    expect(!mini.isActive() && !mini.isVisible(), QStringLiteral("返回完整播放器停用 Mini"));
    publishState(7600.0, true, true, false);
    const bool reentered = mini.enterMini();
    issue270Pump(60);
    chooseAppearance(QStringLiteral("dark"), QStringLiteral("classic"));
    publishState(7600.0, true, true, false);
    lyrics.sync(7600.0);
    emit player.changed();
    const QImage reenteredFrame = issue270Frame(mini);
    QRect reenterBounds;
    int reenterChanged = 0;
    for (int y = 0; y < classicBaseline.height(); ++y) {
        for (int x = 0; x < classicBaseline.width(); ++x) {
            if (classicBaseline.pixel(x, y) != reenteredFrame.pixel(x, y)) {
                reenterBounds |= QRect(x, y, 1, 1);
                ++reenterChanged;
            }
        }
    }
    qInfo().noquote() << "issue270 reenter diag" << reentered << mini.isActive() << mini.isVisible() << reenteredFrame.size()
                      << classicBaseline.size() << reenterChanged << "bounds" << reenterBounds
                      << "glassDelta" << issue270ChangedPixels(glassBaseline, reenteredFrame)
                      << "center" << classicBaseline.pixelColor(200, 32).name() << reenteredFrame.pixelColor(200, 32).name()
                      << forbiddenInMini(mini.accessibleDescription()) << forbiddenInMini(mini.toolTip());
    issue270Pump(720);
    const QImage reenteredLater = issue270Frame(mini);
    expect(reentered && mini.isActive() && mini.isVisible() && issue270ChangedPixels(classicBaseline, reenteredFrame) == 0 &&
               issue270ChangedPixels(reenteredFrame, reenteredLater) == 0 &&
               forbiddenInMini(mini.accessibleDescription()).isEmpty() && forbiddenInMini(mini.toolTip()).isEmpty(),
           QStringLiteral("返回后重进 Mini 不复活歌词/旧滚动位置，初始差=%1 等待差=%2 text=%3")
               .arg(issue270ChangedPixels(classicBaseline, reenteredFrame))
               .arg(issue270ChangedPixels(reenteredFrame, reenteredLater)).arg(mini.accessibleDescription()));

    restoreAppearance();
    qInfo().noquote() << "issue270 mini no-lyrics acceptance:" << (ok ? "passed" : "FAILED");
    return ok;
}
