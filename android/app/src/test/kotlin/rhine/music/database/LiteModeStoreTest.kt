package rhine.music.database

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class LiteModeStoreTest {
    private class FakeModePreferences(
        var stored: StoredModeValue,
        private var firstWriteResult: Boolean = true,
    ) : ModePreferences {
        private var writes = 0

        override fun read(): StoredModeValue = stored

        override fun write(value: StoredModeValue): Boolean {
            // SharedPreferences mutates its process-local map before commit reports disk status.
            stored = value
            writes++
            return if (writes == 1) firstWriteResult else true
        }
    }

    @Test fun `only absence is treated as the first launch chooser`() {
        assertEquals(ModeSelection.Missing, ModeSelection.decode(false, null))
        for (value in listOf(null, "", "FULL", "other", 1, true)) {
            assertEquals(ModeSelection.Invalid, ModeSelection.decode(true, value))
        }
    }

    @Test fun `both stored values resolve to distinct destinations`() {
        assertEquals(ModeSelection.Selected(RhineMode.FULL), ModeSelection.decode(true, "full"))
        assertEquals(ModeSelection.Selected(RhineMode.LITE), ModeSelection.decode(true, "lite"))
    }

    @Test fun `a failed write restores the missing key in the current process`() {
        val preferences = FakeModePreferences(StoredModeValue(present = false, value = null), false)
        val store = LiteModeStore(preferences)

        assertFalse(store.write(RhineMode.LITE))
        assertEquals(ModeSelection.Missing, store.read())
    }

    @Test fun `a failed write restores a previously selected mode`() {
        val preferences = FakeModePreferences(StoredModeValue(present = true, value = "full"), false)
        val store = LiteModeStore(preferences)

        assertFalse(store.write(RhineMode.LITE))
        assertEquals(ModeSelection.Selected(RhineMode.FULL), store.read())
    }

    @Test fun `a failed write preserves an invalid stored value for explicit recovery`() {
        val preferences = FakeModePreferences(StoredModeValue(present = true, value = 7), false)
        val store = LiteModeStore(preferences)

        assertFalse(store.write(RhineMode.FULL))
        assertEquals(ModeSelection.Invalid, store.read())
    }

    @Test fun `a successful write is confirmed by reading back the selected mode`() {
        val store = LiteModeStore(FakeModePreferences(StoredModeValue(false, null)))

        assertTrue(store.write(RhineMode.LITE))
        assertEquals(ModeSelection.Selected(RhineMode.LITE), store.read())
    }
}
