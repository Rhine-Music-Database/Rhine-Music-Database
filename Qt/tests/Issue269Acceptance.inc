namespace {
QColor meanMiniColor(const QImage &image, const QRect &area) {
    qint64 r = 0, g = 0, b = 0, a = 0, n = 0;
    const QRect bounded = area.intersected(image.rect());
    for (int y = bounded.top(); y <= bounded.bottom(); ++y) {
        for (int x = bounded.left(); x <= bounded.right(); ++x) {
            const QColor c = image.pixelColor(x, y);
            r += c.red(); g += c.green(); b += c.blue(); a += c.alpha(); ++n;
        }
    }
    return n ? QColor(int(r / n), int(g / n), int(b / n), int(a / n)) : QColor();
}

void sendMiniMouse(QWidget &widget, QEvent::Type type, const QPointF &local, const QPointF &global,
                   Qt::MouseButton button, Qt::MouseButtons buttons) {
    QMouseEvent event(type, local, global, button, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(&widget, &event);
}

QString rgbaText(const QColor &color) {
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha());
}

QString issue269Clock(qint64 milliseconds) {
    const qint64 seconds = qMax<qint64>(0, milliseconds) / 1000;
    return QStringLiteral("%1:%2").arg(seconds / 60, 2, 10, QLatin1Char('0')).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

struct Issue269ChangedMask {
    QList<QPoint> points;
    QRect bounds;
};

Issue269ChangedMask issue269ChangedMask(const QImage &first, const QImage &second) {
    Issue269ChangedMask mask;
    if (first.size() != second.size()) return mask;
    for (int y = 0; y < first.height(); ++y) {
        for (int x = 0; x < first.width(); ++x) {
            if (first.pixel(x, y) != second.pixel(x, y)) {
                const QPoint point(x, y);
                mask.points.append(point);
                mask.bounds = mask.bounds.isNull() ? QRect(point, QSize(1, 1)) : mask.bounds.united(QRect(point, QSize(1, 1)));
            }
        }
    }
    return mask;
}
}

bool checkIssue269DesktopMini(const QString &root) {
    bool ok = true;
    const auto expect = [&ok](bool condition, const QString &message) {
        if (condition) qInfo().noquote() << "PASS: issue269 frosted mini" << message;
        else { qCritical().noquote() << "FAIL: issue269 frosted mini" << message; ok = false; }
        return condition;
    };
    QTemporaryDir temp;
    if (!expect(temp.isValid(), QStringLiteral("隔离夹具目录可用"))) return false;
    auto writeWave = [&](const QString &name, const QByteArray &bytes) {
        const QString path = temp.filePath(QStringLiteral("fixtures/") + name);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() ? path : QString();
    };
    const QString audioPath = writeWave(QStringLiteral("199.wav"), issue269Wave("Alpha", "Rhine Artist"));
    const QString betaPath = writeWave(QStringLiteral("200.wav"), issue269Wave("Beta", "Second Artist"));
    if (!expect(!audioPath.isEmpty() && !betaPath.isEmpty(), QStringLiteral("两首隔离 WAV 已写入"))) return false;

    Engine engine(root, true);
    if (!expect(engine.app != nullptr, QStringLiteral("隔离离线 Engine 可用"))) return false;
    const QString platformName = QGuiApplication::platformName();
    const QList<QAudioDevice> outputDevices = QMediaDevices::audioOutputs();
    const QAudioDevice defaultOutput = QMediaDevices::defaultAudioOutput();
    const bool headlessPlatform = platformName == QLatin1String("offscreen") || platformName == QLatin1String("minimal");
    const bool realOutputAvailable = !headlessPlatform && !defaultOutput.isNull() && !outputDevices.isEmpty();
    const auto hostAudioText = [&engine]() {
        const QVariantMap hostState = engine.host.mediaState();
        return QStringLiteral("requested=%1 playing=%2 error=%3 position=%4")
            .arg(hostState.value(QStringLiteral("requested")).toBool() ? QStringLiteral("true") : QStringLiteral("false"),
                 hostState.value(QStringLiteral("playing")).toBool() ? QStringLiteral("true") : QStringLiteral("false"),
                 hostState.value(QStringLiteral("error")).toString().isEmpty() ? QStringLiteral("<empty>")
                                                                              : hostState.value(QStringLiteral("error")).toString())
            .arg(hostState.value(QStringLiteral("position")).toDouble(), 0, 'f', 1);
    };
    qInfo().noquote() << "issue269 audio probe: platformName=" << platformName << "outputCount=" << outputDevices.size()
                      << "defaultOutput=" << defaultOutput.description() << hostAudioText();
    if (!realOutputAvailable) {
        qInfo().noquote() << "SKIP: issue269 real audio playback requires an available non-headless output device:"
                          << "platformName=" << platformName << "outputCount=" << outputDevices.size()
                          << "defaultOutputNull=" << defaultOutput.isNull() << "headless=" << headlessPlatform;
    }
    auto &music = engine.app->music;
    music.provider = QStringLiteral("local");
    music.providerVariant.clear();
    music.api.provider = QStringLiteral("local");
    music.status.clear();
    music.collections = std::make_unique<LocalCollections>(QStringLiteral("local"), temp.filePath(QStringLiteral("collections.json")));
    music.local = std::make_unique<LocalMusicLibrary>(temp.filePath(QStringLiteral("index")), false);
    QObject::connect(music.local.get(), &LocalMusicLibrary::changed, &music, [&music] { if (music.isLocal()) music.refreshLocal(); });
    music.importLocal(QStringList{audioPath, betaPath});
    if (!expect(waitFor([&] { return !music.local->busy && music.local->songs().size() == 2; }, 10000), QStringLiteral("两首真实本地曲目已索引"))) return false;
    QJsonObject alpha, beta;
    for (const auto &entry : music.local->songs()) {
        const QJsonObject song = entry.toObject();
        if (song.value(QStringLiteral("title")).toString() == QStringLiteral("Alpha")) alpha = song;
        if (song.value(QStringLiteral("title")).toString() == QStringLiteral("Beta")) beta = song;
    }
    if (!expect(!alpha.isEmpty() && !beta.isEmpty(), QStringLiteral("Alpha/Beta 身份可区分"))) return false;
    music.refreshLocal();
    music.refreshArchive();
    const QString longTitle = QStringLiteral("Magic Theorem (Instrumental) - Extended Version");
    const QString artistName = QStringLiteral("Rhine Artist");
    alpha[QStringLiteral("title")] = longTitle;
    alpha[QStringLiteral("artist")] = artistName;
    alpha[QStringLiteral("quality")] = QStringLiteral("Lossless");
    auto &player = music.player;
    player.queue.replace(QJsonArray{alpha, beta}, alpha);
    player.current = alpha;
    player.loading = false;
    player.failed = false;
    player.state = QJsonObject{{QStringLiteral("requested"), true}, {QStringLiteral("playing"), true},
                               {QStringLiteral("position"), 15000.0}, {QStringLiteral("duration"), 227900.0},
                               {QStringLiteral("seekable"), true}};
    emit player.changed();
    const auto pinModelState = [&player](double position, bool playing) {
        player.state = QJsonObject{{QStringLiteral("requested"), true}, {QStringLiteral("playing"), playing},
                                   {QStringLiteral("position"), position}, {QStringLiteral("duration"), 227900.0},
                                   {QStringLiteral("seekable"), true}};
        emit player.changed();
    };

    QWindow mainWindow;
    mainWindow.resize(800, 600);
    DesktopMiniPlayer mini(&mainWindow, &engine);
    mini.setAttribute(Qt::WA_DontShowOnScreen, true);
    struct NamedButton { QString name; QAbstractButton *button; };
    const QList<NamedButton> buttons{
        {QStringLiteral("back"), mini.findChild<QAbstractButton *>(QStringLiteral("miniBackButton"))},
        {QStringLiteral("previous"), mini.findChild<QAbstractButton *>(QStringLiteral("miniPreviousButton"))},
        {QStringLiteral("play"), mini.findChild<QAbstractButton *>(QStringLiteral("miniPlayButton"))},
        {QStringLiteral("next"), mini.findChild<QAbstractButton *>(QStringLiteral("miniNextButton"))},
        {QStringLiteral("like"), mini.findChild<QAbstractButton *>(QStringLiteral("miniLikeButton"))},
    };
    bool allButtons = true;
    for (const auto &entry : buttons) allButtons &= entry.button != nullptr;
    if (!expect(allButtons, QStringLiteral("五个原生按钮存在"))) return false;
    QAbstractButton *back = buttons[0].button, *previous = buttons[1].button, *play = buttons[2].button,
                     *next = buttons[3].button, *like = buttons[4].button;

    const QVariantMap beforePerf = engine.performance();
    const quint64 stepsBefore = engine.steps();
    const quint64 sceneBefore = engine.sceneUpdates();
    const quint64 hudBefore = engine.hudUpdates();
    if (!expect(mini.enterMini() && mini.isActive() && mini.isVisible(), QStringLiteral("enterMini 激活原生小窗"))) return false;
    QCoreApplication::processEvents();
    const QVariantMap enteredPerf = engine.performance();
    const quint64 enteredPolls = enteredPerf.value(QStringLiteral("mediaPolls")).toULongLong();
    const bool heartbeatAdvanced = waitFor([&] {
        const QVariantMap perf = engine.performance();
        return perf.value(QStringLiteral("mediaTimerActive")).toBool() &&
               perf.value(QStringLiteral("mediaPolls")).toULongLong() >= enteredPolls + 2;
    }, 2400);
    const QVariantMap activePerf = engine.performance();
    expect(heartbeatAdvanced, QStringLiteral("Mini 激活期间真实媒体心跳推进 mediaPolls=%1→%2")
               .arg(enteredPolls).arg(activePerf.value(QStringLiteral("mediaPolls")).toULongLong()));
    expect(!activePerf.value(QStringLiteral("timerActive")).toBool(), QStringLiteral("Mini 激活期间主场景 timerActive=false"));
    expect(engine.steps() == stepsBefore && engine.sceneUpdates() == sceneBefore && engine.hudUpdates() == hudBefore,
           QStringLiteral("Mini 激活期间主场景 steps/scene/hud 不推进 %1/%2/%3 → %4/%5/%6")
               .arg(stepsBefore).arg(sceneBefore).arg(hudBefore).arg(engine.steps()).arg(engine.sceneUpdates()).arg(engine.hudUpdates()));
    expect(activePerf.value(QStringLiteral("renderFrames")).toULongLong() == beforePerf.value(QStringLiteral("renderFrames")).toULongLong(),
           QStringLiteral("仅 Mini 自绘未伪增 GPU renderFrames"));
    const QRect available = mini.screen() ? mini.screen()->availableGeometry() : QRect(0, 0, 1280, 760);
    qInfo().noquote() << "issue269 environment: systemDark=" << engine.host.systemDark() << "available=" << available
                      << "cursor=" << int(mini.cursor().shape()) << "realOutputAvailable=" << realOutputAvailable
                      << hostAudioText();

    // Bound to the public widget geometry and actual mouse delivery, not the player's internal new shape.
    const auto inspectLayoutButtons = [&](const QSize &size, const QString &label) {
        QList<QRect> rects;
        bool all = true;
        for (const auto &entry : buttons) {
            const QRect r = entry.button->geometry();
            rects.append(r);
            const bool nonDegenerate = r.width() >= 16 && r.height() >= 16;
            const bool inside = !r.isEmpty() && QRect(QPoint(0, 0), size).contains(r, true);
            const QPoint center = r.center();
            QWidget *hit = mini.childAt(center);
            const bool centerHits = hit == entry.button;
            bool pressed = false;
            if (centerHits) {
                const QPointF global = mini.mapToGlobal(center);
                QMouseEvent press(QEvent::MouseButtonPress, entry.button->mapFromGlobal(global), global,
                                  Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(entry.button, &press);
                pressed = entry.button->isDown();
                const QPointF outside(-64.0, -64.0);
                const QPointF outsideGlobal = entry.button->mapToGlobal(outside.toPoint());
                QMouseEvent move(QEvent::MouseMove, outside, outsideGlobal, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(entry.button, &move);
                QMouseEvent release(QEvent::MouseButtonRelease, outside, outsideGlobal, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(entry.button, &release);
            }
            const bool released = !entry.button->isDown();
            const bool visibleAndEnabled = entry.button->isVisible() && entry.button->isEnabled();
            const QString detail = QStringLiteral("%1 %2×%3 %4 rect=%5,%6 %7×%8 inside=%9 centerHits=%10 pressed=%11 released=%12 visible=%13 enabled=%14")
                .arg(label).arg(size.width()).arg(size.height()).arg(entry.name).arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height())
                .arg(inside).arg(centerHits).arg(pressed).arg(released).arg(entry.button->isVisible()).arg(entry.button->isEnabled());
            qInfo().noquote() << "issue269 layout hit" << detail;
            const bool good = nonDegenerate && inside && centerHits && pressed && released && visibleAndEnabled;
            expect(good, detail);
            all &= good;
        }
        // In compact rows dozens of pixels used to be lost to overlaps; retain real separation, not just containment.
        for (int i = 0; i < rects.size(); ++i) {
            for (int j = i + 1; j < rects.size(); ++j) {
                const bool separate = !rects[i].intersects(rects[j]);
                if (!separate || !expect(separate, QStringLiteral("%1 %2×%3 按钮 %4/%5 区域不相交").arg(label).arg(size.width()).arg(size.height()).arg(buttons[i].name, buttons[j].name))) all = false;
            }
        }
        for (int i = 1; i < rects.size(); ++i) {
            const bool ordered = rects[i - 1].right() < rects[i].left();
            if (!ordered || !expect(ordered, QStringLiteral("%1 %2×%3 按钮 %4 在 %5 左侧").arg(label).arg(size.width()).arg(size.height()).arg(buttons[i - 1].name, buttons[i].name))) all = false;
        }
        return all;
    };

    expect(mini.size() == QSize(400, 64), QStringLiteral("默认 compact 为 400×64，实测 %1×%2").arg(mini.width()).arg(mini.height()));
    expect(available.contains(mini.geometry()), QStringLiteral("默认位置在屏幕可用区内 pos=%1,%2 size=%3×%4 available=%5,%6 %7×%8")
               .arg(mini.x()).arg(mini.y()).arg(mini.width()).arg(mini.height()).arg(available.x()).arg(available.y()).arg(available.width()).arg(available.height()));
    inspectLayoutButtons(QSize(400, 64), QStringLiteral("compact-default"));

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
    const auto captureAppearance = [&](const QString &name) {
        QCoreApplication::processEvents();
        pinModelState(15000.0, true);
        QImage image = mini.grab().toImage().convertToFormat(QImage::Format_ARGB32);
        const QColor surface = meanMiniColor(image, QRect(70, 4, 310, 6));
        const int luminance = (surface.red() + surface.green() + surface.blue()) / 3;
        qInfo().noquote() << "issue269 appearance" << name << "surface=" << rgbaText(surface) << "luminance=" << luminance;
        expect(image.size() == QSize(400, 64), QStringLiteral("%1 grab 实际绘制尺寸与 compact 一致").arg(name));
        return surface;
    };
    const QColor defaultSurface = captureAppearance(QStringLiteral("compact-default"));
    const int defaultLuminance = (defaultSurface.red() + defaultSurface.green() + defaultSurface.blue()) / 3;
    expect(defaultSurface.red() > defaultSurface.blue() + 3 && defaultSurface.alpha() >= 220, QStringLiteral("默认桌面外觀走 classic 暖色面而非磨砂：%1").arg(rgbaText(defaultSurface)));
    expect(engine.host.systemDark() ? defaultLuminance < 110 : defaultLuminance > 130, QStringLiteral("默认 classic 随系统明暗：%1").arg(rgbaText(defaultSurface)));

    chooseAppearance(QStringLiteral("dark"), QStringLiteral("classic"));
    const QColor classicDark = captureAppearance(QStringLiteral("compact-classic-dark"));
    expect((classicDark.red() + classicDark.green() + classicDark.blue()) / 3 < 110 && classicDark.red() > classicDark.blue() + 3,
           QStringLiteral("显式 dark/classic 为暖炭面而非冷蓝磨砂：%1").arg(rgbaText(classicDark)));
    chooseAppearance(QStringLiteral("light"), QStringLiteral("classic"));
    const QColor classicLight = captureAppearance(QStringLiteral("compact-classic-light"));
    expect((classicLight.red() + classicLight.green() + classicLight.blue()) / 3 > 130 && classicLight.red() > classicLight.blue() + 3,
           QStringLiteral("显式 light/classic 为象牙暖浅面而非磨砂：%1").arg(rgbaText(classicLight)));
    chooseAppearance(QStringLiteral("dark"), QStringLiteral("glass"));
    const QColor glassDark = captureAppearance(QStringLiteral("compact-glass-dark"));
    expect((glassDark.red() + glassDark.green() + glassDark.blue()) / 3 < 110 && glassDark.blue() > glassDark.red() + 5 && glassDark.green() > glassDark.red(),
           QStringLiteral("dark/glass 为冷蓝近黑磨砂：%1").arg(rgbaText(glassDark)));
    chooseAppearance(QStringLiteral("light"), QStringLiteral("glass"));
    const QColor glassLight = captureAppearance(QStringLiteral("compact-glass-light"));
    expect((glassLight.red() + glassLight.green() + glassLight.blue()) / 3 < 110 && glassLight.blue() > glassLight.red() + 5 && glassLight.green() > glassLight.red(),
           QStringLiteral("light/glass 仍保持冷蓝近黑磨砂且不被暖浅主题覆盖：%1").arg(rgbaText(glassLight)));
    const QImage compactIdle = mini.grab().toImage().convertToFormat(QImage::Format_ARGB32);
    const QColor compactCorner = compactIdle.pixelColor(0, 0);
    qInfo().noquote() << "issue269 compact active surface=" << rgbaText(glassLight) << "corner=" << rgbaText(compactCorner);
    expect(compactCorner.alpha() <= 32 && compactIdle.pixelColor(200, 5).alpha() >= 200,
           QStringLiteral("圆角外透明、内部保留磨砂半透明面：角=%1 内=%2").arg(rgbaText(compactCorner), rgbaText(compactIdle.pixelColor(200, 5))));

    const auto primarySamples = [&](const QSize &size) {
        const QImage image = mini.grab().toImage().convertToFormat(QImage::Format_ARGB32);
        const QRect r = play->geometry();
        const QPointF center(r.x() + r.width() / 2.0, r.y() + r.height() / 2.0);
        const qreal radius = qMin(r.width(), r.height()) / 2.0 - 1.0;
        QList<QColor> samples;
        for (const QPointF &factor : {QPointF(-0.58, -0.48), QPointF(0.58, -0.48), QPointF(-0.58, 0.48), QPointF(0.58, 0.48)})
            samples.append(image.pixelColor(qRound(center.x() + radius * factor.x()), qRound(center.y() + radius * factor.y())));
        int red = 0, green = 0, blue = 0;
        for (const QColor &c : samples) { red += c.red(); green += c.green(); blue += c.blue(); }
        const QColor averaged(red / samples.size(), green / samples.size(), blue / samples.size());
        qInfo().noquote() << "issue269" << size << "primary face average=" << rgbaText(averaged) << "rect=" << r;
        return averaged;
    };
    const auto isIcy = [](const QColor &face) {
        return (face.red() + face.green() + face.blue()) / 3 > 170 && face.blue() >= face.red() - 4 && face.blue() >= 210;
    };
    const auto expectIcyPrimary = [&](const QSize &size) {
        const QColor face = primarySamples(size);
        expect(isIcy(face), QStringLiteral("%1×%2 磨砂态唯一主按钮为高明度冰白/淡蓝圆：%3").arg(size.width()).arg(size.height()).arg(rgbaText(face)));
    };
    pinModelState(15000.0, true);
    expectIcyPrimary(QSize(400, 64));

    // The media timer above adopts the idle host snapshot. Install a controllable model state and
    // observe the direct player.changed -> refresh path without yielding to timer events.
    pinModelState(15000.0, true);
    const QString expectedTitle = longTitle + QStringLiteral(" — Rhine Mini 播放器");
    expect(mini.windowTitle() == expectedTitle, QStringLiteral("完整标题进入窗口标题：") + mini.windowTitle());
    expect(mini.accessibleDescription().contains(longTitle) && mini.accessibleDescription().contains(artistName),
           QStringLiteral("无障碍语义保留完整标题与歌手：") + mini.accessibleDescription());
    const qint64 descriptionPosition = qint64(player.state.value(QStringLiteral("position")).toDouble());
    const qint64 descriptionDuration = qint64(player.state.value(QStringLiteral("duration")).toDouble());
    const QString expectedProgress = issue269Clock(descriptionPosition) + QStringLiteral(" / ") + issue269Clock(descriptionDuration);
    expect(mini.accessibleDescription().contains(expectedProgress),
           QStringLiteral("无障碍描述含当前模型进度 %1：%2").arg(expectedProgress, mini.accessibleDescription()));
    expect(play->accessibleName() == QStringLiteral("暂停") && play->isEnabled() && previous->isEnabled() && next->isEnabled(),
           QStringLiteral("模型播放态主按钮为暂停且切歌可用"));
    expect(like->isEnabled() && like->toolTip() == QStringLiteral("喜欢歌曲") &&
               like->accessibleDescription() == QStringLiteral("未喜欢"),
           QStringLiteral("可喜欢本地曲目初始为可用未喜欢：") + like->toolTip() + QStringLiteral("/") + like->accessibleDescription());

    // Restrained secondary chrome: remove that child while painting the compact frame and compare samples
    // inside its face. A filled disc/dim neighboring surface would change these pixels.
    {
        previous->hide();
        const QImage withoutPrevious = mini.grab().toImage().convertToFormat(QImage::Format_ARGB32);
        previous->show();
        const QImage withPrevious = mini.grab().toImage().convertToFormat(QImage::Format_ARGB32);
        const QPoint center = previous->geometry().center();
        int changed = 0;
        for (const QPoint &offset : {QPoint(-10, -6), QPoint(10, -6), QPoint(-10, 6), QPoint(10, 6)}) {
            const QPoint p = center + offset;
            if (p.x() >= 0 && p.x() < withPrevious.width() && p.y() >= 0 && p.y() < withPrevious.height() &&
                withPrevious.pixel(p) != withoutPrevious.pixel(p)) ++changed;
        }
        expect(previous->isVisible() && changed == 0,
               QStringLiteral("未 hover 的次按钮保持克制无实心圆底，采样变化像素=%1").arg(changed));
    }

    // No real audio is loaded on this path. grab() paints immediately after the real player.changed
    // signal, so a media timer cannot merge an idle host snapshot between set and paint.
    pinModelState(15000.0, true);
    const QImage modelBeforeShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    expect(mini.accessibleDescription().contains(QStringLiteral("00:15 / 03:47")),
           QStringLiteral("模型播放态进度进入无障碍描述：") + mini.accessibleDescription());
    pinModelState(90000.0, true);
    const QImage modelAfterShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    expect(player.state.value(QStringLiteral("position")).toDouble() == 90000.0 &&
               mini.accessibleDescription().contains(QStringLiteral("01:30 / 03:47")),
           QStringLiteral("player.changed 后 Mini 刷新到模型位置 90000：") + mini.accessibleDescription());
    expect(issue269ChangedPixels(modelBeforeShot, modelAfterShot, QRect(24, 57, 352, 5)) > 0,
           QStringLiteral("无真实音频加载时，compact 进度条经 player.changed 自绘并随模型 position 变化"));

    player.current = alpha;
    pinModelState(15000.0, true);
    const QImage initialShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    QJsonObject retitled = alpha;
    retitled[QStringLiteral("title")] = QStringLiteral("Short Title");
    player.current = retitled;
    emit player.changed();
    const QImage titleShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    expect(issue269ChangedPixels(initialShot, titleShot, QRect(68, 10, 132, 26)) > 0,
           QStringLiteral("compact 标题像素随真实模型重绘"));
    player.current = alpha;
    pinModelState(15000.0, true);

    // Sweep the real render path at aspect ratios that select compact, wide and centered layouts.
    const QList<QSize> layoutSizes{
        QSize(400, 64), QSize(320, 64), QSize(463, 117), QSize(459, 199),
        QSize(900, 120), QSize(360, 300), QSize(620, 360),
    };
    const auto renderFor = [&](const QString &title, const QString &artist) {
        QJsonObject current = alpha;
        current[QStringLiteral("title")] = title;
        current[QStringLiteral("artist")] = artist;
        player.current = current;
        pinModelState(15000.0, true);
        return mini.grab().toImage().convertToFormat(QImage::Format_ARGB32);
    };
    const auto overlapCount = [](const Issue269ChangedMask &mask, const QList<QRect> &rects) {
        int count = 0;
        for (const QPoint &point : mask.points) {
            for (const QRect &rect : rects) if (rect.contains(point)) { ++count; break; }
        }
        return count;
    };
    const auto runLayoutMatrix = [&](const QString &mode, bool glass) {
        for (const QSize &size : layoutSizes) {
            mini.resize(size);
            QCoreApplication::processEvents();
            player.current = alpha;
            pinModelState(15000.0, true);
            const QString label = QStringLiteral("%1-%2x%3").arg(mode).arg(size.width()).arg(size.height());
            expect(mini.size() == size, QStringLiteral("%1 实际尺寸=%2×%3").arg(label).arg(mini.width()).arg(mini.height()));
            if (mini.size() != size) continue;
            inspectLayoutButtons(size, label);

            QList<QRect> buttonRects;
            for (const auto &entry : buttons) {
                entry.button->hide();
                buttonRects.append(entry.button->geometry());
            }
            const QImage titleBlank = renderFor(QStringLiteral(" "), artistName);
            const QImage complete = renderFor(longTitle, artistName);
            const QImage artistBlank = renderFor(longTitle, QStringLiteral(" "));
            const Issue269ChangedMask titleHidden = issue269ChangedMask(titleBlank, complete);
            const Issue269ChangedMask artistHidden = issue269ChangedMask(artistBlank, complete);
            const int titleOnButtonsHidden = overlapCount(titleHidden, buttonRects);
            const int artistOnButtonsHidden = overlapCount(artistHidden, buttonRects);
            qInfo().noquote() << "issue269 layout text" << label
                              << "titlePixels=" << titleHidden.points.size() << "titleBounds=" << titleHidden.bounds
                              << "titleOverlap=" << titleOnButtonsHidden
                              << "artistPixels=" << artistHidden.points.size() << "artistBounds=" << artistHidden.bounds
                              << "artistOverlap=" << artistOnButtonsHidden;

            for (const auto &entry : buttons) entry.button->show();
            player.current = alpha;
            pinModelState(15000.0, true);
            const QImage finalComplete = renderFor(longTitle, artistName);
            const QImage finalTitleBlank = renderFor(QStringLiteral(" "), artistName);
            const QImage finalArtistBlank = renderFor(longTitle, QStringLiteral(" "));
            const Issue269ChangedMask titleVisible = issue269ChangedMask(finalTitleBlank, finalComplete);
            const Issue269ChangedMask artistVisible = issue269ChangedMask(finalArtistBlank, finalComplete);
            const int titleOnButtonsVisible = overlapCount(titleVisible, buttonRects);
            const int artistOnButtonsVisible = overlapCount(artistVisible, buttonRects);
            qInfo().noquote() << "issue269 layout final glyphs" << label
                              << "titleVisiblePixels=" << titleVisible.points.size()
                              << "titleOverlap=" << titleOnButtonsVisible
                              << "artistVisiblePixels=" << artistVisible.points.size()
                              << "artistOverlap=" << artistOnButtonsVisible;
            expect(titleHidden.points.size() > 0 && titleOnButtonsHidden == 0 &&
                       titleVisible.points.size() == titleHidden.points.size() && titleOnButtonsVisible == 0,
                   QStringLiteral("%1 标题真实字形可见且不被任一按钮覆盖 hidden=%2 visible=%3 overlap=%4/%5 bounds=%6,%7 %8×%9")
                       .arg(label).arg(titleHidden.points.size()).arg(titleVisible.points.size())
                       .arg(titleOnButtonsHidden).arg(titleOnButtonsVisible)
                       .arg(titleHidden.bounds.x()).arg(titleHidden.bounds.y()).arg(titleHidden.bounds.width()).arg(titleHidden.bounds.height()));
            expect(artistHidden.points.size() > 0 && artistOnButtonsHidden == 0 &&
                       artistVisible.points.size() == artistHidden.points.size() && artistOnButtonsVisible == 0,
                   QStringLiteral("%1 歌手真实字形可见且不被任一按钮覆盖 hidden=%2 visible=%3 overlap=%4/%5 bounds=%6,%7 %8×%9")
                       .arg(label).arg(artistHidden.points.size()).arg(artistVisible.points.size())
                       .arg(artistOnButtonsHidden).arg(artistOnButtonsVisible)
                       .arg(artistHidden.bounds.x()).arg(artistHidden.bounds.y()).arg(artistHidden.bounds.width()).arg(artistHidden.bounds.height()));

            player.current = alpha;
            pinModelState(15000.0, true);
            if (glass) {
                expectIcyPrimary(size);
            } else {
                const QColor face = primarySamples(size);
                expect(!isIcy(face), QStringLiteral("%1 非玻璃主按钮保持暖色材质而非借用冰白玻璃态：%2").arg(label, rgbaText(face)));
            }
        }
        mini.resize(QSize(400, 64));
        QCoreApplication::processEvents();
        player.current = alpha;
        pinModelState(15000.0, true);
    };
    chooseAppearance(QStringLiteral("dark"), QStringLiteral("classic"));
    runLayoutMatrix(QStringLiteral("classic-dark"), false);
    chooseAppearance(QStringLiteral("light"), QStringLiteral("glass"));
    runLayoutMatrix(QStringLiteral("glass-light"), true);

    bool realPlaybackReady = false;
    if (realOutputAvailable) {
        engine.host.mediaControl(QStringLiteral("volume"), 0.0);
        const bool audioLoaded = engine.host.mediaLoad(QUrl::fromLocalFile(audioPath).toString(), false, 0, false);
        expect(audioLoaded, QStringLiteral("真实输出可用时测试 WAV 可交给后端加载"));
        if (audioLoaded) {
            const bool requested = waitFor([&] {
                return engine.host.mediaState().value(QStringLiteral("requested")).toBool() &&
                       player.state.value(QStringLiteral("requested")).toBool();
            }, 2000);
            realPlaybackReady = requested;
            expect(requested, QStringLiteral("真实输出加载后 host/model requested=true：") + hostAudioText());
            QCoreApplication::processEvents();
            const double liveStartPosition = player.state.value(QStringLiteral("position")).toDouble();
            const QImage liveBeforeShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
            const bool liveAdvanced = requested && waitFor([&] {
                return player.playIntent() && player.state.contains(QStringLiteral("position")) &&
                       player.state.value(QStringLiteral("position")).toDouble() >= liveStartPosition + 600.0;
            }, 4000);
            QCoreApplication::processEvents();
            const QImage liveAfterShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
            qInfo().noquote() << "issue269 real audio after wait:" << hostAudioText()
                              << "model.position=" << player.state.value(QStringLiteral("position")).toDouble();
            expect(liveAdvanced && engine.host.mediaState().value(QStringLiteral("requested")).toBool(),
                   QStringLiteral("真实输出播放期间模型进度自行推进 %1→%2；%3")
                       .arg(liveStartPosition, 0, 'f', 1)
                       .arg(player.state.value(QStringLiteral("position")).toDouble(), 0, 'f', 1)
                       .arg(hostAudioText()));
            expect(liveAdvanced && issue269ChangedPixels(liveBeforeShot, liveAfterShot, QRect(24, 57, 352, 5)) > 0,
                   QStringLiteral("真实输出播放期间 compact 进度条随 host 推进自更新重绘"));
        }
    }

    const QString alphaId = alpha.value(QStringLiteral("id")).toString();
    const QImage beforeLikeShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    like->click();
    const bool likedSettled = waitFor([&] {
        return music.collections->isLiked(alphaId) && mini.accessibleDescription().contains(QStringLiteral("已加入喜欢"));
    }, 1500);
    const QImage likedShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    expect(music.collections->isLiked(alphaId), QStringLiteral("点击喜欢实际写入隔离 collections"));
    expect(like->toolTip() == QStringLiteral("取消喜欢") && like->accessibleDescription() == QStringLiteral("已喜欢"),
           QStringLiteral("喜欢后按钮提示/无障碍同步：") + like->toolTip() + QStringLiteral("/") + like->accessibleDescription());
    expect(likedSettled && issue269ChangedPixels(beforeLikeShot, likedShot, QRect(64, 30, 136, 22)) > 0,
           QStringLiteral("喜欢反馈在 compact 状态文字区域与按钮重绘：") + mini.accessibleDescription());
    like->click();
    const bool unlikedSettled = waitFor([&] {
        return !music.collections->isLiked(alphaId) && mini.accessibleDescription().contains(QStringLiteral("已从喜欢的歌曲移除"));
    }, 1500);
    expect(unlikedSettled && !music.collections->isLiked(alphaId) && like->toolTip() == QStringLiteral("喜欢歌曲") &&
               like->accessibleDescription() == QStringLiteral("未喜欢"),
           QStringLiteral("再次点击取消喜欢并同步最终状态：") + mini.accessibleDescription());

    if (realPlaybackReady) {
        const bool initiallyRequested = engine.host.mediaState().value(QStringLiteral("requested")).toBool();
        expect(initiallyRequested, QStringLiteral("静音测试音频已进入播放态"));
        play->click();
        const bool paused = waitFor([&] {
            const bool hostRequested = engine.host.mediaState().value(QStringLiteral("requested")).toBool();
            const bool modelRequested = player.state.value(QStringLiteral("requested")).toBool();
            return !hostRequested && !modelRequested && !player.playIntent() && play->accessibleName() == QStringLiteral("播放");
        }, 3500);
        expect(paused, QStringLiteral("点击暂停后 host/model/intent/按钮统一暂停：host=%1 model=%2 intent=%3 name=%4")
                   .arg(engine.host.mediaState().value(QStringLiteral("requested")).toBool())
                   .arg(player.state.value(QStringLiteral("requested")).toBool()).arg(player.playIntent()).arg(play->accessibleName()));
        play->click();
        const bool resumed = waitFor([&] {
            const bool hostRequested = engine.host.mediaState().value(QStringLiteral("requested")).toBool();
            const bool modelRequested = player.state.value(QStringLiteral("requested")).toBool();
            return hostRequested && modelRequested && player.playIntent() && play->accessibleName() == QStringLiteral("暂停");
        }, 3500);
        expect(resumed, QStringLiteral("再次点击播放后 host/model/intent/按钮统一恢复：host=%1 model=%2 intent=%3 name=%4")
                   .arg(engine.host.mediaState().value(QStringLiteral("requested")).toBool())
                   .arg(player.state.value(QStringLiteral("requested")).toBool()).arg(player.playIntent()).arg(play->accessibleName()));
    }

    const QString betaId = beta.value(QStringLiteral("id")).toString();
    QCoreApplication::processEvents();
    const QImage beforeNextShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    next->click();
    const bool movedNext = waitFor([&] { return player.current.value(QStringLiteral("id")).toString() == betaId; }, 3000);
    QCoreApplication::processEvents();
    const QImage betaShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    expect(movedNext && mini.windowTitle().contains(QStringLiteral("Beta")),
           QStringLiteral("点击下一首切换真实播放模型：") + mini.windowTitle());
    expect(issue269ChangedPixels(beforeNextShot, betaShot, QRect(68, 10, 132, 36)) > 0,
           QStringLiteral("切歌后最终标题/歌手像素改变"));
    const bool betaReady = waitFor([&] {
        return player.current.value(QStringLiteral("id")).toString() == betaId && !player.loading && !player.failed;
    }, 3000);
    QCoreApplication::processEvents();
    const QImage betaBeforeStale = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    emit music.favoriteFeedback(QStringLiteral("已设为喜爱"));
    QCoreApplication::processEvents();
    const QImage betaAfterStale = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    expect(betaReady && !music.collections->isLiked(betaId) && like->accessibleDescription() == QStringLiteral("未喜欢"),
           QStringLiteral("切歌后 Beta 自身收藏状态仍未喜欢"));
    expect(!mini.accessibleDescription().contains(QStringLiteral("已设为喜爱")) &&
               issue269ChangedPixels(betaBeforeStale, betaAfterStale, QRect(68, 10, 132, 38)) == 0,
           QStringLiteral("Alpha 迟到的收藏反馈不串到 Beta 最终画面/无障碍状态：") + mini.accessibleDescription());
    previous->click();
    const bool movedPrevious = waitFor([&] {
        return player.current.value(QStringLiteral("id")).toString() == alphaId && !player.loading && !player.failed &&
               like->accessibleDescription() == QStringLiteral("未喜欢") && like->toolTip() == QStringLiteral("喜欢歌曲");
    }, 3000);
    QCoreApplication::processEvents();
    expect(movedPrevious && mini.windowTitle() == expectedTitle && !music.collections->isLiked(alphaId),
           QStringLiteral("点击上一首回到首曲并保留已取消收藏：") + mini.windowTitle() + QStringLiteral(" / ") + like->accessibleDescription());
    expect(!mini.accessibleDescription().contains(QStringLiteral("已加入喜欢")) &&
               !mini.accessibleDescription().contains(QStringLiteral("已从喜欢")),
           QStringLiteral("切回首曲不残留 Beta 期间的收藏反馈：") + mini.accessibleDescription());

    // Synchronizing, unknown-account state, and unavailable mutation each reach the real controls.
    music.writeLoading = true;
    emit music.changed();
    QCoreApplication::processEvents();
    expect(!like->isEnabled() && play->isEnabled() && previous->isEnabled() && next->isEnabled() &&
               like->toolTip() == QStringLiteral("正在同步喜欢状态") &&
               mini.accessibleDescription().contains(QStringLiteral("同步中…")),
           QStringLiteral("写库同步仅禁用喜欢并保留播放/切歌，同时显示同步中：%1 / %2")
               .arg(like->toolTip(), mini.accessibleDescription()));
    music.writeLoading = false;
    emit music.changed();
    QCoreApplication::processEvents();

    const QString originalProvider = music.provider;
    const QJsonObject originalCurrent = player.current;
    const auto serviceCurrent = [&](const QString &provider) {
        QJsonObject value = originalCurrent;
        value[QStringLiteral("provider")] = provider;
        return value;
    };
    music.provider = QStringLiteral("siren");
    music.uid = QStringLiteral("fixture-listener");
    music.likedIDs.reset();
    player.current = serviceCurrent(QStringLiteral("siren"));
    emit player.changed();
    QCoreApplication::processEvents();
    expect(like->isEnabled() && like->accessibleDescription() == QStringLiteral("喜欢状态未知") &&
               like->toolTip() == QStringLiteral("喜欢状态未知，点击后由音乐服务确认"),
           QStringLiteral("无本地喜欢快照的已登录服务显示 unknown 且仍可操作：") + like->accessibleDescription() + QStringLiteral(" / ") + like->toolTip());

    music.provider = QStringLiteral("fixture-readonly");
    music.uid.clear();
    music.likedIDs.reset();
    player.current = serviceCurrent(QStringLiteral("fixture-readonly"));
    emit player.changed();
    QCoreApplication::processEvents();
    expect(!like->isEnabled() && like->toolTip() == QStringLiteral("当前账号或服务不可喜欢歌曲") &&
               like->accessibleDescription() == QStringLiteral("喜欢状态未知"),
           QStringLiteral("无 mutation 能力时禁用喜欢并保留未知态：") + like->toolTip() + QStringLiteral(" / ") + like->accessibleDescription());

    music.provider = originalProvider;
    music.uid.clear();
    player.current = originalCurrent;
    emit player.changed();
    QCoreApplication::processEvents();
    expect(like->isEnabled() && like->accessibleDescription() == QStringLiteral("未喜欢"),
           QStringLiteral("恢复本地服务后喜欢控件回到可操作已知状态"));
    emit music.changed();
    QCoreApplication::processEvents();

    chooseAppearance(QStringLiteral("dark"), QStringLiteral("classic"));
    player.current = alpha;
    pinModelState(15000.0, true);
    const QSize baseSize(qBound(320, 500, qMax(320, available.width() - 180)),
                         qBound(64, 300, qMax(64, available.height() - 180)));
    const QPoint safeOrigin(available.left() + qMax(0, (available.width() - baseSize.width()) / 2),
                            available.top() + qMax(0, (available.height() - baseSize.height()) / 2));
    const auto resetBase = [&]() {
        mini.setGeometry(QRect(safeOrigin, baseSize));
        QCoreApplication::processEvents();
        pinModelState(15000.0, true);
    };
    resetBase();
    qInfo().noquote() << "issue269 resize environment available=" << available << "base=" << mini.geometry();

    struct ResizeCase { QString name; QPointF start; QPoint direction; Qt::CursorShape cursor; };
    const int w = baseSize.width(), h = baseSize.height();
    const QList<ResizeCase> resizeCases{
        {QStringLiteral("左上"), QPointF(0, 0), QPoint(-1, -1), Qt::SizeFDiagCursor},
        {QStringLiteral("上边"), QPointF(w / 2.0, 0), QPoint(0, -1), Qt::SizeVerCursor},
        {QStringLiteral("右上"), QPointF(w - 1, 0), QPoint(1, -1), Qt::SizeBDiagCursor},
        {QStringLiteral("右边"), QPointF(w - 1, h / 2.0), QPoint(1, 0), Qt::SizeHorCursor},
        {QStringLiteral("右下"), QPointF(w - 1, h - 1), QPoint(1, 1), Qt::SizeFDiagCursor},
        {QStringLiteral("下边"), QPointF(w / 2.0, h - 1), QPoint(0, 1), Qt::SizeVerCursor},
        {QStringLiteral("左下"), QPointF(0, h - 1), QPoint(-1, 1), Qt::SizeBDiagCursor},
        {QStringLiteral("左边"), QPointF(0, h / 2.0), QPoint(-1, 0), Qt::SizeHorCursor},
    };
    const quint64 generationBefore = like->property("_rhineMiniLikeGeneration").toULongLong();
    const QString idBefore = player.current.value(QStringLiteral("id")).toString();
    const auto expectedResize = [&](const QRect &start, const QPoint &direction, const QPoint &delta) {
        QRect result = start;
        if (direction.x() != 0) {
            const int desired = direction.x() > 0 ? start.width() + delta.x() : start.width() - delta.x();
            const int width = qMax(320, desired);
            result.setWidth(width);
            if (direction.x() < 0) result.moveLeft(start.x() + start.width() - width);
        }
        if (direction.y() != 0) {
            const int desired = direction.y() > 0 ? start.height() + delta.y() : start.height() - delta.y();
            const int height = qMax(64, desired);
            result.setHeight(height);
            if (direction.y() < 0) result.moveTop(start.y() + start.height() - height);
        }
        return result;
    };
    for (const ResizeCase &resize : resizeCases) {
        for (const int phase : {0, 1}) {
            resetBase();
            const QRect startGeometry = mini.geometry();
            const QPoint delta(resize.direction.x() != 0 ? resize.direction.x() * (phase == 0 ? 50 : -80) : 0,
                               resize.direction.y() != 0 ? resize.direction.y() * (phase == 0 ? 40 : -80) : 0);
            const QPointF pressGlobal = mini.mapToGlobal(resize.start.toPoint());
            sendMiniMouse(mini, QEvent::MouseButtonPress, resize.start, pressGlobal, Qt::LeftButton, Qt::LeftButton);
            const QString label = QStringLiteral("%1%2 方向%3,%4")
                                      .arg(resize.name, phase == 0 ? QStringLiteral("外扩") : QStringLiteral("内缩"))
                                      .arg(resize.direction.x()).arg(resize.direction.y());
            expect(mini.cursor().shape() == resize.cursor,
                   QStringLiteral("%1 按下命中边缘并显示对应 cursor=%2 实际=%3").arg(label).arg(int(resize.cursor)).arg(int(mini.cursor().shape())));
            const QPointF targetGlobal = pressGlobal + delta;
            sendMiniMouse(mini, QEvent::MouseMove, mini.mapFromGlobal(targetGlobal.toPoint()), targetGlobal, Qt::NoButton, Qt::LeftButton);
            const QRect expected = expectedResize(startGeometry, resize.direction, delta);
            const QRect actual = mini.geometry();
            const bool anchorOk =
                (resize.direction.x() > 0 ? actual.left() == startGeometry.left() : resize.direction.x() < 0 ? actual.right() == startGeometry.right() : true) &&
                (resize.direction.y() > 0 ? actual.top() == startGeometry.top() : resize.direction.y() < 0 ? actual.bottom() == startGeometry.bottom() : true);
            qInfo().noquote() << "issue269 resize" << label << "delta=" << delta << "start=" << startGeometry
                              << "expected=" << expected << "actual=" << actual << "cursor=" << int(mini.cursor().shape());
            expect(actual == expected && anchorOk,
                   QStringLiteral("%1 连续拖拽几何与相对锚点正确 expected=%2,%3 %4×%5 actual=%6,%7 %8×%9 anchor=%10")
                       .arg(label).arg(expected.x()).arg(expected.y()).arg(expected.width()).arg(expected.height())
                       .arg(actual.x()).arg(actual.y()).arg(actual.width()).arg(actual.height()).arg(anchorOk));
            sendMiniMouse(mini, QEvent::MouseButtonRelease, mini.mapFromGlobal(targetGlobal.toPoint()), targetGlobal, Qt::LeftButton, Qt::NoButton);
            const QPointF inside(baseSize.width() / 2.0, baseSize.height() / 2.0);
            sendMiniMouse(mini, QEvent::MouseMove, inside, mini.mapToGlobal(inside.toPoint()), Qt::NoButton, Qt::NoButton);
        }
    }
    expect(like->property("_rhineMiniLikeGeneration").toULongLong() == generationBefore &&
               player.current.value(QStringLiteral("id")).toString() == idBefore && !music.collections->isLiked(alphaId),
           QStringLiteral("八方向 resize 全程不触发喜欢/切歌/返回"));

    // Narrow but valid form remains above the 320×64 floor when both axes are pulled inward.
    resetBase();
    {
        const QPointF start(w - 1, h - 1);
        const QPointF global = mini.mapToGlobal(start.toPoint());
        sendMiniMouse(mini, QEvent::MouseButtonPress, start, global, Qt::LeftButton, Qt::LeftButton);
        const QPointF target = global + QPointF(-1000, -1000);
        sendMiniMouse(mini, QEvent::MouseMove, mini.mapFromGlobal(target.toPoint()), target, Qt::NoButton, Qt::LeftButton);
        sendMiniMouse(mini, QEvent::MouseButtonRelease, mini.mapFromGlobal(target.toPoint()), target, Qt::LeftButton, Qt::NoButton);
        expect(mini.size() == QSize(320, 64) && mini.pos() == safeOrigin,
               QStringLiteral("过度内缩仍保底 320×64 且左上锚点不漂移 actual=%1,%2 %3×%4").arg(mini.x()).arg(mini.y()).arg(mini.width()).arg(mini.height()));
    }

    // Non-edge, non-button drag still moves the window through normal Qt movement.
    resetBase();
    {
        const QPoint origin = mini.pos();
        const QPointF start(24, h / 2.0);
        const QPointF startGlobal = mini.mapToGlobal(start.toPoint());
        const QPointF delta(43, 29);
        expect(mini.childAt(start.toPoint()) == nullptr, QStringLiteral("窗口移动起点是父画布而非控件子项"));
        sendMiniMouse(mini, QEvent::MouseButtonPress, start, startGlobal, Qt::LeftButton, Qt::LeftButton);
        const QPointF movedGlobal = startGlobal + delta;
        sendMiniMouse(mini, QEvent::MouseMove, mini.mapFromGlobal(movedGlobal.toPoint()), movedGlobal, Qt::NoButton, Qt::LeftButton);
        const bool movedOnly = mini.pos() == origin + delta.toPoint() && mini.size() == baseSize;
        expect(movedOnly, QStringLiteral("内部拖动只移动窗口至 %1,%2，实测 %3,%4 尺寸 %5×%6")
                   .arg(origin.x() + delta.toPoint().x()).arg(origin.y() + delta.toPoint().y()).arg(mini.pos().x()).arg(mini.pos().y()).arg(mini.width()).arg(mini.height()));
        sendMiniMouse(mini, QEvent::MouseButtonRelease, mini.mapFromGlobal(movedGlobal.toPoint()), movedGlobal, Qt::LeftButton, Qt::NoButton);
        sendMiniMouse(mini, QEvent::MouseMove, start, mini.mapToGlobal(start.toPoint()), Qt::NoButton, Qt::NoButton);
    }

    // Runtime placement and dimensions survive hide/reopen; Back and Esc still exit to the main window.
    resetBase();
    {
        const QPoint origin = mini.pos();
        const QPointF start(w - 1, h - 1);
        const QPointF startGlobal = mini.mapToGlobal(start.toPoint());
        const QPointF endGlobal = startGlobal + QPointF(80, 40);
        sendMiniMouse(mini, QEvent::MouseButtonPress, start, startGlobal, Qt::LeftButton, Qt::LeftButton);
        sendMiniMouse(mini, QEvent::MouseMove, mini.mapFromGlobal(endGlobal.toPoint()), endGlobal, Qt::NoButton, Qt::LeftButton);
        sendMiniMouse(mini, QEvent::MouseButtonRelease, mini.mapFromGlobal(endGlobal.toPoint()), endGlobal, Qt::LeftButton, Qt::NoButton);
        const QSize savedSize = mini.size();
        const QPoint savedPos = mini.pos();
        expect(savedSize == QSize(w + 80, h + 40) && savedPos == origin,
               QStringLiteral("重开前拖成预期尺寸 %1×%2@%3,%4，实测 %5×%6@%7,%8").arg(w + 80).arg(h + 40).arg(origin.x()).arg(origin.y())
                   .arg(mini.width()).arg(mini.height()).arg(savedPos.x()).arg(savedPos.y()));
        back->click();
        QCoreApplication::processEvents();
        expect(!mini.isActive() && !mini.isVisible() && mainWindow.isVisible(), QStringLiteral("返回按钮退出 Mini 并恢复主窗"));
        const bool reentered = mini.enterMini();
        QCoreApplication::processEvents();
        expect(reentered && mini.isActive() && mini.isVisible() && mini.size() == savedSize && mini.pos() == savedPos,
               QStringLiteral("重新进入保留本次运行形态/位置：期望 %1×%2@%3,%4 实测 %5×%6@%7,%8")
                   .arg(savedSize.width()).arg(savedSize.height()).arg(savedPos.x()).arg(savedPos.y())
                   .arg(mini.width()).arg(mini.height()).arg(mini.pos().x()).arg(mini.pos().y()));
        inspectLayoutButtons(savedSize, QStringLiteral("reopen-resized"));
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&mini, &escape);
        QCoreApplication::processEvents();
        expect(!mini.isActive() && mainWindow.isVisible(), QStringLiteral("Esc 同样退出 Mini 并恢复主窗"));
    }

    chooseAppearance(originalTheme, originalCase);
    qInfo().noquote() << "issue269 frosted desktop mini acceptance:" << (ok ? "passed" : "FAILED");
    return ok;
}
