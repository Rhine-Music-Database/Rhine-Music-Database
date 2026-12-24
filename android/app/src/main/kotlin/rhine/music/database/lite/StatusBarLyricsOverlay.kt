package rhine.music.database.lite

import android.content.Context
import android.content.res.Configuration
import android.graphics.PixelFormat
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.util.DisplayMetrics
import android.util.Log
import android.view.Gravity
import android.view.View
import android.view.WindowManager
import kotlin.math.max

internal data class StatusBarLyricsMetrics(
    val screenWidthDp: Float,
    val screenHeightDp: Float,
    val overlayWidthDp: Float,
    val overlayHeightDp: Float,
    val maxXDp: Float,
    val maxYDp: Float,
)

/**
 * 进程级状态栏歌词浮窗宿主。
 *
 * 窗口挂在 Application Context 上，属于进程而非某个 Activity：主 Lite 引擎负责
 * 提供当前歌词行，独立设置 Activity 负责配置；Activity 退到后台后浮窗仍可留在
 * 其它应用之上。未获悬浮窗权限时不会长期保留 enabled=true。
 */
internal class StatusBarLyricsOverlay private constructor(
    context: Context,
) : android.content.ComponentCallbacks {
    private val appContext = context.applicationContext
    private val windowManager =
        appContext.getSystemService(Context.WINDOW_SERVICE) as WindowManager
    private val store = SharedPreferencesStatusBarLyricsStore(appContext)
    private val view = StatusBarLyricsView(
        context = appContext,
        onHeightChanged = ::handleViewHeightChanged,
    )
    private val handler = Handler(Looper.getMainLooper())
    private val autoHide = StatusBarLyricsAutoHide()
    private var hideCallbackScheduled = false
    private val autoHideRunnable = object : Runnable {
        override fun run() {
            hideCallbackScheduled = false
            val nowMs = SystemClock.uptimeMillis()
            if (autoHide.takeDueHide(nowMs)) {
                hideForInactivity()
            } else if (autoHide.graceActive && !autoHide.playing) {
                // 正常情况下 Handler 会按 deadline 触发；防止时钟抖动导致提前执行。
                hideCallbackScheduled = true
                handler.postDelayed(this, 50L)
            }
        }
    }

    private var config = store.read().sanitized()
    private var attached = false
    private var layoutParams: WindowManager.LayoutParams? = null
    private var screenWidthPx = 0
    private var screenHeightPx = 0
    private var overlayWidthPx = 0
    private var overlayHeightPx = 0
    private var density = 1f
    private var scaledDensity = 1f
    private val listeners = LinkedHashSet<(StatusBarLyricsConfig) -> Unit>()

    private fun initialize() {
        refreshDisplayMetrics()
        appContext.registerComponentCallbacks(this)
        if (!config.enabled) {
            config = prepareMetrics(config)
            return
        }
        try {
            if (!statusBarLyricsCanDrawOverlays(appContext)) {
                config = prepareMetrics(config.copy(enabled = false))
                store.write(config)
                return
            }
            // 进程刚启动时还不知道主引擎是否正在播放；保持隐藏直到收到
            // updateLyrics(playing=true)，避免常驻“暂无歌词信息”。
            config = prepareMetrics(config)
        } catch (error: Throwable) {
            Log.w(TAG, "restore status bar lyrics failed", error)
            cancelAutoHideTimer()
            autoHide.cancelGrace()
            detachViewQuietly()
            config = prepareMetrics(config.copy(enabled = false))
            store.write(config)
        }
    }

    fun reconcilePermission(): StatusBarLyricsConfig {
        refreshDisplayMetrics()
        val permissionGranted = statusBarLyricsCanDrawOverlays(appContext)
        if (!permissionGranted && config.enabled) {
            cancelAutoHideTimer()
            autoHide.cancelGrace()
            detachViewQuietly()
            val disabled = prepareMetrics(config.copy(enabled = false))
            if (!store.write(disabled)) {
                throw configWriteException()
            }
            config = disabled
            notifyListeners()
        } else {
            config = prepareMetrics(config)
        }
        return config
    }

    fun isPermissionGranted(): Boolean = statusBarLyricsCanDrawOverlays(appContext)

    fun currentConfig(): StatusBarLyricsConfig = config

    fun metrics(): StatusBarLyricsMetrics {
        val safeDensity = safeDensity()
        return StatusBarLyricsMetrics(
            screenWidthDp = screenWidthPx / safeDensity,
            screenHeightDp = screenHeightPx / safeDensity,
            overlayWidthDp = overlayWidthPx / safeDensity,
            overlayHeightDp = overlayHeightPx / safeDensity,
            maxXDp = StatusBarLyricsGeometry.maxXDp(
                screenWidthPx,
                overlayWidthPx,
                safeDensity,
            ),
            maxYDp = StatusBarLyricsGeometry.maxYDp(
                screenHeightPx,
                overlayHeightPx,
                safeDensity,
            ),
        )
    }

    fun setEnabled(enabled: Boolean): StatusBarLyricsConfig {
        refreshDisplayMetrics()
        if (!enabled) {
            return disable()
        }
        if (!statusBarLyricsCanDrawOverlays(appContext)) {
            throw StatusBarLyricsException(
                code = "overlay_permission_missing",
                message = "尚未授予悬浮窗权限（SYSTEM_ALERT_WINDOW）",
                details = mapOf("permission" to "android.permission.SYSTEM_ALERT_WINDOW"),
            )
        }

        val previous = config
        val next = prepareMetrics(previous.copy(enabled = true))
        val wasAttached = attached
        try {
            if (autoHide.visible(true)) {
                attachOrUpdate(next, forceAttach = !wasAttached)
            }
        } catch (error: Throwable) {
            prepareMetrics(previous)
            if (!wasAttached) {
                detachViewQuietly()
            }
            throw error
        }
        if (!store.write(next)) {
            cancelAutoHideTimer()
            autoHide.cancelGrace()
            prepareMetrics(previous)
            if (wasAttached) {
                runCatching { attachOrUpdate(previous, forceAttach = false) }
            } else {
                detachViewQuietly()
            }
            throw configWriteException()
        }
        config = next
        reconcileAutoHideTimer()
        notifyListeners()
        return config
    }

    fun updateConfig(
        xDp: Float? = null,
        yDp: Float? = null,
        widthPercent: Int? = null,
        fontSizeSp: Float? = null,
        textColor: Int? = null,
        textOpacityPercent: Int? = null,
        backgroundColor: Int? = null,
        backgroundOpacityPercent: Int? = null,
    ): StatusBarLyricsConfig {
        refreshDisplayMetrics()
        val previous = config
        val candidate = previous.copy(
            xDp = xDp ?: previous.xDp,
            yDp = yDp ?: previous.yDp,
            widthPercent = widthPercent ?: previous.widthPercent,
            fontSizeSp = fontSizeSp ?: previous.fontSizeSp,
            textColor = textColor ?: previous.textColor,
            textOpacityPercent = textOpacityPercent ?: previous.textOpacityPercent,
            backgroundColor = backgroundColor ?: previous.backgroundColor,
            backgroundOpacityPercent =
                backgroundOpacityPercent ?: previous.backgroundOpacityPercent,
        )
        val next = prepareMetrics(candidate)
        if (next == previous) {
            return previous
        }
        val shouldShow = next.enabled && autoHide.visible(true)
        if (shouldShow) {
            try {
                attachOrUpdate(next, forceAttach = !attached)
            } catch (error: Throwable) {
                prepareMetrics(previous)
                throw error
            }
        }
        if (!store.write(next)) {
            prepareMetrics(previous)
            if (previous.enabled && autoHide.visible(true)) {
                runCatching { attachOrUpdate(previous, forceAttach = !attached) }
            }
            reconcileAutoHideTimer()
            throw configWriteException()
        }
        config = next
        if (!next.enabled) {
            cancelAutoHideTimer()
            autoHide.cancelGrace()
        } else {
            reconcileAutoHideTimer()
        }
        notifyListeners()
        return config
    }

    fun updateLyrics(primary: String, secondary: String, playing: Boolean) {
        val nextPrimary = primary.trim()
        val nextSecondary = secondary.trim()
        val textChanged =
            view.primaryText != nextPrimary ||
                view.secondaryText != nextSecondary
        val playingChanged = autoHide.playing != playing
        if (!textChanged && !playingChanged) {
            return
        }
        refreshDisplayMetrics()
        if (textChanged) {
            view.setLyrics(nextPrimary, nextSecondary)
        }
        val previous = config
        val next = prepareMetrics(previous)
        val nowMs = SystemClock.uptimeMillis()
        var change = autoHide.setPlaying(playing, nowMs)
        if (!next.enabled && !playing && autoHide.graceActive) {
            autoHide.cancelGrace()
            change = StatusBarLyricsAutoHide.StateChange.CANCEL_HIDE
        }
        val shouldShow = next.enabled && autoHide.visible(true)
        try {
            if (shouldShow) {
                attachOrUpdate(next, forceAttach = !attached)
            } else if (attached) {
                detachViewOrThrow()
            }
        } catch (error: Throwable) {
            prepareMetrics(previous)
            throw error
        }
        if (next != previous) {
            if (!store.write(next)) {
                throw configWriteException()
            }
            config = next
            notifyListeners()
        }
        reconcileAutoHideTimer(change)
    }

    private fun scheduleAutoHideTimer() {
        handler.removeCallbacks(autoHideRunnable)
        hideCallbackScheduled = true
        handler.postDelayed(
            autoHideRunnable,
            autoHide.delayMs.coerceAtLeast(0L),
        )
    }

    private fun cancelAutoHideTimer() {
        handler.removeCallbacks(autoHideRunnable)
        hideCallbackScheduled = false
    }

    private fun reconcileAutoHideTimer(
        change: StatusBarLyricsAutoHide.StateChange =
            StatusBarLyricsAutoHide.StateChange.NONE,
    ) {
        if (change == StatusBarLyricsAutoHide.StateChange.CANCEL_HIDE) {
            cancelAutoHideTimer()
            return
        }
        val shouldWait =
            config.enabled &&
                attached &&
                autoHide.graceActive &&
                !autoHide.playing
        if (!shouldWait) {
            cancelAutoHideTimer()
            return
        }
        if (
            change == StatusBarLyricsAutoHide.StateChange.SCHEDULE_HIDE ||
            !hideCallbackScheduled
        ) {
            scheduleAutoHideTimer()
        }
    }

    private fun hideForInactivity() {
        if (!config.enabled) {
            return
        }
        cancelAutoHideTimer()
        autoHide.cancelGrace()
        detachViewQuietly()
    }

    fun addListener(listener: (StatusBarLyricsConfig) -> Unit) {
        listeners.add(listener)
    }

    fun removeListener(listener: (StatusBarLyricsConfig) -> Unit) {
        listeners.remove(listener)
    }

    private fun disable(): StatusBarLyricsConfig {
        val previous = config
        val next = prepareMetrics(previous.copy(enabled = false))
        if (!previous.enabled && !attached && next == previous) {
            cancelAutoHideTimer()
            autoHide.cancelGrace()
            return previous
        }
        cancelAutoHideTimer()
        autoHide.cancelGrace()
        detachViewOrThrow()
        if (!store.write(next)) {
            prepareMetrics(previous)
            if (previous.enabled && autoHide.visible(true)) {
                runCatching { attachOrUpdate(previous, forceAttach = !attached) }
            }
            throw configWriteException()
        }
        config = next
        notifyListeners()
        return config
    }

    private fun refreshDisplayMetrics() {
        val (width, height) = readScreenSize()
        screenWidthPx = max(1, width)
        screenHeightPx = max(1, height)
        val resourcesDensity = appContext.resources.displayMetrics
        density = if (
            resourcesDensity.density.isFinite() &&
            resourcesDensity.density > 0f
        ) {
            resourcesDensity.density
        } else {
            1f
        }
        val fontScale = appContext.resources.configuration.fontScale
        scaledDensity = if (fontScale.isFinite() && fontScale > 0f) {
            density * fontScale
        } else {
            density
        }
    }

    @Suppress("DEPRECATION")
    private fun readScreenSize(): Pair<Int, Int> {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            val bounds = windowManager.currentWindowMetrics.bounds
            return bounds.width() to bounds.height()
        }
        val metrics = DisplayMetrics()
        windowManager.defaultDisplay.getRealMetrics(metrics)
        return metrics.widthPixels to metrics.heightPixels
    }

    private fun prepareMetrics(candidate: StatusBarLyricsConfig): StatusBarLyricsConfig {
        view.updateAppearance(
            fontSizeSp = candidate.fontSizeSp,
            scaledDensity = scaledDensity,
            textColor = candidate.textColor,
            textOpacityPercent = candidate.textOpacityPercent,
            backgroundColor = candidate.backgroundColor,
            backgroundOpacityPercent = candidate.backgroundOpacityPercent,
        )
        overlayWidthPx = StatusBarLyricsGeometry.overlayWidthPx(
            screenWidthPx,
            candidate.widthPercent,
        )
        overlayHeightPx = measureOverlayHeight(overlayWidthPx)
        val maxX = StatusBarLyricsGeometry.maxXDp(
            screenWidthPx,
            overlayWidthPx,
            safeDensity(),
        )
        val maxY = StatusBarLyricsGeometry.maxYDp(
            screenHeightPx,
            overlayHeightPx,
            safeDensity(),
        )
        return candidate.clamped(maxX, maxY)
    }

    private fun measureOverlayHeight(widthPx: Int): Int {
        val widthSpec = View.MeasureSpec.makeMeasureSpec(
            widthPx,
            View.MeasureSpec.EXACTLY,
        )
        val heightSpec = View.MeasureSpec.makeMeasureSpec(
            screenHeightPx,
            View.MeasureSpec.AT_MOST,
        )
        view.measure(widthSpec, heightSpec)
        return max(1, view.measuredHeight)
    }

    private fun newWindowParams(): WindowManager.LayoutParams {
        return WindowManager.LayoutParams(
            WindowManager.LayoutParams.WRAP_CONTENT,
            WindowManager.LayoutParams.WRAP_CONTENT,
            WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or
                WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE or
                WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN,
            PixelFormat.TRANSLUCENT,
        ).apply {
            gravity = Gravity.TOP or Gravity.START
            title = WINDOW_TITLE
            layoutInDisplayCutoutMode =
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                setFitInsetsTypes(0)
                setFitInsetsSides(0)
            }
        }
    }

    private fun attachOrUpdate(
        candidate: StatusBarLyricsConfig,
        forceAttach: Boolean,
    ) {
        val params = layoutParams ?: newWindowParams()
        params.width = overlayWidthPx
        params.height = WindowManager.LayoutParams.WRAP_CONTENT
        params.x = StatusBarLyricsGeometry.leftPx(
            screenWidthPx,
            overlayWidthPx,
            candidate.xDp,
            safeDensity(),
        )
        params.y = StatusBarLyricsGeometry.topPx(
            screenHeightPx,
            overlayHeightPx,
            candidate.yDp,
            safeDensity(),
        )
        layoutParams = params
        val adding = !attached || view.parent == null
        try {
            if (adding) {
                if (view.parent != null) {
                    windowManager.removeView(view)
                }
                windowManager.addView(view, params)
                attached = true
            } else {
                windowManager.updateViewLayout(view, params)
                attached = true
            }
        } catch (error: Throwable) {
            if (view.parent == null) {
                attached = false
            }
            throw StatusBarLyricsException(
                code = if (adding) "overlay_attach_failed" else "overlay_update_failed",
                message = "无法${if (adding) "显示" else "更新"}状态栏歌词浮窗：${error.message ?: error.toString()}",
                details = mapOf("exception" to error.javaClass.name),
                cause = error,
            )
        }
    }

    private fun detachViewOrThrow() {
        if (view.parent == null) {
            attached = false
            layoutParams = null
            return
        }
        try {
            windowManager.removeView(view)
        } catch (error: IllegalArgumentException) {
            // 系统已经先一步移除窗口，按已分离处理。
        } catch (error: Throwable) {
            throw StatusBarLyricsException(
                code = "overlay_detach_failed",
                message = "无法移除状态栏歌词浮窗：${error.message ?: error.toString()}",
                details = mapOf("exception" to error.javaClass.name),
                cause = error,
            )
        }
        attached = false
        layoutParams = null
    }

    private fun detachViewQuietly() {
        try {
            detachViewOrThrow()
        } catch (error: Throwable) {
            Log.w(TAG, "detach failed", error)
            attached = false
            layoutParams = null
        }
    }

    private fun handleViewHeightChanged(newHeight: Int) {
        if (newHeight <= 0 || newHeight == overlayHeightPx) {
            return
        }
        overlayHeightPx = newHeight
        val maxX = StatusBarLyricsGeometry.maxXDp(
            screenWidthPx,
            overlayWidthPx,
            safeDensity(),
        )
        val maxY = StatusBarLyricsGeometry.maxYDp(
            screenHeightPx,
            overlayHeightPx,
            safeDensity(),
        )
        val next = config.clamped(maxX, maxY)
        if (next != config) {
            config = next
            if (!store.write(config)) {
                Log.w(TAG, "persist clamped position failed")
            }
            notifyListeners()
        }
        if (attached) {
            try {
                attachOrUpdate(config, forceAttach = false)
            } catch (error: Throwable) {
                Log.w(TAG, "relayout after height change failed", error)
            }
        }
    }

    private fun notifyListeners() {
        val snapshot = config
        for (listener in listeners.toList()) {
            try {
                listener(snapshot)
            } catch (error: Throwable) {
                Log.w(TAG, "config listener failed", error)
            }
        }
    }

    private fun safeDensity(): Float =
        if (density.isFinite() && density > 0f) density else 1f

    private fun configWriteException(): StatusBarLyricsException =
        StatusBarLyricsException(
            code = "config_write_failed",
            message = "无法保存状态栏歌词设置（SharedPreferences.commit 未写入）",
            details = mapOf(
                "preferences" to SharedPreferencesStatusBarLyricsStore.PREFERENCES_NAME,
            ),
        )

    override fun onConfigurationChanged(newConfig: Configuration) {
        refreshDisplayMetrics()
        val next = prepareMetrics(config)
        val changed = next != config
        config = next
        if (config.enabled) {
            if (!statusBarLyricsCanDrawOverlays(appContext)) {
                cancelAutoHideTimer()
                autoHide.cancelGrace()
                detachViewQuietly()
                config = prepareMetrics(config.copy(enabled = false))
                store.write(config)
                notifyListeners()
                return
            }
            if (autoHide.visible(true)) {
                try {
                    attachOrUpdate(config, forceAttach = !attached)
                } catch (error: Throwable) {
                    Log.w(TAG, "configuration relayout failed", error)
                }
            }
            reconcileAutoHideTimer()
        } else {
            cancelAutoHideTimer()
            autoHide.cancelGrace()
        }
        if (changed) {
            if (!store.write(config)) {
                Log.w(TAG, "persist configuration layout failed")
            }
            notifyListeners()
        }
    }

    @Suppress("OVERRIDE_DEPRECATION")
    override fun onLowMemory() = Unit

    companion object {
        private const val TAG = "RhineStatusBarLyrics"
        private const val WINDOW_TITLE = "RhineStatusBarLyrics"

        @Volatile
        private var instance: StatusBarLyricsOverlay? = null

        fun get(context: Context): StatusBarLyricsOverlay {
            val existing = instance
            if (existing != null) {
                return existing
            }
            return synchronized(this) {
                instance ?: StatusBarLyricsOverlay(context.applicationContext).also {
                    instance = it
                    it.initialize()
                }
            }
        }
    }
}
