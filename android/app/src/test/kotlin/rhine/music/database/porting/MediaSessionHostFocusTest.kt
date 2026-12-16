package rhine.music.database.porting

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class MediaSessionHostFocusTest {
    @Test
    fun playbackTransitionsAcquireAndReleaseFocus() {
        assertEquals(AudioFocusUpdate.acquire, audioFocusUpdateFor(playingNow = true, focusHeld = false))
        assertEquals(AudioFocusUpdate.release, audioFocusUpdateFor(playingNow = false, focusHeld = true))
        assertEquals(AudioFocusUpdate.none, audioFocusUpdateFor(playingNow = true, focusHeld = true))
        assertEquals(AudioFocusUpdate.none, audioFocusUpdateFor(playingNow = false, focusHeld = false))
    }

    @Test
    fun pausedPlaybackNeverDucksTheSystem() {
        assertTrue(shouldDuckSystemAudio(playingNow = true))
        assertFalse(shouldDuckSystemAudio(playingNow = false))
    }
}
