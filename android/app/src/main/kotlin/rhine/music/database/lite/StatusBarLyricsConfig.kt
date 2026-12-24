package rhine.music.database.lite

import android.content.Context
import android.provider.Settings
import kotlin.math.max
import kotlin.math.roundToInt

internal object StatusBarLyricsLimits {
    const val MIN_WIDTH_PERCENT = 10
    const val MAX_WIDTH_PERCENT = 100
    const val DEFAULT_WIDTH_PERCENT = 70
    const val MIN_FONT_SP = 10f
    const val MAX_FONT_SP = 36f
    const val DEFAULT_FONT_SP = 16f
    const val MIN_COLOR = 0x000000
    const val MAX_COLOR = 0xFFFFFF
    const val DEFAULT_TEXT_COLOR = 0x000000
    const val DEFAULT_TEXT_OPACITY_PERCENT = 100
    const val DEFAULT_BACKGROUND_COLOR = 0xFFFFFF
    const val DEFAULT_BACKGROUND_OPACITY_PERCENT = 0
    const val MIN_OPACITY_PERCENT = 0
    const val MAX_OPACITY_PERCENT = 100
}

internal data class StatusBarLyricsConfig(
    val enabled: Boolean = false,
    val xDp: Float = 0f,
    val yDp: Float = 0f,
    val widthPercent: Int = StatusBarLyricsLimits.DEFAULT_WIDTH_PERCENT,
    val fontSizeSp: Float = StatusBarLyricsLimits.DEFAULT_FONT_SP,
    val textColor: Int = StatusBarLyricsLimits.DEFAULT_TEXT_COLOR,
    val textOpacityPercent: Int = StatusBarLyricsLimits.DEFAULT_TEXT_OPACITY_PERCENT,
    val backgroundColor: Int = StatusBarLyricsLimits.DEFAULT_BACKGROUND_COLOR,
    val backgroundOpacityPercent: Int =
        StatusBarLyricsLimits.DEFAULT_BACKGROUND_OPACITY_PERCENT,
) {
    fun sanitized(): StatusBarLyricsConfig = copy(
        xDp = if (xDp.isFinite()) xDp else 0f,
        yDp = if (yDp.isFinite()) yDp.coerceAtLeast(0f) else 0f,
        widthPercent = widthPercent.coerceIn(
            StatusBarLyricsLimits.MIN_WIDTH_PERCENT,
            StatusBarLyricsLimits.MAX_WIDTH_PERCENT,
        ),
        fontSizeSp = if (fontSizeSp.isFinite()) {
            fontSizeSp.coerceIn(
                StatusBarLyricsLimits.MIN_FONT_SP,
                StatusBarLyricsLimits.MAX_FONT_SP,
            )
        } else {
            StatusBarLyricsLimits.DEFAULT_FONT_SP
        },
        textColor = textColor.coerceIn(
            StatusBarLyricsLimits.MIN_COLOR,
            StatusBarLyricsLimits.MAX_COLOR,
        ),
        textOpacityPercent = textOpacityPercent.coerceIn(
            StatusBarLyricsLimits.MIN_OPACITY_PERCENT,
            StatusBarLyricsLimits.MAX_OPACITY_PERCENT,
        ),
        backgroundColor = backgroundColor.coerceIn(
            StatusBarLyricsLimits.MIN_COLOR,
            StatusBarLyricsLimits.MAX_COLOR,
        ),
        backgroundOpacityPercent = backgroundOpacityPercent.coerceIn(
            StatusBarLyricsLimits.MIN_OPACITY_PERCENT,
            StatusBarLyricsLimits.MAX_OPACITY_PERCENT,
        ),
    )

    fun clamped(maxXDp: Float, maxYDp: Float): StatusBarLyricsConfig {
        val base = sanitized()
        val horizontalLimit = if (maxXDp.isFinite()) maxXDp.coerceAtLeast(0f) else 0f
        val verticalLimit = if (maxYDp.isFinite()) maxYDp.coerceAtLeast(0f) else 0f
        return base.copy(
            xDp = base.xDp.coerceIn(-horizontalLimit, horizontalLimit),
            yDp = base.yDp.coerceIn(0f, verticalLimit),
        )
    }
}

internal object StatusBarLyricsGeometry {
    fun overlayWidthPx(screenWidthPx: Int, widthPercent: Int): Int {
        val normalized = widthPercent.coerceIn(
            StatusBarLyricsLimits.MIN_WIDTH_PERCENT,
            StatusBarLyricsLimits.MAX_WIDTH_PERCENT,
        )
        return ((max(0, screenWidthPx).toLong() * normalized + 50L) / 100L)
            .toInt()
            .coerceAtLeast(1)
    }

    fun maxLeftPx(screenWidthPx: Int, overlayWidthPx: Int): Int =
        max(0, screenWidthPx - overlayWidthPx)

    fun maxTopPx(screenHeightPx: Int, overlayHeightPx: Int): Int =
        max(0, screenHeightPx - overlayHeightPx)

    fun maxXDp(
        screenWidthPx: Int,
        overlayWidthPx: Int,
        density: Float,
    ): Float {
        val safeDensity = if (density.isFinite() && density > 0f) density else 1f
        return maxLeftPx(screenWidthPx, overlayWidthPx) / 2f / safeDensity
    }

    fun maxYDp(
        screenHeightPx: Int,
        overlayHeightPx: Int,
        density: Float,
    ): Float {
        val safeDensity = if (density.isFinite() && density > 0f) density else 1f
        return maxTopPx(screenHeightPx, overlayHeightPx) / safeDensity
    }

