import QtQuick

// 宽屏触摸沿用滚轮路由；竖屏正文、资料库列表与发现卡片栏使用独立的拖动手势。
Item {
    id: root
    required property var stage
    required property var backend
    width: stage.width
    height: stage.height

    // Android OEM 兜底：某些系统能收到顶部边缘手势，却不把隐藏的
    // 状态栏标记为 transient-visible。只处理顶部窄带，系统栏随后自动回隐。
    Item {
        visible: Qt.platform.os === "android"
        width: root.width
        height: Math.min(root.height, 24 * root.stage.stageScale)

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            property real originY: 0
            property bool revealed: false

            onPressed: function (mouse) {
                originY = mouse.y;
                revealed = false;
            }
            onPositionChanged: function (mouse) {
                if (!revealed && mouse.y - originY > 8 * root.stage.stageScale) {
                    revealed = true;
                    root.backend.revealSystemBars();
                }
            }
            onReleased: revealed = false
            onCanceled: revealed = false
        }
    }


    function discoverGroupAt(stageX, stageY) {
        const zones = root.backend.state.discoverSwipeZones || [];
        for (let index = zones.length - 1; index >= 0; --index) {
            const zone = zones[index];
            const area = root.stage.hitArea(zone);
            if (stageX >= area.x && stageX <= area.x + area.width && stageY >= area.y && stageY <= area.y + area.height) {
                return zone.group || "";
            }
        }
        return "";
    }

    // 宽屏列表不依赖文字命中的 MouseArea。手势层先等待 8px 阈值，
    // 越过阈值后从点击目标手中接管事件；纯点击仍由下方按钮在释放时执行。
    // 高度止于播放条，使进度条和音量条的拖动不被列表滚动抢走。
    Item {
        id: wideScrollSurface
        width: root.width
        readonly property var player: root.backend.state.playerBounds
        height: root.stage.compactLayout ? 0 :
            (player ? Math.max(0, player.y * root.stage.stageScale) : root.height)

        DragHandler {
            target: null
            acceptedDevices: PointerDevice.TouchScreen
            grabPermissions: PointerHandler.CanTakeOverFromAnything
            dragThreshold: 8
            enabled: !tuningInput.track && !root.stage.compactLayout && !root.backend.state.viewer &&
                     !root.backend.state.archiveTrackList &&
                     !root.backend.state.archiveOverviewSelection &&
                     (!root.stage.ios || root.backend.state.archiveTrackList ||
                      !!root.backend.state.modal || root.backend.state.mode === "detail")
            xAxis.enabled: false
            property real previousY: 0
            onActiveChanged: previousY = 0
            onTranslationChanged: {
                if (active) {
                    const delta = translation.y - previousY;
                    previousY = translation.y;
                    root.backend.wheelInput(centroid.scenePosition.x / root.stage.stageScale,
                        centroid.scenePosition.y / root.stage.stageScale,
                        delta, 0);
                }
            }
        }
    }

    // 孤星曲目的文字热区同样会先收到按压。给整列一个稳定视口，
    // 点击在释放时执行，垂直拖动改走现有滚轮选曲语义。
    MouseArea {
        id: archiveTrackScrollInput
        objectName: "archiveTrackScrollInput"
        readonly property var region: root.backend.state.archiveTrackScrollRect
        visible: !!region && !root.backend.state.closing && !root.backend.state.viewer
        x: region ? region.x * root.stage.stageScale : 0
        y: region ? region.y * root.stage.stageScale : 0
        width: region ? region.width * root.stage.stageScale : 0
        height: region ? region.height * root.stage.stageScale : 0
        acceptedButtons: Qt.LeftButton
        preventStealing: true
        property bool gestureActive: false
        property bool dragged: false
        property real originY: 0
        property real previousY: 0
        property real accumulatedY: 0
        readonly property real stepDistance: 88 * root.stage.stageScale
        property string pressedAction: ""

        function actionAt(mouseX, mouseY) {
            const stageX = (x + mouseX) / root.stage.stageScale;
            const stageY = (y + mouseY) / root.stage.stageScale;
            for (let index = root.backend.hits.length - 1; index >= 0; --index) {
                const hit = root.backend.hits[index];
                if (stageX >= hit.x && stageX <= hit.x + hit.width &&
                    stageY >= hit.y && stageY <= hit.y + hit.height) {
                    return hit.action;
                }
            }
            return "";
        }

        onPressed: function (mouse) {
            root.stage.focusInputLayer();
            gestureActive = true;
            dragged = false;
            originY = mouse.y;
            previousY = mouse.y;
            accumulatedY = 0;
            pressedAction = actionAt(mouse.x, mouse.y);
        }
        onPositionChanged: function (mouse) {
            if (!gestureActive || !pressed) {
                return;
            }
            if (!dragged && Math.abs(mouse.y - originY) <= 6) {
                return;
            }
            dragged = true;
            pressedAction = "";
            const delta = mouse.y - previousY;
            previousY = mouse.y;
            if (delta === 0) {
                return;
            }
            accumulatedY += delta;
            const steps = Math.trunc(Math.abs(accumulatedY) / stepDistance);
            if (steps > 0) {
                const keyName = accumulatedY < 0 ? "ArrowDown" : "ArrowUp";
                for (let index = 0; index < steps; ++index) {
                    root.backend.key(keyName, false);
                }
                accumulatedY += steps * stepDistance * (accumulatedY < 0 ? 1 : -1);
            }
        }
        onReleased: {
            if (!gestureActive) {
                return;
            }
            const action = pressedAction;
            const wasDragging = dragged;
            gestureActive = false;
            dragged = false;
            pressedAction = "";
            if (!wasDragging && action !== "") {
                root.backend.action(action);
            }
        }
        onCanceled: {
            gestureActive = false;
            dragged = false;
            pressedAction = "";
        }
        onWheel: function (wheel) {
            root.backend.wheelInput((x + wheel.x) / root.stage.stageScale,
                (y + wheel.y) / root.stage.stageScale, wheel.pixelDelta.y, wheel.angleDelta.y);
            wheel.accepted = true;
        }
    }

    // 鼠标与 iOS 的资料库场景保留指针拖动与长按；宽屏触摸由 wideScrollSurface 接管。
    // 紧凑布局交给下面的专用手势，避免同一拖动触发两次滚轮。
    DragHandler {
        target: null
        acceptedDevices: PointerDevice.TouchScreen
        enabled: !tuningInput.track && !playlistDrag.pressed && !root.stage.compactLayout && !root.backend.state.viewer &&
            (!root.stage.ios || root.backend.state.archiveTrackList ||
             !!root.backend.state.modal || root.backend.state.mode === "detail") &&
            !(wideScrollSurface.height > 0 && !root.backend.state.archiveTrackList &&
              !root.backend.state.archiveOverviewSelection)
        xAxis.enabled: false
        property real previousY: 0
        onActiveChanged: previousY = 0
        onTranslationChanged: {
            if (active) {
                const delta = translation.y - previousY;
                previousY = translation.y;
                root.backend.wheelInput(centroid.scenePosition.x / root.stage.stageScale, centroid.scenePosition.y / root.stage.stageScale, delta, 0);
            }
        }
    }

    // 手柄独占拖动，按下行正文仍由原列表处理。滚动重绘后按最新可见行计算落点。
    MouseArea {
        id: playlistDrag
        anchors.fill: parent
        z: 2
        readonly property bool queueActive: root.stage.compactLayout && root.backend.state.queueMode === true &&
            !root.backend.state.compactMenu && !root.backend.state.modal && !compactScrollInput.swipeToken
        visible: root.backend.state.playlistSelecting === true || queueActive
        preventStealing: true
        property string source: ""
        property real originY: 0
        property bool moving: false
        readonly property var grips: visible
            ? root.backend.hits.filter(hit => hit.action.startsWith(queueActive ? "queue:grip:" : "playlist:grip:")) : []
        readonly property real scaleUnit: root.stage.stageScale
        property real grabOffset: 0
        property string preview: ""

        function rowAt(py) {
            const value = py / scaleUnit;
            return grips.find(hit => value >= hit.y && value < hit.y + hit.height) || null;
        }

        // 手指按在手柄的上沿或下沿时，仍保持原有抓取点。使用浮起行的中心判断换位。
        function targetAt(py) {
            if (!grips.length || !source || source.split(":")[2] !== grips[0].action.split(":")[2])
                return null;
            const center = py / scaleUnit - grabOffset;
            let hit = grips[0];
            for (let i = 1; i < grips.length; i++) {
                if (center < (hit.y + hit.height + grips[i].y) / 2)
                    break;
                hit = grips[i];
            }
            return hit;
        }

        function updatePreview(py) {
            const hit = targetAt(py);
            if (!hit) {
                cancelDrag();
                return;
            }
            const first = grips[0];
            const last = grips[grips.length - 1];
            const center = Math.max(first.y, Math.min(last.y + last.height, py / scaleUnit - grabOffset));
            const command = source.replace(":grip:", ":drag:") + ":" + hit.action.split(":")[3] +
                            ":" + center.toFixed(2);
            if (command !== preview) {
                preview = command;
                root.backend.action(command);
            }
        }

        onPressed: function(mouse) {
            const hit = rowAt(mouse.y);
            const px = mouse.x / scaleUnit;
            if (!hit || px < hit.x || px >= hit.x + hit.width) {
                mouse.accepted = false;
                return;
            }
            root.stage.focusInputLayer();
            root.backend.stopCompactFlick();
            source = hit.action;
            originY = mouse.y;
            grabOffset = mouse.y / scaleUnit - hit.y - hit.height / 2;
        }
        onPositionChanged: function(mouse) {
            if (pressed && source && (moving || Math.abs(mouse.y - originY) >= 5)) {
                moving = true;
                updatePreview(mouse.y);
            }
        }
        function cancelDrag() {
            const wasMoving = moving;
            const scope = source.split(":")[0];
            moving = false;
            source = "";
            preview = "";
            if (wasMoving)
                root.backend.action(scope + ":cancel-drag");
        }
        onCanceled: cancelDrag()
        onWidthChanged: cancelDrag()
        onHeightChanged: cancelDrag()
        onVisibleChanged: cancelDrag()
        onReleased: function(mouse) {
            const hit = targetAt(mouse.y);
            if (!moving || !hit || mouse.y / scaleUnit < grips[0].y ||
                mouse.y / scaleUnit > grips[grips.length - 1].y + grips[grips.length - 1].height) {
                cancelDrag();
                return;
            }
            updatePreview(mouse.y);
            const command = source.replace(":grip:", ":move:") + ":" + hit.action.split(":")[3];
            moving = false;
            source = "";
            preview = "";
            root.backend.action(command);
        }
        Timer {
            running: playlistDrag.moving && playlistDrag.pressed && playlistDrag.grips.length > 1
            interval: 40
            repeat: true
            onTriggered: {
                playlistDrag.updatePreview(playlistDrag.mouseY);
                if (!playlistDrag.moving)
                    return;
                const rows = playlistDrag.grips;
                const first = rows[0];
                const last = rows[rows.length - 1];
                const py = playlistDrag.mouseY / playlistDrag.scaleUnit;
                const edge = 24 / playlistDrag.scaleUnit;
                let step = 0;
                if (py < first.y + edge) {
                    step = 12;
                } else if (py > last.y + last.height - edge) {
                    step = -12;
                }
                if (step) {
                    root.backend.wheelInput(first.x, first.y + first.height / 2, step, 0);
                }
            }
        }
    }

    // 按舞台单位采样，保留最近的释放速度；停顿或反向后不携带旧动量。
    component DragSpeed: QtObject {
        property real velocity: 0
        property real lastMove: 0

        function reset() {
            velocity = 0;
            lastMove = Date.now();
        }

        function sample(distance) {
            if (distance === 0)
                return;
            const now = Date.now();
            const elapsed = Math.max(8, now - lastMove);
            const current = distance * 1000 / elapsed;
            const weight = 1 - Math.exp(-elapsed / 16);
            velocity = current * velocity <= 0 || elapsed > 90
                ? current : current * weight + velocity * (1 - weight);
            lastMove = now;
        }

        function released() {
            return Date.now() - lastMove <= 90 ? velocity : 0;
        }
    }

    // 设置重绘会替换 Repeater 子项。整次手势由稳定的输入面持有，越界也不切换滑轨。
    MouseArea {
        id: tuningInput
        z: 1
        DragSpeed { id: tuningSpeed }
        anchors.fill: parent
        visible: root.backend.state.modal === "tuning" && !root.backend.state.closing &&
            !root.backend.state.viewer && root.backend.hits.some(hit => hit.tuningTrack === true)
        onWidthChanged: track = null
        onHeightChanged: track = null
        onVisibleChanged: track = null
        preventStealing: true
        property var track: null
        property point origin
        property real lastY
        property string axis: ""
        property string lastAction: ""

        function adjust(px) {
            const fraction = Math.max(0, Math.min(1, (px / root.stage.stageScale - track.x) / track.width));
            const steps = (track.maximum - track.minimum) / track.step;
            const value = track.minimum + Math.round(fraction * steps) * track.step;
            const action = track.action.slice(0, track.action.lastIndexOf(":") + 1) + value;
            if (action !== lastAction) {
                lastAction = action;
                root.backend.action(action);
            }
        }

        onPressed: function(mouse) {
            const x = mouse.x / root.stage.stageScale;
            const y = mouse.y / root.stage.stageScale;
            const hits = root.backend.hits;
            for (let i = hits.length - 1; i >= 0; --i) {
                const hit = hits[i];
                if (x < hit.x || x > hit.x + hit.width || y < hit.y || y > hit.y + hit.height)
                    continue;
                if (!hit.tuningTrack)
                    break;
                root.stage.focusInputLayer();
                root.backend.stopSettingsFlick();
                tuningSpeed.reset();
                track = hit;
                origin = Qt.point(mouse.x, mouse.y);
                lastY = mouse.y;
                lastAction = "";
                axis = "";
                return;
            }
            mouse.accepted = false;
        }
        onPositionChanged: function(mouse) {
            if (!track)
                return;
            if (!axis) {
                const dx = Math.abs(mouse.x - origin.x);
                const dy = Math.abs(mouse.y - origin.y);
                if (Math.max(dx, dy) < 5)
                    return;
                axis = dx > dy ? "x" : "y";
            }
            if (axis === "x")
                adjust(mouse.x);
            else if (root.stage.compactLayout) {
                const distance = (lastY - mouse.y) / root.stage.stageScale;
                tuningSpeed.sample(distance);
                root.backend.dragSettings(distance);
            } else {
                root.backend.wheelInput(origin.x / root.stage.stageScale, origin.y / root.stage.stageScale,
                    mouse.y - lastY, 0);
            }
            lastY = mouse.y;
        }
        onReleased: function(mouse) {
            if (track && axis !== "y")
                adjust(mouse.x);
            else if (track && root.stage.compactLayout && tuningSpeed.released())
                root.backend.flickSettings(tuningSpeed.released());
            track = null;
        }
        onCanceled: track = null
    }

    // 在稳定的输入面上区分点击与拖动，内容重绘时仍保留原来的手势目标。
    MouseArea {
        id: compactScrollInput
        readonly property bool settings: !!root.backend.state.settingsScrollRect
        objectName: settings ? "settingsScrollInput" : "compactScrollInput"
        readonly property bool archive: root.backend.state.mode === "archive" && !root.backend.state.modal &&
            !root.backend.state.lyricsMode && !root.backend.state.commentsMode
        readonly property bool discover: root.backend.state.modal === "discover"
        readonly property bool browse: root.backend.state.compactAggregateSearch === true &&
                                       !(root.backend.state.query || "").trim()
        readonly property var region: settings ? root.backend.state.settingsScrollRect
                                               : root.backend.state.compactScrollRect
        readonly property string gestureScope: [root.backend.state.modal, root.backend.state.mode,
            root.backend.state.lyricsMode, root.backend.state.queueMode, root.backend.state.commentsMode, root.backend.state.archiveOverviewActive,
            root.width, root.height].join(":")
        visible: root.stage.compactLayout && !root.backend.state.closing && !root.backend.state.viewer &&
            (archive || !!region) && height > 0
        x: region ? region.x * root.stage.stageScale : 0
        y: (archive ? (root.backend.state.archiveListY || 0) : (region ? region.y : 0)) * root.stage.stageScale
        width: region ? region.width * root.stage.stageScale : root.width
        height: archive
            ? Math.max(0, ((root.backend.state.playerBounds || {}).y || 0) * root.stage.stageScale - y)
            : (region ? region.height * root.stage.stageScale : 0)
        acceptedButtons: Qt.LeftButton
        preventStealing: true
        hoverEnabled: true
        cursorShape: discover || hoverAction !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor

        property bool gestureActive: false
        property bool archiveGesture: false
        property real originX: 0
        property real originY: 0
        property real previousX: 0
        property real previousY: 0
        DragSpeed { id: speed }
        property rect pressedBounds
        Rectangle {
            visible: compactScrollInput.pressed && compactScrollInput.pressedAction !== "" &&
                ((compactScrollInput.settings && root.backend.state.glassCase === true) ||
                 (compactScrollInput.browse && compactScrollInput.pressedAction.startsWith("browse:")))
            x: compactScrollInput.pressedBounds.x
            y: compactScrollInput.pressedBounds.y
            width: compactScrollInput.pressedBounds.width
            height: compactScrollInput.pressedBounds.height
            radius: Math.min(14, height / 2)
            color: "#1fffffff"
        }
        property string axisLock: ""
        property string scrollGroup: ""
        property string pressedAction: ""
        readonly property bool glassPressed: root.stage.ios && root.backend.state.glassCase === true &&
            pressed && pressedAction !== "" && !root.backend.state.compactMenu
        onGlassPressedChanged: {
            const scale = root.stage.stageScale;
            root.backend.setCompactGlassPress(glassPressed
                ? Qt.rect((x + pressedBounds.x) / scale, (y + pressedBounds.y) / scale,
                          pressedBounds.width / scale, pressedBounds.height / scale)
                : Qt.rect(0, 0, 0, 0), glassPressed ? pressedAction : "");
        }
        property string hoverAction: ""
        property bool outsideTolerance: false

        property string swipeToken: ""
        property string pressedToken: ""
        property string pressedQueueItem: ""
        property real reveal: 0
        property real initialReveal: 0
        property real swipeWidth: 0
        property real pressedWidth: 0
        readonly property real swipeUnit: root.stage.stageScale * (root.backend.state.compactUnit || 1)
        Connections {
            target: root.backend
            enabled: compactScrollInput.swipeToken !== ""
            function onHitsChanged() {
                Qt.callLater(compactScrollInput.checkSwipeRow);
            }
        }
        function checkSwipeRow() {
            if (swipeToken && !root.backend.hits.some(hit => hit.swipeToken === swipeToken && hit.swipeWidth === swipeWidth)) {
                resetSwipe();
            }
        }
        onRevealChanged: {
            if (swipeToken !== "") {
                root.backend.setArchiveSwipe(swipeToken, reveal);
            }
        }
        NumberAnimation {
            id: settle
            target: compactScrollInput
            property: "reveal"
            easing.type: to > 0 ? Easing.OutBack : Easing.InOutQuad
            easing.overshoot: 1.1
            duration: to > 0 ? 360 : 220
            onFinished: {
                if (to === 0) {
                    compactScrollInput.resetSwipe();
                }
            }
        }

        function resetSwipe() {
            settle.stop();
            reveal = 0;
            swipeToken = "";
        }

        function settleSwipe(open) {
            settle.stop();
            if (root.backend.state.reduced || (reveal === 0 && !open)) {
                if (open) {
                    reveal = swipeWidth;
                } else {
                    resetSwipe();
                }
                return;
            }
            settle.to = open ? swipeWidth : 0;
            settle.start();
        }

        function hitAt(mouseX, mouseY) {
            const stageX = (x + mouseX) / root.stage.stageScale;
            const stageY = (y + mouseY) / root.stage.stageScale;
            const hits = root.backend.hits;
            for (let index = hits.length - 1; index >= 0; --index) {
                const hit = hits[index];
                if (stageX >= hit.x && stageX <= hit.x + hit.width &&
                    stageY >= hit.y && stageY <= hit.y + hit.height) {
                    if (settings || browse || root.stage.ios) {
                        const scale = root.stage.stageScale;
                        pressedBounds = Qt.rect(hit.x * scale - x, hit.y * scale - y,
                                                hit.width * scale, hit.height * scale);
                    }
                    return hit;
                }
            }
            return {};
        }

        function finishGesture(released, mouseX, mouseY) {
            if (!gestureActive) {
                return;
            }
            gestureActive = false;
            const action = pressedAction;
            pressedAction = "";
            if (archiveGesture) {
                root.backend.action("mobile:archive-release");
            }
            if (axisLock === "swipe") {
                settleSwipe(released && reveal + speed.released() * .12 > swipeWidth / 2);
                return;
            }
            if (!released) {
                resetSwipe();
                return;
            }
            if (axisLock === "" && swipeToken !== "") {
                if (action.startsWith("mobile:swipe-") && hitAt(mouseX, mouseY).action === action) {
                    root.backend.action(action);
                    resetSwipe();
                } else {
                    settleSwipe(false);
                }
                return;
            }
            if (axisLock === "" && action !== "") {
                if (action.startsWith("browse:") && hitAt(mouseX, mouseY).action !== action)
                    return;
                // 点击期间切歌、删除或随机重排，旧索引不能操作新曲目。
                if (pressedQueueItem) {
                    const current = hitAt(mouseX, mouseY);
                    if (current.action !== action || current.queueItem !== pressedQueueItem)
                        return;
                }
                root.backend.action(action);
            } else if (axisLock === "" && action === "" && !outsideTolerance &&
                       Math.hypot(mouseX - originX, mouseY - originY) <= 6 &&
                       root.backend.state.lyricsMode && !root.backend.state.modal) {
                root.backend.action("mobile:lyrics-reveal");
            } else if (axisLock !== "" && speed.released()) {
                if (settings)
                    root.backend.flickSettings(speed.released());
                else
                    root.backend.flickCompactScroll(speed.released(), axisLock === "x" ? scrollGroup : "");
            }
        }

        onPressed: function (mouse) {
            root.stage.focusInputLayer();
            const stoppedFlick = settings ? root.backend.stopSettingsFlick() : root.backend.stopCompactFlick();
            gestureActive = true;
            archiveGesture = archive;
            originX = mouse.x;
            originY = mouse.y;
            previousX = mouse.x;
            previousY = mouse.y;
            speed.reset();
            axisLock = "";
            outsideTolerance = false;
            scrollGroup = discover ? root.discoverGroupAt((x + mouse.x) / root.stage.stageScale,
                (y + mouse.y) / root.stage.stageScale) : "";
            const hit = hitAt(mouse.x, mouse.y);
            pressedAction = stoppedFlick ? "" : (hit.action || "");
            pressedToken = hit.swipeToken || "";
            pressedQueueItem = hit.queueItem || "";
            pressedWidth = hit.swipeWidth || 0;
            initialReveal = pressedToken === swipeToken ? reveal : 0;
            if (archiveGesture) {
                root.backend.pointer("pointercancel", 0, 0);
                root.backend.action("mobile:archive-begin");
            }
        }

        onPositionChanged: function (mouse) {
            if (!gestureActive) {
                hoverAction = hitAt(mouse.x, mouse.y).action || "";
                return;
            }
            if (axisLock === "") {
                const dx = Math.abs(mouse.x - originX);
                const dy = Math.abs(mouse.y - originY);
                if (dx > 6 || dy > 6) {
                    outsideTolerance = true;
                }
                if (dx > 6) {
                    pressedAction = "";
                }
                if ((discover || pressedToken ? Math.max(dx, dy) : dy) <= 6) {
                    return;
                }
                pressedAction = "";
                if (pressedToken && dx > dy) {
                    settle.stop();
                    if (swipeToken !== pressedToken) {
                        resetSwipe();
                        swipeWidth = pressedWidth;
                        swipeToken = pressedToken;
                    }
                    axisLock = "swipe";
                } else {
                    axisLock = dx > dy && scrollGroup !== "" ? "x" : "y";
                    if (swipeToken !== "") {
                        settleSwipe(false);
                    }
                }
            }
            const horizontal = axisLock === "x" || axisLock === "swipe";
            const delta = horizontal ? mouse.x - previousX : mouse.y - previousY;
            previousX = mouse.x;
            previousY = mouse.y;
            if (delta === 0) {
                return;
            }
            const distance = -delta / (axisLock === "swipe" ? swipeUnit : root.stage.stageScale);
            speed.sample(distance);
            if (axisLock === "swipe") {
                const raw = initialReveal + (originX - mouse.x) / swipeUnit;
                const extra = Math.max(0, raw - swipeWidth);
                reveal = Math.max(0, Math.min(swipeWidth, raw)) + 70 * extra / (extra + 140);
                return;
            }
            if (settings) {
                root.backend.dragSettings(distance);
            } else {
                root.backend.dragCompactScroll(distance, horizontal ? scrollGroup : "");
            }
        }

        onReleased: function (mouse) { finishGesture(visible, mouse.x, mouse.y); }
        onCanceled: finishGesture(false)
        onExited: hoverAction = ""
        onGestureScopeChanged: {
            finishGesture(false);
            resetSwipe();
        }
        onVisibleChanged: {
            if (!visible) {
                finishGesture(false);
                resetSwipe();
            }
        }
        onWheel: function (wheel) {
            const stageX = (x + wheel.x) / root.stage.stageScale;
            const stageY = (y + wheel.y) / root.stage.stageScale;
            const group = discover ? root.discoverGroupAt(stageX, stageY) : "";
            const dx = wheel.pixelDelta.x || wheel.angleDelta.x / 8;
            const dy = wheel.pixelDelta.y || wheel.angleDelta.y / 8;
            if (group !== "" && Math.abs(dx) > Math.abs(dy)) {
                root.backend.dragCompactScroll(-dx / root.stage.stageScale, group);
            } else {
                root.backend.wheelInput(stageX, stageY, wheel.pixelDelta.y, wheel.angleDelta.y);
            }
            wheel.accepted = true;
        }
    }

    // 歌词和评论的页头下拉保留原来的独立手势。
    MouseArea {
        visible: root.stage.compactLayout && !root.backend.state.viewer && !root.backend.state.compactMenu &&
            (root.backend.state.lyricsMode || root.backend.state.commentsMode) && !root.backend.state.modal
        y: 60 * root.stage.stageScale * (root.backend.state.compactUnit || 1)
        width: root.width
        height: 96 * root.stage.stageScale * (root.backend.state.compactUnit || 1)
        preventStealing: true
        property real originY: 0
        property bool moved: false
        property string tapAction: ""
        property rect tapBounds: Qt.rect(0, 0, 0, 0)
        // 页头优先接收下拉手势，也要传递与普通按钮一致的按压和取消状态。
        readonly property bool glassPressed: root.stage.ios && root.backend.state.glassCase === true &&
            pressed && !moved && tapAction !== ""
        onGlassPressedChanged: root.backend.setCompactGlassPress(
            glassPressed ? tapBounds : Qt.rect(0, 0, 0, 0), glassPressed ? tapAction : "")
        onPressed: function (mouse) {
            root.backend.stopCompactFlick();
            originY = mouse.y;
            moved = false;
            tapAction = "";
            const px = mouse.x / root.stage.stageScale;
            const py = (y + mouse.y) / root.stage.stageScale;
            // 与 QML 控件的堆叠顺序一致，优先处理后绘制的行内按钮。
            for (let index = root.backend.hits.length - 1; index >= 0; --index) {
                const hit = root.backend.hits[index];
                if (px >= hit.x && px <= hit.x + hit.width && py >= hit.y && py <= hit.y + hit.height) {
                    tapBounds = Qt.rect(hit.x, hit.y, hit.width, hit.height);
                    tapAction = hit.action;
                    break;
                }
            }
        }
        onPositionChanged: function (mouse) {
            if (!pressed || (!moved && Math.abs(mouse.y - originY) < 6)) {
                return;
            }
            moved = true;
            const prefix = root.backend.state.commentsMode ? "mobile:comments-drag:" : "mobile:lyrics-drag:";
            root.backend.action(prefix + Math.max(0, mouse.y - originY) / root.stage.stageScale);
        }
        onReleased: {
            const action = tapAction;
            tapAction = "";
            if (moved) {
                root.backend.action(root.backend.state.commentsMode ? "mobile:comments-release" : "mobile:lyrics-release");
            } else if (action) {
                root.backend.action(action);
            } else if (root.backend.state.lyricsMode) {
                root.backend.action("mobile:lyrics-reveal");
            }
        }
        onCanceled: {
            tapAction = "";
            root.backend.action(root.backend.state.commentsMode ? "mobile:comments-drag:0" : "mobile:lyrics-drag:0");
            root.backend.action(root.backend.state.commentsMode ? "mobile:comments-release" : "mobile:lyrics-release");
        }
    }
}
