package rhine.music.database.lite

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.media.MediaPlayer
import android.media.audiofx.DynamicsProcessing
import android.media.audiofx.EnvironmentalReverb
import android.media.audiofx.Equalizer
import android.media.audiofx.LoudnessEnhancer
import android.media.audiofx.Virtualizer
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import io.flutter.plugin.common.BinaryMessenger
import io.flutter.plugin.common.MethodCall
import io.flutter.plugin.common.MethodChannel

class LiteAudioChannel(
    private val messenger: BinaryMessenger,
    private val contextProvider: () -> Context?,
) {

    private val methodChannel = MethodChannel(messenger, CHANNEL)

    private var player: MediaPlayer? = null
    private var equalizer: Equalizer? = null
    private var dynamics: DynamicsProcessing? = null
    private var reverb: EnvironmentalReverb? = null
    private var virtualizer: Virtualizer? = null
    private var booster: LoudnessEnhancer? = null
    private var attachedSessionId: Int? = null

    fun attach() {
        methodChannel.setMethodCallHandler { call, result ->
            when (call.method) {
                "prepare" -> {
                    val url = call.argument<String>("url")
                    if (url.isNullOrEmpty()) {
                        result.error("INVALID_ARGUMENT", "url is required", null)
                        return@setMethodCallHandler
                    }
                    result.success(prepare(url))
                }
                "play" -> result.success(play())
                "pause" -> result.success(pause())
                "seekTo" -> {
                    val position = call.argument<Number>("positionMs")?.toDouble()
                    if (position == null) {
                        result.error("INVALID_ARGUMENT", "positionMs is required", null)
                        return@setMethodCallHandler
                    }
                    result.success(seekTo(position))
                }
                "stop" -> result.success(stop())
                "dispose" -> result.success(dispose())
                "audioSessionId" -> result.success(audioSessionId())
                "apply" -> {
                    apply(call.arguments)
                    result.success(null)
                }
                "release" -> {
                    releaseEffects()
                    result.success(null)
                }
                "uac2Devices" -> result.success(uac2Devices())
                "uac2Permission" -> result.success(true)
                "uac2Route" -> result.success(route(call.arguments))
                "uac2ClearRoute" -> result.success(clearRoute())
                "uac2Settings" -> result.success(null)
                else -> result.notImplemented()
            }
        }
    }

    fun detach() {
        methodChannel.setMethodCallHandler(null)
        releaseEffects()
        stop()
    }

    private fun prepare(url: String): Map<String, Any?> {
        stop()
        val created = MediaPlayer()
        player = created
        created.setAudioAttributes(AUDIO_ATTRIBUTES)
        created.setOnPreparedListener { emit() }
        created.setOnCompletionListener { emit() }
        created.setOnErrorListener { _, _, _ -> emit(); true }
        try {
            created.setDataSource(url)
            created.prepareAsync()
        } catch (error: Exception) {
            Log.w(TAG, "prepare failed", error)
        }
        return snapshot()
    }

    private fun play(): Map<String, Any?> {
        val mp = player
        if (mp != null) {
            try {
                mp.start()
            } catch (error: IllegalStateException) {
                Log.w(TAG, "start failed", error)
            }
        }
        emit()
        return snapshot()
    }

    private fun pause(): Map<String, Any?> {
        val mp = player
        if (mp != null && mp.isPlaying) {
            try {
                mp.pause()
            } catch (error: IllegalStateException) {
                Log.w(TAG, "pause failed", error)
            }
        }
        emit()
        return snapshot()
    }

    private fun seekTo(positionMs: Double): Map<String, Any?> {
        val mp = player
        if (mp != null) {
            try {
                mp.seekTo(positionMs.toInt())
            } catch (error: IllegalStateException) {
                Log.w(TAG, "seek failed", error)
            }
        }
        return snapshot()
    }

    private fun stop(): Map<String, Any?> {
        player?.release()
        player = null
        releaseEffects()
        return snapshot()
    }

    private fun dispose(): Map<String, Any?> = stop()

    private fun emit() {
        methodChannel.invokeMethod("state", snapshot())
    }

    private fun snapshot(): Map<String, Any?> {
        val mp = player
        return mapOf(
            "playing" to (mp?.isPlaying == true),
            "positionMs" to (mp?.currentPosition ?: 0),
            "durationMs" to (mp?.duration ?: 0),
            "error" to "",
        )
    }

    private fun audioSessionId(): Int? = try {
        player?.audioSessionId
    } catch (_: IllegalStateException) {
        null
    }

    private fun apply(arguments: Any?) {
        val map = arguments as? Map<*, *> ?: return
        val sessionId = (map["audioSessionId"] as? Number)?.toInt()
        if (sessionId == null) return
        if (attachedSessionId != sessionId) {
            releaseEffects()
            attachedSessionId = sessionId
        }
        val payload = map as? Map<String, Any?> ?: return
        applyEqualizer(sessionId, payload)
        applyDynamics(sessionId, payload)
        applyFx(sessionId, payload)
        applyBooster(sessionId, payload)
    }

    private fun applyEqualizer(sessionId: Int, payload: Map<String, Any?>) {
        val enabled = payload["enabled"] == true
        val eqMap = payload["eq"] as? Map<*, *> ?: return
        val eqEnabled = enabled && eqMap["enabled"] == true
        val gains = (payload["graphicEq"] as? List<*>)?.mapNotNull { (it as? Number)?.toDouble() } ?: emptyList()
        if (!eqEnabled || gains.isEmpty()) {
            equalizer?.enabled = false
            return
        }
        val effect = equalizer ?: createEqualizer(sessionId)?.also { equalizer = it } ?: return
        try {
            effect.enabled = true
            val bandCount = effect.numberOfBands.toInt()
            val range = effect.bandLevelRange
            val min = range[0] / 100.0
            val max = range[1] / 100.0
            for (band in 0 until bandCount) {
                val start = band * gains.size / bandCount
                val end = ((band + 1) * gains.size / bandCount).coerceAtLeast(start + 1)
                val gain = gains.subList(start.coerceAtMost(gains.size), end.coerceAtMost(gains.size)).average()
                val level = gain.coerceIn(min, max)
                effect.setBandLevel(band.toShort(), (level * 100).toInt().toShort())
            }
        } catch (error: Exception) {
            Log.w(TAG, "equalizer unavailable", error)
            equalizer?.release()
            equalizer = null
        }
    }

    private fun applyDynamics(sessionId: Int, payload: Map<String, Any?>) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.P) return
        val compressor = payload["compressor"] as? Map<*, *> ?: return
        val limiter = payload["limiter"] as? Map<*, *> ?: return
        val needed = compressor["enabled"] == true || limiter["enabled"] == true
        if (!needed) {
            dynamics?.enabled = false
            return
        }
        val effect = dynamics ?: createDynamics(sessionId)?.also { dynamics = it } ?: return
        try {
            effect.enabled = true
            val threshold = (compressor["thresholdDb"] as? Number)?.toDouble() ?: -24.0
            val ratio = (compressor["ratio"] as? Number)?.toDouble() ?: 4.0
            val attack = (compressor["attackMs"] as? Number)?.toDouble() ?: 20.0
            val release = (compressor["releaseMs"] as? Number)?.toDouble() ?: 180.0
            val makeup = (compressor["makeupGainDb"] as? Number)?.toDouble() ?: 0.0
            val ceiling = (limiter["ceilingDb"] as? Number)?.toDouble() ?: -0.3
            for (channel in 0 until effect.channelCount) {
                val mbc = effect.getMbcByChannelIndex(channel)
                mbc.setEnabled(compressor["enabled"] == true)
                for (bandIndex in 0 until mbc.bandCount) {
                    val band = mbc.getBand(bandIndex)
                    band.setEnabled(compressor["enabled"] == true)
                    band.setThreshold(threshold.toFloat())
                    band.setRatio(ratio.toFloat())
                    band.setAttackTime(attack.toFloat())
                    band.setReleaseTime(release.toFloat())
                    band.setPostGain(makeup.toFloat())
                    mbc.setBand(bandIndex, band)
                }
                effect.setMbcByChannelIndex(channel, mbc)
                val lim = effect.getLimiterByChannelIndex(channel)
                lim.setEnabled(limiter["enabled"] == true)
                lim.setThreshold(ceiling.toFloat())
                effect.setLimiterByChannelIndex(channel, lim)
            }
        } catch (error: Exception) {
            Log.w(TAG, "dynamics unavailable", error)
            dynamics?.release()
            dynamics = null
        }
    }

    private fun applyFx(sessionId: Int, payload: Map<String, Any?>) {
        val fx = payload["fx"] as? Map<*, *> ?: return
        val enabled = payload["enabled"] == true && fx["enabled"] == true
        val mix = (fx["mix"] as? Number)?.toDouble() ?: 0.0
        val width = (fx["width"] as? Number)?.toDouble() ?: 1.0
        if (!enabled || mix <= 0.01 && width <= 1.01) {
            reverb?.enabled = false
            virtualizer?.enabled = false
            return
        }
        if (mix > 0.01) {
            val effect = reverb ?: createReverb(sessionId)?.also { reverb = it } ?: return
            try {
                effect.enabled = true
                effect.setRoomLevel((-9000 + (mix * 7800)).toInt().toShort())
                effect.setDecayTime((250 + ((fx["size"] as? Number)?.toDouble() ?: 0.5) * 5500).toInt())
                effect.setDensity(((fx["size"] as? Number)?.toDouble() ?: 0.5 * 800.0).toInt().toShort())
            } catch (error: Exception) {
                Log.w(TAG, "reverb unavailable", error)
                reverb?.release()
                reverb = null
            }
        }
        if (width > 1.01) {
            val effect = virtualizer ?: createVirtualizer(sessionId)?.also { virtualizer = it } ?: return
            try {
                effect.enabled = true
                effect.setStrength(((width.coerceIn(1.0, 3.0) - 1.0) / 2.0 * 1000).toInt().toShort())
            } catch (error: Exception) {
                Log.w(TAG, "virtualizer unavailable", error)
                virtualizer?.release()
                virtualizer = null
            }
        }
    }

    private fun applyBooster(sessionId: Int, payload: Map<String, Any?>) {
        val gainMb = (payload["extendedVolumeMb"] as? Number)?.toInt() ?: 0
        if (gainMb <= 0) {
            booster?.enabled = false
            return
        }
        val effect = booster ?: createBooster(sessionId)?.also { booster = it } ?: return
        try {
            effect.enabled = true
            effect.setTargetGain(gainMb)
        } catch (error: Exception) {
            Log.w(TAG, "boost unavailable", error)
            booster?.release()
            booster = null
        }
    }

    private fun createEqualizer(sessionId: Int) = runCatching { Equalizer(0, sessionId) }.getOrNull()
    private fun createDynamics(sessionId: Int) = runCatching { DynamicsProcessing(sessionId) }.getOrNull()
    private fun createReverb(sessionId: Int) = runCatching { EnvironmentalReverb(0, sessionId) }.getOrNull()
    private fun createVirtualizer(sessionId: Int) = runCatching { Virtualizer(0, sessionId) }.getOrNull()
    private fun createBooster(sessionId: Int) = runCatching { LoudnessEnhancer(sessionId) }.getOrNull()

    private fun releaseEffects() {
        equalizer?.release(); equalizer = null
        dynamics?.release(); dynamics = null
        reverb?.release(); reverb = null
        virtualizer?.release(); virtualizer = null
        booster?.release(); booster = null
        attachedSessionId = null
    }

    private fun uac2Devices(): List<Map<String, Any?>> {
        val context = contextProvider() ?: return emptyList()
        val manager = context.getSystemService(Context.AUDIO_SERVICE) as? AudioManager ?: return emptyList()
        return manager.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
            .filter { it.type == AudioDeviceInfo.TYPE_USB_DEVICE || it.type == AudioDeviceInfo.TYPE_USB_HEADSET }
            .map { device -> mapOf(
                "id" to device.id.toString(),
                "name" to device.productName?.toString().orEmpty(),
                "manufacturer" to Build.MANUFACTURER,
                "productName" to device.productName?.toString().orEmpty(),
                "serial" to "",
                "vendorId" to Build.BRAND.hashCode(),
                "productId" to device.id,
                "sampleRates" to device.sampleRates.toList(),
                "channels" to (device.channelCounts.maxOrNull() ?: 2),
                "volumeFraction" to null,
                "active" to false,
            ) }
    }

    private fun route(arguments: Any?): Map<String, Any?> {
        val context = contextProvider() ?: return mapOf("error" to "context unavailable")
        val deviceId = (arguments as? Map<*, *>)?.get("deviceId") as? String ?: return mapOf("error" to "deviceId required")
        val manager = context.getSystemService(Context.AUDIO_SERVICE) as? AudioManager ?: return mapOf("error" to "audio manager unavailable")
        val device = manager.getDevices(AudioManager.GET_DEVICES_OUTPUTS).firstOrNull { it.id.toString() == deviceId }
            ?: return mapOf("deviceId" to deviceId, "connected" to false, "error" to "device not found")
        val ok = LiteAudioRouting.setPreferredDevice(device)
        return mapOf(
            "deviceId" to deviceId,
            "connected" to ok,
            "active" to ok,
            "error" to if (ok) "" else "routing unavailable",
        )
    }

    private fun clearRoute(): Map<String, Any?> {
        LiteAudioRouting.clear()
        return mapOf("connected" to false, "active" to false)
    }

    companion object {
        private const val TAG = "LiteAudio"
        private const val CHANNEL = "rhine.music.database/lite_audio"
        private val AUDIO_ATTRIBUTES: AudioAttributes = AudioAttributes.Builder()
            .setUsage(AudioAttributes.USAGE_MEDIA)
            .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
            .build()

        private var current: LiteAudioChannel? = null

        fun install(messenger: BinaryMessenger, contextProvider: () -> Context?) {
            current?.detach()
            current = LiteAudioChannel(messenger, contextProvider).also { it.attach() }
        }

        fun uninstall(messenger: BinaryMessenger) {
            if (current?.messenger === messenger) {
                current?.detach()
                current = null
            }
        }
    }
}
