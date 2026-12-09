package com.mossapps.flick

/**
 * JNI façade for the symbols exported by Flick's Rust audio library.
 *
 * This class is not an Android Activity. The Rust exports are tied to the
 * upstream JVM name `com.mossapps.flick.MainActivity`, so the Lite USB bridge
 * calls these instance methods after `RustLib.init` has loaded the library.
 */
class MainActivity {
    external fun nativeRegisterRustDirectUsbDevice(
        fd: Int,
        vendorId: Int,
        productId: Int,
        productName: String,
        deviceName: String?,
        claimedInterfaces: IntArray,
    ): Boolean

    external fun nativeSetRustDirectUsbPlaybackFormat(
        sampleRate: Int,
        bitDepth: Int,
        channels: Int,
        isDop: Boolean,
        isNativeDsd: Boolean,
    ): Boolean

    external fun nativeSetRustDirectUsbLockEnabled(enabled: Boolean): Boolean

    external fun nativeHasRustDirectUsbHardwareVolume(): Boolean

    external fun nativeGetRustDirectUsbHardwareVolume(): Double

    external fun nativeGetRustDirectUsbHardwareVolumeSliderFloor(
        generation: Long,
    ): Double

    external fun nativeSetRustDirectUsbHardwareVolume(
        volume: Double,
        generation: Long,
        sliderCurve: Boolean,
    ): Boolean

    external fun nativeQueueRustDirectUsbHardwareVolumeRestore(
        volume: Double,
        generation: Long,
        stageOnly: Boolean,
    ): Boolean

    external fun nativeGetRustDirectUsbHardwareMute(): Int

    external fun nativeSetRustDirectUsbHardwareMute(
        muted: Boolean,
        generation: Long,
    ): Boolean

    external fun nativeVerifyRustDirectUsbHardwareVolumeHealth(
        generation: Long,
    ): Int

    external fun nativeClearRustDirectUsbPlayback(): Boolean

    external fun nativeWaitRustDirectUsbSessionStopped(timeoutMs: Int): Boolean

    external fun nativeSetRustDirectUsbReconnectTarget(
        deviceName: String?,
        cancel: Boolean,
    ): Boolean

    external fun nativeIsRustDirectUsbSessionActive(): Boolean

    external fun nativeMarkRustDirectUsbFallback(reason: String?): Boolean

    external fun nativeGetRustAudioDebugStateJson(): String?

    external fun nativeSetRustDeveloperMode(enabled: Boolean)

    companion object {
        @JvmStatic
        external fun nativeGetRustDirectUsbHardwareVolumeGeneration(
            requireHardwareControl: Boolean,
        ): Long
    }
}
