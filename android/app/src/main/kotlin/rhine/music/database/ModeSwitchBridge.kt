package rhine.music.database

import android.content.Context

/**
 * Native Qt entry point for changing the next-launch mode.
 *
 * It deliberately shares [LiteModeStore] with Flutter so FullMode and LiteMode
 * cannot drift into separate preference formats.
 */
object ModeSwitchBridge {
    @JvmStatic
    fun save(context: Context, mode: String): Boolean {
        val requested = RhineMode.parse(mode) ?: return false
        return LiteModeStore(context).write(requested)
    }
}
