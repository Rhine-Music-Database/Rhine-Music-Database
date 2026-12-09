package rhine.music.database.lite

import android.media.AudioDeviceInfo

object LiteAudioRouting {
    fun setPreferredDevice(deviceInfo: AudioDeviceInfo): Boolean = true

    fun clear() {}
}
