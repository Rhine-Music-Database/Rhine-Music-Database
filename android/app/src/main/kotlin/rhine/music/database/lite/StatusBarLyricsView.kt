package rhine.music.database.lite

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Typeface
import android.os.SystemClock
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import kotlin.math.ceil
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt

/**
 * 自绘任务栏风格歌词浮窗。
 *
 * 行内容切换时只替换绘制文本并重置滚动起点，不创建任何过渡动画；只有单行文本
 * 宽度超过浮窗内容区时才逐帧横向滚动。触摸由本视图消费，拖动增量交给
 * [StatusBarLyricsOverlay] 更新 WindowManager.LayoutParams。
 */
internal class StatusBarLyricsView(
    context: Context,
    private val onDragStart: () -> Unit,
    private val onDrag: (Float, Float) -> Unit,
    private val onDragEnd: () -> Unit,
    private val onHeightChanged: (Int) -> Unit,
) : View(context) {
    private val density = resources.displayMetrics.density
    private val primaryPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL)
    }
    private val secondaryPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        typeface = Typeface.create("sans-serif", Typeface.NORMAL)
    }
    private val backgroundPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.FILL
    }
    private val cornerRadiusPx = 7f * density
    private val horizontalPaddingPx = 7f * density
    private val verticalPaddingPx = 3f * density
    private val lineGapPx = 2f * density
    private val marqueeGapPx = 42f * density
    private val marqueeSpeedPxPerSecond = 30f * density
    private val touchSlop = ViewConfiguration.get(context).scaledTouchSlop

    var primaryText: String = ""
        private set
    var secondaryText: String = ""
        private set

    var fontSizeSp: Float = StatusBarLyricsLimits.DEFAULT_FONT_SP
        private set
    private var scaledDensity = density * resources.configuration.fontScale.coerceAtLeast(0.1f)
    private var primaryStartedAtMs = SystemClock.uptimeMillis()
    private var secondaryStartedAtMs = primaryStartedAtMs

    private var downRawX = 0f
    private var downRawY = 0f
    private var dragging = false

    init {
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
        applyColors(
            textColor = StatusBarLyricsLimits.DEFAULT_TEXT_COLOR,
            textOpacityPercent = StatusBarLyricsLimits.DEFAULT_TEXT_OPACITY_PERCENT,
            backgroundColor = StatusBarLyricsLimits.DEFAULT_BACKGROUND_COLOR,
            backgroundOpacityPercent =
                StatusBarLyricsLimits.DEFAULT_BACKGROUND_OPACITY_PERCENT,
        )
        updateTextSizes()
    }

    fun updateAppearance(
        fontSizeSp: Float,
        scaledDensity: Float,
        textColor: Int,
        textOpacityPercent: Int,
        backgroundColor: Int,
        backgroundOpacityPercent: Int,
    ) {
        val normalized = if (fontSizeSp.isFinite()) {
            fontSizeSp.coerceIn(
                StatusBarLyricsLimits.MIN_FONT_SP,
                StatusBarLyricsLimits.MAX_FONT_SP,
            )
        } else {
            StatusBarLyricsLimits.DEFAULT_FONT_SP
        }
        val safeScaledDensity = if (scaledDensity.isFinite() && scaledDensity > 0f) {
            scaledDensity
        } else {
            this.scaledDensity
        }
        val nextTextArgb = colorWithOpacity(textColor, textOpacityPercent)
        val nextBackgroundArgb = colorWithOpacity(
            backgroundColor,
            backgroundOpacityPercent,
        )
        val changed =
            this.fontSizeSp != normalized ||
                this.scaledDensity != safeScaledDensity ||
                primaryPaint.color != nextTextArgb ||
                backgroundPaint.color != nextBackgroundArgb
        this.fontSizeSp = normalized
        this.scaledDensity = safeScaledDensity
        primaryPaint.color = nextTextArgb
        secondaryPaint.color = nextTextArgb
        backgroundPaint.color = nextBackgroundArgb
        if (changed) {
            updateTextSizes()
            requestLayout()
            invalidate()
        }
    }

    fun setLyrics(primary: String, secondary: String) {
        val nextPrimary = primary.trim()
        val nextSecondary = secondary.trim()
        if (nextPrimary == primaryText && nextSecondary == secondaryText) {
            return
        }
        primaryText = nextPrimary
        secondaryText = nextSecondary
        val now = SystemClock.uptimeMillis()
        primaryStartedAtMs = now
        secondaryStartedAtMs = now
        // 直接替换内容并重新测量，不保留上一行任何透明度/位移状态。
        requestLayout()
        invalidate()
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val width = MeasureSpec.getSize(widthMeasureSpec)
        val height = desiredHeightPx()
        setMeasuredDimension(
            width,
            resolveSize(height, heightMeasureSpec),
        )
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        if (h != oldh && h > 0) {
            // 等当前 layout pass 结束后再让 WindowManager 重新夹取 Y。
            post {
                if (height == h) {
                    onHeightChanged(h)
                }
            }
        }
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val width = width.toFloat()
        val height = height.toFloat()
        if (width <= 0f || height <= 0f) {
            return
        }
        if (backgroundPaint.alpha > 0) {
            val radius = min(cornerRadiusPx, height / 2f)
            canvas.drawRoundRect(0f, 0f, width, height, radius, radius, backgroundPaint)
        }

        val contentLeft = horizontalPaddingPx
        val contentRight = width - horizontalPaddingPx
        val contentWidth = contentRight - contentLeft
        if (contentWidth <= 0f) {
            return
        }
        val primaryVisible = if (primaryText.isEmpty()) PLACEHOLDER else primaryText
        val showSecondary = primaryText.isNotEmpty() && secondaryText.isNotEmpty()
        val primaryMetrics = primaryPaint.fontMetrics
        val secondaryMetrics = secondaryPaint.fontMetrics
        val primaryLineHeight = ceil(primaryMetrics.descent - primaryMetrics.ascent)
        val secondaryLineHeight = ceil(secondaryMetrics.descent - secondaryMetrics.ascent)

        val primaryTop = verticalPaddingPx
        val primaryBaseline = primaryTop - primaryMetrics.ascent
        var primaryOverflow = false
        canvas.save()
        canvas.clipRect(
            contentLeft,
            primaryTop,
            contentRight,
            primaryTop + primaryLineHeight,
        )
        primaryOverflow = drawRow(
            canvas = canvas,
            text = primaryVisible,
            paint = primaryPaint,
            contentLeft = contentLeft,
            contentRight = contentRight,
            baseline = primaryBaseline,
            startedAtMs = primaryStartedAtMs,
        )
        canvas.restore()

        var secondaryOverflow = false
        if (showSecondary) {
            val secondaryTop = primaryTop + primaryLineHeight + lineGapPx
            val secondaryBaseline = secondaryTop - secondaryMetrics.ascent
            canvas.save()
            canvas.clipRect(
                contentLeft,
                secondaryTop,
                contentRight,
                secondaryTop + secondaryLineHeight,
            )
            secondaryOverflow = drawRow(
                canvas = canvas,
                text = secondaryText,
                paint = secondaryPaint,
                contentLeft = contentLeft,
                contentRight = contentRight,
                baseline = secondaryBaseline,
                startedAtMs = secondaryStartedAtMs,
            )
            canvas.restore()
        }

        if (primaryOverflow || secondaryOverflow) {
            postInvalidateOnAnimation()
        }
    }

    private fun drawRow(
        canvas: Canvas,
        text: String,
        paint: Paint,
        contentLeft: Float,
        contentRight: Float,
        baseline: Float,
        startedAtMs: Long,
    ): Boolean {
        val contentWidth = contentRight - contentLeft
        val textWidth = paint.measureText(text)
        if (textWidth <= contentWidth) {
            canvas.drawText(
                text,
                contentLeft + (contentWidth - textWidth) / 2f,
                baseline,
                paint,
            )
            return false
        }

        val elapsedMs = (SystemClock.uptimeMillis() - startedAtMs).coerceAtLeast(0L)
        val movingMs = (elapsedMs - START_PAUSE_MS).coerceAtLeast(0L)
        val cyclePx = textWidth + marqueeGapPx
        val travelledPx = (movingMs / 1000f) * marqueeSpeedPxPerSecond
        val offsetPx = travelledPx % cyclePx
        val firstX = contentLeft - offsetPx
        canvas.drawText(text, firstX, baseline, paint)
        val repeatedX = firstX + cyclePx
        if (repeatedX < contentRight) {
            canvas.drawText(text, repeatedX, baseline, paint)
        }
        return true
    }

    private fun desiredHeightPx(): Int {
        val primaryMetrics = primaryPaint.fontMetrics
        val primaryLineHeight = ceil(primaryMetrics.descent - primaryMetrics.ascent)
        val hasSecondary = primaryText.isNotEmpty() && secondaryText.isNotEmpty()
        val secondaryLineHeight = if (hasSecondary) {
            val metrics = secondaryPaint.fontMetrics
            ceil(metrics.descent - metrics.ascent) + lineGapPx
        } else {
            0f
        }
        return (verticalPaddingPx * 2f + primaryLineHeight + secondaryLineHeight)
            .toInt()
            .coerceAtLeast(1)
    }

    private fun updateTextSizes() {
        primaryPaint.textSize = fontSizeSp * scaledDensity
        val secondarySp = max(
            StatusBarLyricsLimits.MIN_FONT_SP,
            fontSizeSp * SECONDARY_FONT_SCALE,
        )
        secondaryPaint.textSize = secondarySp * scaledDensity
    }

    private fun applyColors(
        textColor: Int,
        textOpacityPercent: Int,
        backgroundColor: Int,
        backgroundOpacityPercent: Int,
    ) {
        val textArgb = colorWithOpacity(textColor, textOpacityPercent)
        val backgroundArgb = colorWithOpacity(
            backgroundColor,
            backgroundOpacityPercent,
        )
        primaryPaint.color = textArgb
        secondaryPaint.color = textArgb
        backgroundPaint.color = backgroundArgb
    }

    private fun colorWithOpacity(rgb: Int, opacityPercent: Int): Int {
        val safeRgb = rgb.coerceIn(
            StatusBarLyricsLimits.MIN_COLOR,
            StatusBarLyricsLimits.MAX_COLOR,
        )
        val safeOpacity = opacityPercent.coerceIn(
            StatusBarLyricsLimits.MIN_OPACITY_PERCENT,
            StatusBarLyricsLimits.MAX_OPACITY_PERCENT,
        )
        val alpha = (safeOpacity * 255f / 100f).roundToInt()
        return Color.argb(
            alpha,
            Color.red(safeRgb),
            Color.green(safeRgb),
            Color.blue(safeRgb),
        )
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                downRawX = event.rawX
                downRawY = event.rawY
                dragging = false
                return true
            }
            MotionEvent.ACTION_MOVE -> {
                val dx = event.rawX - downRawX
                val dy = event.rawY - downRawY
                if (!dragging && hypot(dx.toDouble(), dy.toDouble()) > touchSlop) {
                    dragging = true
                    onDragStart()
                }
                if (dragging) {
                    onDrag(dx, dy)
                }
                return true
            }
            MotionEvent.ACTION_UP -> {
                if (dragging) {
                    onDrag(event.rawX - downRawX, event.rawY - downRawY)
                    onDragEnd()
                    dragging = false
                } else {
                    performClick()
                }
                return true
            }
            MotionEvent.ACTION_CANCEL -> {
                if (dragging) {
                    onDragEnd()
                    dragging = false
                }
                return true
            }
        }
        return super.onTouchEvent(event)
    }

    override fun performClick(): Boolean {
        super.performClick()
        return true
    }

    private companion object {
        const val PLACEHOLDER = "状态栏歌词"
        const val START_PAUSE_MS = 650L
        const val SECONDARY_FONT_SCALE = 0.78f
    }
}
