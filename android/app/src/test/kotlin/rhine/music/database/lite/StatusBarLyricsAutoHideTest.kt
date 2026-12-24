package rhine.music.database.lite

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class StatusBarLyricsAutoHideTest {
    @Test
    fun enabledButNeverPlayingStaysHidden() {
        val autoHide = StatusBarLyricsAutoHide()
        assertEquals(
            StatusBarLyricsAutoHide.StateChange.NONE,
            autoHide.setPlaying(false, 1_000L),
        )
        assertFalse(autoHide.visible(enabled = true))
        assertFalse(autoHide.takeDueHide(10_000L))
    }

    @Test
    fun playingShowsImmediatelyAndStoppingWaitsThreeSeconds() {
        val autoHide = StatusBarLyricsAutoHide()
        assertEquals(
            StatusBarLyricsAutoHide.StateChange.NONE,
            autoHide.setPlaying(true, 1_000L),
        )
        assertTrue(autoHide.visible(enabled = true))

        assertEquals(
            StatusBarLyricsAutoHide.StateChange.SCHEDULE_HIDE,
            autoHide.setPlaying(false, 2_000L),
        )
        assertTrue(autoHide.visible(enabled = true))
        assertFalse(autoHide.takeDueHide(4_999L))
        assertTrue(autoHide.takeDueHide(5_000L))
        assertFalse(autoHide.visible(enabled = true))
    }

    @Test
    fun resumingWithinGraceCancelsHide() {
        val autoHide = StatusBarLyricsAutoHide()
        autoHide.setPlaying(true, 1_000L)
        autoHide.setPlaying(false, 2_000L)

        assertEquals(
            StatusBarLyricsAutoHide.StateChange.CANCEL_HIDE,
            autoHide.setPlaying(true, 4_500L),
        )
        assertTrue(autoHide.visible(enabled = true))
        assertFalse(autoHide.takeDueHide(10_000L))
    }

    @Test
    fun repeatedPausedUpdatesDoNotExtendDeadline() {
        val autoHide = StatusBarLyricsAutoHide()
        autoHide.setPlaying(true, 1_000L)
        assertEquals(
            StatusBarLyricsAutoHide.StateChange.SCHEDULE_HIDE,
            autoHide.setPlaying(false, 2_000L),
        )
        assertEquals(
            StatusBarLyricsAutoHide.StateChange.NONE,
            autoHide.setPlaying(false, 4_000L),
        )
        assertTrue(autoHide.takeDueHide(5_000L))
    }

    @Test
    fun disablingCancelsGraceButPreservesPlayingState() {
        val autoHide = StatusBarLyricsAutoHide()
        autoHide.setPlaying(true, 1_000L)
        autoHide.setPlaying(false, 2_000L)
        autoHide.cancelGrace()
        assertFalse(autoHide.visible(enabled = true))

        val playing = StatusBarLyricsAutoHide()
        playing.setPlaying(true, 1_000L)
        playing.cancelGrace()
        assertTrue(playing.playing)
        assertTrue(playing.visible(enabled = true))
        assertTrue(playing.visible(enabled = false).not())
    }

    @Test
    fun delayIsThreeSeconds() {
        assertEquals(3_000L, STATUS_BAR_LYRICS_HIDE_DELAY_MS)
        assertEquals(3_000L, StatusBarLyricsAutoHide().delayMs)
    }
}
