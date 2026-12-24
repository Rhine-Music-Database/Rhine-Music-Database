package rhine.music.database.lite

internal const val STATUS_BAR_LYRICS_HIDE_DELAY_MS = 3000L

/**
 * 状态栏歌词的播放可见性与三秒宽限状态机。
 *
 * - 播放中：立即可见。
 * - 播放停止：保留三秒宽限；期限内恢复播放则取消隐藏。
 * - 从未播放或宽限结束：即使开关仍启用，也不显示“暂无歌词信息”。
 * - 关闭开关只清除宽限，保留 playing，供重新开启时立即恢复。
 */
internal class StatusBarLyricsAutoHide(
    val delayMs: Long = STATUS_BAR_LYRICS_HIDE_DELAY_MS,
) {
    var playing: Boolean = false
        private set
    var graceActive: Boolean = false
        private set
    private var hideAtMs: Long? = null

    fun setPlaying(playing: Boolean, nowMs: Long): StateChange {
        if (playing) {
            val cancelled = hideAtMs != null
            this.playing = true
            graceActive = false
            hideAtMs = null
            return if (cancelled) StateChange.CANCEL_HIDE else StateChange.NONE
        }
        val wasPlaying = this.playing
        this.playing = false
        if (!wasPlaying || graceActive) {
            return StateChange.NONE
        }
        graceActive = true
        hideAtMs = nowMs + delayMs.coerceAtLeast(0L)
        return StateChange.SCHEDULE_HIDE
    }

    fun visible(enabled: Boolean): Boolean =
        enabled && (playing || graceActive)

    fun cancelGrace() {
        graceActive = false
        hideAtMs = null
    }

    fun takeDueHide(nowMs: Long): Boolean {
        val deadline = hideAtMs ?: return false
        if (playing || nowMs < deadline) {
            return false
        }
        graceActive = false
        hideAtMs = null
        return true
    }

    enum class StateChange {
        NONE,
        SCHEDULE_HIDE,
        CANCEL_HIDE,
    }
}