    fun leftPx(
        screenWidthPx: Int,
        overlayWidthPx: Int,
        xDp: Float,
        density: Float,
    ): Int {
        val safeDensity = if (density.isFinite() && density > 0f) density else 1f
        val safeX = if (xDp.isFinite()) xDp else 0f
        val centered = maxLeftPx(screenWidthPx, overlayWidthPx) / 2f
        return (centered + safeX * safeDensity)
            .roundToInt()
            .coerceIn(0, maxLeftPx(screenWidthPx, overlayWidthPx))
    }

    fun topPx(
        screenHeightPx: Int,
        overlayHeightPx: Int,
        yDp: Float,
        density: Float,
    ): Int {
        val safeDensity = if (density.isFinite() && density > 0f) density else 1f
        val safeY = if (yDp.isFinite()) yDp.coerceAtLeast(0f) else 0f
        return (safeY * safeDensity)
            .roundToInt()
            .coerceIn(0, maxTopPx(screenHeightPx, overlayHeightPx))
    }

    fun xDpFromLeftPx(
        leftPx: Int,
        screenWidthPx: Int,
        overlayWidthPx: Int,
        density: Float,
    ): Float {
        val safeDensity = if (density.isFinite() && density > 0f) density else 1f
        val centered = maxLeftPx(screenWidthPx, overlayWidthPx) / 2f
        return (leftPx.coerceIn(0, maxLeftPx(screenWidthPx, overlayWidthPx)) - centered) /
            safeDensity
    }

    fun yDpFromTopPx(
        topPx: Int,
        screenHeightPx: Int,
        overlayHeightPx: Int,
        density: Float,
    ): Float {
        val safeDensity = if (density.isFinite() && density > 0f) density else 1f
        return topPx.coerceIn(0, maxTopPx(screenHeightPx, overlayHeightPx)) / safeDensity
    }
}

internal class StatusBarLyricsException(
    val code: String,
    message: String,
    val details: Any? = null,
    cause: Throwable? = null,
) : Exception(message, cause)

internal fun statusBarLyricsCanDrawOverlays(context: Context): Boolean {
    return try {
        Settings.canDrawOverlays(context)
    } catch (error: Throwable) {
        throw StatusBarLyricsException(
            code = "permission_check_failed",
            message = "检查悬浮窗权限失败：${error.message ?: error.toString()}",
            details = mapOf("exception" to error.javaClass.name),
            cause = error,
        )
    }
}

internal interface StatusBarLyricsPreferences {
    fun read(): StatusBarLyricsConfig

    fun write(config: StatusBarLyricsConfig): Boolean
}

internal class SharedPreferencesStatusBarLyricsStore(
    context: Context,
) : StatusBarLyricsPreferences {
    private val preferences = context.applicationContext.getSharedPreferences(
        PREFERENCES_NAME,
        Context.MODE_PRIVATE,
    )

    override fun read(): StatusBarLyricsConfig {
        val values = preferences.all
        return StatusBarLyricsConfig(
            enabled = values[KEY_ENABLED] as? Boolean ?: false,
            xDp = (values[KEY_X] as? Number)?.toFloat() ?: 0f,
            yDp = (values[KEY_Y] as? Number)?.toFloat() ?: 0f,
            widthPercent = (values[KEY_WIDTH] as? Number)?.toInt()
                ?: StatusBarLyricsLimits.DEFAULT_WIDTH_PERCENT,
            fontSizeSp = (values[KEY_FONT_SIZE] as? Number)?.toFloat()
                ?: StatusBarLyricsLimits.DEFAULT_FONT_SP,
            textColor = (values[KEY_TEXT_COLOR] as? Number)?.toInt()
                ?: StatusBarLyricsLimits.DEFAULT_TEXT_COLOR,
            textOpacityPercent = (values[KEY_TEXT_OPACITY] as? Number)?.toInt()
                ?: StatusBarLyricsLimits.DEFAULT_TEXT_OPACITY_PERCENT,
            backgroundColor = (values[KEY_BACKGROUND_COLOR] as? Number)?.toInt()
                ?: StatusBarLyricsLimits.DEFAULT_BACKGROUND_COLOR,
            backgroundOpacityPercent = (values[KEY_BACKGROUND_OPACITY] as? Number)?.toInt()
                ?: StatusBarLyricsLimits.DEFAULT_BACKGROUND_OPACITY_PERCENT,
        ).sanitized()
    }

    override fun write(config: StatusBarLyricsConfig): Boolean {
        val normalized = config.sanitized()
        val committed = preferences.edit()
            .putBoolean(KEY_ENABLED, normalized.enabled)
            .putFloat(KEY_X, normalized.xDp)
            .putFloat(KEY_Y, normalized.yDp)
            .putInt(KEY_WIDTH, normalized.widthPercent)
            .putFloat(KEY_FONT_SIZE, normalized.fontSizeSp)
            .putInt(KEY_TEXT_COLOR, normalized.textColor)
            .putInt(KEY_TEXT_OPACITY, normalized.textOpacityPercent)
            .putInt(KEY_BACKGROUND_COLOR, normalized.backgroundColor)
            .putInt(KEY_BACKGROUND_OPACITY, normalized.backgroundOpacityPercent)
            .commit()
        return committed && read() == normalized
    }

    companion object {
        const val PREFERENCES_NAME = "rhine_status_bar_lyrics"
        const val KEY_ENABLED = "enabled"
        const val KEY_X = "x_dp"
        const val KEY_Y = "y_dp"
        const val KEY_WIDTH = "width_percent"
        const val KEY_FONT_SIZE = "font_size_sp"
        const val KEY_TEXT_COLOR = "text_color"
        const val KEY_TEXT_OPACITY = "text_opacity_percent"
        const val KEY_BACKGROUND_COLOR = "background_color"
        const val KEY_BACKGROUND_OPACITY = "background_opacity_percent"
    }
}
