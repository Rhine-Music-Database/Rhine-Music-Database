package rhine.music.database.lite

import org.junit.Assert.assertEquals
import org.junit.Test

class FlickUac2FormatTest {
    @Test
    fun nativeDsd64UsesOneCarrierFactorBeforeDartAddsTheDsdFactor() {
        assertEquals(352_800, uac2NativeDsdCarrierRate(88_200, 4))
        assertEquals(352_800, uac2NativeDsdCarrierRate(352_800, 1))
    }

    @Test
    fun nativeDsdCarrierClampsInvalidSubslotSizes() {
        assertEquals(352_800, uac2NativeDsdCarrierRate(352_800, 0))
        assertEquals(1_411_200, uac2NativeDsdCarrierRate(352_800, 8))
    }
}
