package rhine.music.database.lite

import org.junit.Assert.assertEquals
import org.junit.Test

class StatusBarLyricsConfigTest {
    @Test
    fun defaultColorsAreBlackTextAndTransparentWhiteMask() {
        val config = StatusBarLyricsConfig()
        assertEquals(0x000000, config.textColor)
        assertEquals(100, config.textOpacityPercent)
        assertEquals(0xFFFFFF, config.backgroundColor)
        assertEquals(0, config.backgroundOpacityPercent)
    }

    @Test
    fun colorAndOpacityAreClampedToSupportedRange() {
        val low = StatusBarLyricsConfig(
            textColor = -1,
            textOpacityPercent = -10,
            backgroundColor = -1,
            backgroundOpacityPercent = -1,
        ).sanitized()
        assertEquals(0x000000, low.textColor)
        assertEquals(0, low.textOpacityPercent)
        assertEquals(0x000000, low.backgroundColor)
        assertEquals(0, low.backgroundOpacityPercent)

        val high = StatusBarLyricsConfig(
            textColor = 0x1000000,
            textOpacityPercent = 180,
            backgroundColor = 0x1000000,
            backgroundOpacityPercent = 180,
        ).sanitized()
        assertEquals(0xFFFFFF, high.textColor)
        assertEquals(100, high.textOpacityPercent)
        assertEquals(0xFFFFFF, high.backgroundColor)
        assertEquals(100, high.backgroundOpacityPercent)
    }

    @Test
    fun widthAndFontAreClampedToSupportedRange() {
        val narrow = StatusBarLyricsConfig(widthPercent = 2, fontSizeSp = 2f).sanitized()
        assertEquals(StatusBarLyricsLimits.MIN_WIDTH_PERCENT, narrow.widthPercent)
        assertEquals(StatusBarLyricsLimits.MIN_FONT_SP, narrow.fontSizeSp, 0.001f)

        val wide = StatusBarLyricsConfig(widthPercent = 180, fontSizeSp = 80f).sanitized()
        assertEquals(StatusBarLyricsLimits.MAX_WIDTH_PERCENT, wide.widthPercent)
        assertEquals(StatusBarLyricsLimits.MAX_FONT_SP, wide.fontSizeSp, 0.001f)
    }

    @Test
    fun nonFiniteValuesFallBackWithoutBreakingCoordinates() {
        val config = StatusBarLyricsConfig(
            xDp = Float.NaN,
            yDp = Float.NEGATIVE_INFINITY,
            fontSizeSp = Float.NaN,
        ).sanitized()
        assertEquals(0f, config.xDp, 0f)
        assertEquals(0f, config.yDp, 0f)
        assertEquals(StatusBarLyricsLimits.DEFAULT_FONT_SP, config.fontSizeSp, 0.001f)
    }

    @Test
    fun xIsCenteredAtZeroAndYIsScreenTopAtZero() {
        val width = StatusBarLyricsGeometry.overlayWidthPx(1000, 40)
        assertEquals(400, width)
        assertEquals(300, StatusBarLyricsGeometry.leftPx(1000, width, 0f, 2f))
        assertEquals(0, StatusBarLyricsGeometry.topPx(2000, 100, 0f, 2f))
        assertEquals(500, StatusBarLyricsGeometry.leftPx(1000, width, 100f, 2f))
        assertEquals(120, StatusBarLyricsGeometry.topPx(2000, 100, 60f, 2f))
    }

    @Test
    fun coordinatesClampToCurrentScreenBounds() {
        val maxX = StatusBarLyricsGeometry.maxXDp(1000, 400, 2f)
        val maxY = StatusBarLyricsGeometry.maxYDp(2000, 100, 2f)
        assertEquals(150f, maxX, 0.001f)
        assertEquals(950f, maxY, 0.001f)
        val config = StatusBarLyricsConfig(
            enabled = true,
            xDp = 999f,
            yDp = 999f,
            widthPercent = 40,
        ).clamped(maxXDp = maxX, maxYDp = maxY)
        assertEquals(150f, config.xDp, 0.001f)
        assertEquals(950f, config.yDp, 0.001f)

        val left = StatusBarLyricsGeometry.leftPx(1000, 400, config.xDp, 2f)
        assertEquals(600, left)
        assertEquals(1900, StatusBarLyricsGeometry.topPx(2000, 100, config.yDp, 2f))
        assertEquals(
            150f,
            StatusBarLyricsGeometry.xDpFromLeftPx(left, 1000, 400, 2f),
            0.001f,
        )
        assertEquals(
            950f,
            StatusBarLyricsGeometry.yDpFromTopPx(1900, 2000, 100, 2f),
            0.001f,
        )
    }

    @Test
    fun widthPercentIsAppliedDirectlyToScreenWidth() {
        assertEquals(100, StatusBarLyricsGeometry.overlayWidthPx(1000, 10))
        assertEquals(1000, StatusBarLyricsGeometry.overlayWidthPx(1000, 100))
        assertEquals(1, StatusBarLyricsGeometry.overlayWidthPx(1, 10))
        assertEquals(0f, StatusBarLyricsGeometry.maxXDp(1000, 1000, 2f), 0.001f)
    }
}
