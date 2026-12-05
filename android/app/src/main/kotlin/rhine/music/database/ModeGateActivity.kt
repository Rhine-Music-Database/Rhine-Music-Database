package rhine.music.database

import android.app.Activity
import android.app.Dialog
import android.content.Intent
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.os.Bundle
import android.view.Gravity
import android.view.ViewGroup
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView

/** 在 Flutter 宿主启动前选择模式。只启动固定的内部组件，不转发外部 Intent 数据。 */
class ModeGateActivity : Activity() {
    private var dialog: Dialog? = null
    private var restoredMode: RhineMode? = null

    internal fun fromRestoredBusiness(mode: RhineMode): ModeGateActivity = apply { restoredMode = mode }

    override fun onCreate(savedInstanceState: Bundle?) {
        // 由系统恢复旧业务记录时，可能携带属于旧 Flutter Activity 的状态。
        super.onCreate(if (restoredMode != null) null else savedInstanceState)
        val running = ModeLaunchSession.runningMode()
        if (running != null && restoredMode == null) {
            openExisting(running)
            return
        }
        readMode()
    }

    override fun onRestoreInstanceState(savedInstanceState: Bundle) {
        // Android 在 onStart 后仍会传回旧业务记录的 Bundle，不能恢复它的视图层级。
        if (restoredMode == null) super.onRestoreInstanceState(savedInstanceState)
    }

    override fun onPostCreate(savedInstanceState: Bundle?) {
        // 该回调要求调用父类；被替换宿主的状态仍不得传给原生 Gate。
        super.onPostCreate(if (restoredMode != null) null else savedInstanceState)
    }

    private fun readMode() {
        when (val selected = LiteModeStore(this).read()) {
            ModeSelection.Missing -> showModeChoices()
            ModeSelection.Invalid -> showInvalidMode()
            is ModeSelection.Selected -> openSelected(restoredMode ?: selected.mode)
        }
    }

    private fun showModeChoices(saveFailed: Boolean = false) {
        showDialog(
            title = "选择使用模式",
            message = (if (saveFailed) "未能保存模式，请重试。\n\n" else "") + MODE_MESSAGE,
            actions = listOf(
                TerminalAction("行动模式", primary = true) { saveMode(RhineMode.LITE) },
                TerminalAction("完全模式（过时）") { saveMode(RhineMode.FULL) },
                TerminalAction("退出") { finishAffinity() },
            ),
        )
    }

    private fun saveMode(mode: RhineMode) {
        if (LiteModeStore(this).write(mode)) openSelected(mode) else showModeChoices(saveFailed = true)
    }

    private fun showInvalidMode() {
        showDialog(
            title = "无法读取使用模式",
            message = "已保存的模式无效。请重试或退出应用。",
            actions = listOf(
                TerminalAction("重试", primary = true) { readMode() },
                TerminalAction("退出") { finishAffinity() },
            ),
        )
    }

    private data class TerminalAction(
        val label: String,
        val primary: Boolean = false,
        val onSelected: () -> Unit,
    )

    private fun showDialog(
        title: String,
        message: String,
        actions: List<TerminalAction>,
    ) {
        if (isFinishing || isDestroyed) return
        dialog?.dismiss()
        val terminal = Dialog(this).apply { setCancelable(false) }
        val body = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(22), dp(20), dp(22), dp(18))
            background = GradientDrawable().apply {
                setColor(Color.rgb(19, 28, 24))
                setStroke(dp(1), Color.rgb(59, 71, 61))
            }
        }
        body.addView(TextView(this).apply {
            text = title
            setTextColor(Color.rgb(236, 238, 226))
            textSize = 20f
            setTypeface(typeface, Typeface.BOLD)
        })
        body.addView(TextView(this).apply {
            text = message
            setTextColor(Color.rgb(161, 173, 153))
            textSize = 14f
            setLineSpacing(dp(4).toFloat(), 1f)
            setPadding(0, dp(14), 0, dp(8))
        })
        for (action in actions) {
            body.addView(TextView(this).apply {
                text = action.label
                gravity = Gravity.CENTER
                textSize = 14f
                setTypeface(typeface, Typeface.BOLD)
                setTextColor(
                    if (action.primary) Color.rgb(19, 28, 24) else Color.rgb(236, 238, 226),
                )
                background = GradientDrawable().apply {
                    setColor(
                        if (action.primary) Color.rgb(199, 155, 57) else Color.rgb(32, 42, 35),
                    )
                    setStroke(dp(1), Color.rgb(59, 71, 61))
                }
                isClickable = true
                isFocusable = true
                setOnClickListener {
                    dialog?.dismiss()
                    action.onSelected()
                }
            }, LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                dp(46),
            ).apply { topMargin = dp(8) })
        }
        val scroll = ScrollView(this).apply {
            addView(body)
            isFillViewport = true
        }
        terminal.setContentView(scroll)
        terminal.window?.setBackgroundDrawableResource(android.R.color.transparent)
        terminal.window?.setLayout(
            (resources.displayMetrics.widthPixels * .86f).toInt(),
            ViewGroup.LayoutParams.WRAP_CONTENT,
        )
        dialog = terminal
        terminal.show()
    }

    private fun dp(value: Int): Int =
        (value * resources.displayMetrics.density).toInt()

    private fun openExisting(mode: RhineMode) {
        startActivity(ModeLaunchSession.intent(this, mode).addFlags(
            Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP,
        ))
        finish()
    }

    private fun openSelected(mode: RhineMode) {
        ModeLaunchSession.allow(mode)
        // 旧业务组件被替换成此 Gate 时，CLEAR_TOP 会把 Intent 递回这个替代实例。
        val intent = ModeLaunchSession.intent(this, mode)
        if (restoredMode == null) {
            intent.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP)
        }
        startActivity(intent)
        finish()
    }

    @Deprecated("The mode dialogs are only dismissed by their explicit choices")
    override fun onBackPressed() = Unit

    override fun onDestroy() {
        dialog?.dismiss()
        dialog = null
        super.onDestroy()
    }

    private companion object {
        const val MODE_MESSAGE = """完全模式（过时）
和其他平台接近的界面样式和性能开销；不建议 GPU 性能低于 Snapdragon 8 Gen 5 的设备选择。

行动模式
更多动画和新功能，性能更好，但是没有 3D 功能。"""
    }
}
