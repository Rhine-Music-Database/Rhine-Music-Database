package rhine.music.database.lite

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class FlickUac2VolumeTest {
    @Test
    fun zeroAndMutedSystemVolumeRequestHardwareMute() {
        assertTrue(uac2HardwareMuteTarget(0.0, systemMuted = false, explicitHardwareMute = null))
        assertTrue(uac2HardwareMuteTarget(0.5, systemMuted = true, explicitHardwareMute = null))
    }

    @Test
    fun audibleVolumeDoesNotOverrideExplicitMute() {
        assertTrue(uac2HardwareMuteTarget(0.8, systemMuted = false, explicitHardwareMute = true))
        assertFalse(uac2HardwareMuteTarget(0.0, systemMuted = true, explicitHardwareMute = false))
    }
}
