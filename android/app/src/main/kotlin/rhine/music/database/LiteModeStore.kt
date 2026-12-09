package rhine.music.database

import android.content.Context
import io.flutter.plugin.common.BinaryMessenger
import io.flutter.plugin.common.MethodChannel

enum class RhineMode(val wire: String) {
    FULL("full"),
    LITE("lite");

    companion object {
        fun parse(value: Any?): RhineMode? = entries.firstOrNull { it.wire == value }
    }
}

sealed interface ModeSelection {
    data object Missing : ModeSelection
    data object Invalid : ModeSelection
    data class Selected(val mode: RhineMode) : ModeSelection

    companion object {
        fun decode(present: Boolean, value: Any?): ModeSelection = when {
            !present -> Missing
            else -> RhineMode.parse(value)?.let(::Selected) ?: Invalid
        }
    }
}

internal data class StoredModeValue(val present: Boolean, val value: Any?)

/** Keeps the mode write path testable without an Android Context in JVM unit tests. */
internal interface ModePreferences {
    fun read(): StoredModeValue

    /** Replaces the sole mode key with [value], committing synchronously. */
    fun write(value: StoredModeValue): Boolean
}

/** 唯一的模式持久化端口。调用者必须检查同步提交及读回结果。 */
class LiteModeStore internal constructor(private val preferences: ModePreferences) {
    constructor(context: Context) : this(
        SharedPreferencesModePreferences(
            context.getSharedPreferences("rhine_mode", Context.MODE_PRIVATE),
        ),
    )

    fun read(): ModeSelection {
        val value = preferences.read()
        return ModeSelection.decode(value.present, value.value)
    }

    fun write(mode: RhineMode): Boolean {
        val previous = preferences.read()
        val requested = StoredModeValue(present = true, value = mode.wire)
        if (preferences.write(requested) && read() == ModeSelection.Selected(mode)) {
            return true
        }

        // SharedPreferences updates its in-process map before disk IO. A failed commit must
        // restore that map as well, or a later gate in this process could route to an unsaved mode.
        preferences.write(previous)
        return false
    }

    private companion object {
        const val KEY = "mode"
    }
}

private class SharedPreferencesModePreferences(
    private val preferences: android.content.SharedPreferences,
) : ModePreferences {
    override fun read(): StoredModeValue {
        val values = preferences.all
        return StoredModeValue(values.containsKey(KEY), values[KEY])
    }

    override fun write(value: StoredModeValue): Boolean {
        val editor = preferences.edit().remove(KEY)
        if (value.present) editor.putStoredValue(KEY, value.value) ?: return false
        return editor.commit()
    }

    private fun android.content.SharedPreferences.Editor.putStoredValue(
        key: String,
        value: Any?,
    ): android.content.SharedPreferences.Editor? = when (value) {
        is String -> putString(key, value)
        is Boolean -> putBoolean(key, value)
        is Float -> putFloat(key, value)
        is Int -> putInt(key, value)
        is Long -> putLong(key, value)
        is Set<*> -> {
            if (value.all { it is String }) {
                @Suppress("UNCHECKED_CAST")
                putStringSet(key, value as Set<String>)
            } else {
                null
            }
        }
        // SharedPreferences cannot contain a null value. Unknown raw types should not be erased.
        else -> null
    }

    private companion object {
        const val KEY = "mode"
    }
}

internal object ModeChannel {
    fun install(messenger: BinaryMessenger, context: Context): MethodChannel {
        val store = LiteModeStore(context)
        return MethodChannel(messenger, "rhine.music/mode").apply {
            setMethodCallHandler { call, result ->
                when (call.method) {
                    "read" -> result.success(when (val selection = store.read()) {
                        ModeSelection.Missing -> "missing"
                        ModeSelection.Invalid -> "invalid"
                        is ModeSelection.Selected -> selection.mode.wire
                    })
                    "write" -> {
                        val mode = RhineMode.parse(call.arguments)
                        when {
                            mode == null -> result.error("invalid-mode", "Unknown app mode", null)
                            store.write(mode) -> result.success(mode.wire)
                            else -> result.error("write-failed", "Could not save app mode", null)
                        }
                    }
                    else -> result.notImplemented()
                }
            }
        }
    }
}
