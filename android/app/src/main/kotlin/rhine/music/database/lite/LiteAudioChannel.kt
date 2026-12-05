package rhine.music.database.lite

import android.app.Activity
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbManager
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.media.audiofx.DynamicsProcessing
import android.media.audiofx.EnvironmentalReverb
import android.media.audiofx.Equalizer
import android.media.audiofx.LoudnessEnhancer
import android.media.audiofx.Virtualizer
import android.net.Uri
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.provider.OpenableColumns
import io.flutter.plugin.common.BinaryMessenger
import io.flutter.plugin.common.MethodCall
import io.flutter.plugin.common.MethodChannel
import com.mossapps.flick.FlickEngine
import rhine.music.database.basic.BasicAudioChannel
import java.io.File
import kotlin.math.absoluteValue

class LiteAudioChannel(
    private val messenger: BinaryMessenger,
    private val contextProvider: () -> Context?,
) {

    private val methodChannel = MethodChannel(messenger, CHANNEL)
    private val uac2 = FlickUac2Backend(messenger, contextProvider)

    private var equalizer: Equalizer? = null
    private var dynamics: DynamicsProcessing? = null
    private var reverb: EnvironmentalReverb? = null
    private var virtualizer: Virtualizer? = null
    private var booster: LoudnessEnhancer? = null
    private var attachedSessionId: Int? = null
    private var lastRoutedDeviceId: String? = null
    private var uac2Settings: Map<String, Any?> = emptyMap()
    private var permissionReceiver: BroadcastReceiver? = null
    private var pendingPermissionResult: MethodChannel.Result? = null
    private var pendingPermissionTimeout: Runnable? = null
    private var pendingIrResult: MethodChannel.Result? = null
    private val handler = Handler(Looper.getMainLooper())

    fun attach() {
        uac2.attach()
        methodChannel.setMethodCallHandler { call, result ->
            when (call.method) {
                "initializeAndroidContext" -> {
                    val context = contextProvider()
                    val initialized = if (context == null) {
                        false
                    } else {
                        runCatching {
                            System.loadLibrary("rust_lib_flick_player")
                            FlickEngine().initialize(context)
                        }.getOrDefault(false)
                    }
                    if (initialized) uac2.markNativeReady()
                    result.success(
                        initialized,
                    )
                }
                "audioSessionId" -> result.success(audioSessionId())
                "configureEngine" -> {
                    val arguments = call.arguments as? Map<*, *>
                    val engine = arguments?.get("engine") as? String ?: "androidManaged"
                    val deviceId = arguments?.get("deviceId") as? String
                    result.success(
                        BasicAudioChannel.configureLiteOutput(
                            contextProvider(),
                            engine,
                            deviceId,
                        ),
                    )
                }
                "apply" -> {
                    result.success(apply(call.arguments))
                }
                "release" -> {
                    releaseEffects()
                    result.success(null)
                }
                "stageAudioUri" -> stageAudioUri(
                    (call.arguments as? Map<*, *>)?.get("uri") as? String,
                    result,
                )
                "pickIrFile" -> pickIrFile(result)
                "uac2Devices" -> result.success(uac2.listDevices())
                "uac2Permission" -> requestUsbPermission(
                    (call.arguments as? Map<*, *>)?.get("deviceId") as? String,
                    result,
                )
                "uac2Route" -> {
                    val arguments = call.arguments as? Map<*, *>
                    result.success(
                        uac2.route(
                            arguments?.get("deviceId") as? String,
                            arguments?.get("settings") as? Map<String, Any?>,
                        ),
                    )
                }
                "uac2ClearRoute" -> result.success(uac2.clearRoute())
                "uac2Settings" -> {
                    val arguments = call.arguments as? Map<*, *>
                    uac2Settings = arguments
                        ?.entries
                        ?.associate { (key, value) ->
                            key.toString() to value
                        }
                        ?: emptyMap()
                    uac2.updateSettings(uac2Settings)
                    result.success(uac2Settings)
                }
                "uac2Diagnostics" -> result.success(uac2.diagnostics())
                "uac2SetPlaybackActive" -> result.success(
                    uac2.setPlaybackActive(
                        (call.arguments as? Map<*, *>)?.get("active") == true,
                    ),
                )
                "uac2SetExclusiveMode" -> result.success(
                    uac2.setExclusiveMode(
                        (call.arguments as? Map<*, *>)?.get("enabled") == true,
                    ),
                )
                "uac2SetVolume" -> {
                    val arguments = call.arguments as? Map<*, *>
                    result.success(
                        uac2.setVolume(
                            volume = (arguments?.get("volume") as? Number)?.toDouble(),
                            hardwareOnly = arguments?.get("hardwareOnly") == true,
                            sliderCurve = arguments?.get("sliderCurve") == true,
                        ),
                    )
                }
                "uac2GetVolume" -> result.success(
                    uac2.getVolume(
                        (call.arguments as? Map<*, *>)?.get("hardwareOnly") == true,
                    ),
                )
                "uac2SetMuted" -> {
                    val arguments = call.arguments as? Map<*, *>
                    result.success(
                        uac2.setMuted(
                            (arguments?.get("muted") as? Boolean) == true,
                            (arguments?.get("hardwareOnly") as? Boolean) == true,
                        ),
                    )
                }
                "uac2GetMuted" -> result.success(
                    uac2.getMuted(
                        (call.arguments as? Map<*, *>)?.get("hardwareOnly") == true,
                    ),
                )
                else -> result.notImplemented()
            }
        }
    }

    fun detach() {
        methodChannel.setMethodCallHandler(null)
        uac2.detach()
        releaseEffects()
        cleanupPermissionRequest()
        pendingIrResult?.error("DETACHED", "界面已关闭，文件选择已取消", null)
        pendingIrResult = null
    }

    private fun pickIrFile(result: MethodChannel.Result) {
        val activity = contextProvider() as? Activity
        if (activity == null) {
            result.error("NO_ACTIVITY", "Activity unavailable", null)
            return
        }
        if (pendingIrResult != null) {
            result.error("PICKER_BUSY", "Another impulse response picker is open", null)
            return
        }
        pendingIrResult = result
        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "audio/*"
            putExtra(
                Intent.EXTRA_MIME_TYPES,
                arrayOf(
                    "audio/wav",
                    "audio/x-wav",
                    "audio/flac",
                    "audio/x-flac",
                    "audio/aiff",
                    "audio/x-aiff",
                ),
            )
        }
        runCatching { activity.startActivityForResult(intent, REQUEST_PICK_IR) }
            .onFailure { error ->
                pendingIrResult = null
                result.error(
                    "PICKER_FAILED",
                    error.message ?: "Unable to open file picker",
                    null,
                )
            }
    }

    private fun handlePickIrResult(
        resultCode: Int,
        data: Intent?,
    ): Boolean {
        val pending = pendingIrResult ?: return false
        pendingIrResult = null
        if (resultCode != Activity.RESULT_OK) {
            pending.success(null)
            return true
        }
        val uri = data?.data
        if (uri == null) {
            pending.error("NO_URI", "File picker returned no URI", null)
            return true
        }
        val context = contextProvider()
        if (context == null) {
            pending.error("NO_CONTEXT", "Context unavailable", null)
            return true
        }
        Thread {
            val staged = runCatching {
                val displayName = queryDisplayName(context, uri)
                    ?: "impulse-response"
                val root = File(context.cacheDir, "rust-audio/ir").apply { mkdirs() }
                val extension = displayName.substringAfterLast('.', "audio")
                val target = File(root, "ir-${uri.toString().hashCode()}.$extension")
                context.contentResolver.openInputStream(uri)?.use { input ->
                    target.outputStream().use(input::copyTo)
                } ?: error("无法读取所选 IR 文件")
                mapOf("path" to target.absolutePath, "name" to displayName)
            }
            handler.post {
                staged.fold(
                    onSuccess = pending::success,
                    onFailure = { error ->
                        pending.error(
                            "IR_COPY_FAILED",
                            error.message ?: "IR staging failed",
                            null,
                        )
                    },
                )
            }
        }.start()
        return true
    }

    private fun queryDisplayName(context: Context, uri: Uri): String? {
        return runCatching {
            context.contentResolver.query(
                uri,
                arrayOf(OpenableColumns.DISPLAY_NAME),
                null,
                null,
                null,
            )?.use { cursor ->
                if (!cursor.moveToFirst()) return@use null
                val index = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                if (index < 0) null else cursor.getString(index)
            }
        }.getOrNull()
    }
    private fun audioSessionId(): Int? = BasicAudioChannel.currentAudioSessionId()

    private fun stageAudioUri(uri: String?, result: MethodChannel.Result) {
        val context = contextProvider()
        val parsed = uri?.let(Uri::parse)
        if (context == null || parsed == null || parsed.scheme != "content") {
            result.error("INVALID_ARGUMENT", "content:// audio URI is required", null)
            return
        }
        Thread {
            val staged = runCatching {
                val root = File(context.cacheDir, "rust-audio").apply { mkdirs() }
                val target = File(root, "stage-${parsed.toString().hashCode()}.audio")
                context.contentResolver.openInputStream(parsed)?.use { input ->
                    target.outputStream().use(input::copyTo)
                } ?: error("无法读取 content:// 音频")
                target.absolutePath
            }
            handler.post {
                staged.fold(
                    onSuccess = result::success,
                    onFailure = { error ->
                        result.error(
                            "STAGE_FAILED",
                            error.message ?: "音频暂存失败",
                            null,
                        )
                    },
                )
            }
        }.start()
    }

    private fun apply(arguments: Any?): Map<String, Any?> {
        val map = arguments as? Map<*, *> ?: return mapOf(
            "applied" to emptyList<String>(),
            "skipped" to emptyList<String>(),
            "message" to "参数无效",
        )
        val sessionId = (map["audioSessionId"] as? Number)?.toInt()
        if (sessionId == null) {
            return mapOf(
                "applied" to emptyList<String>(),
                "skipped" to emptyList<String>(),
                "message" to "尚未创建音频会话",
            )
        }
        if (attachedSessionId != sessionId) {
            releaseEffects()
            attachedSessionId = sessionId
        }
        val payload = map as? Map<String, Any?> ?: return mapOf(
            "sessionId" to sessionId,
            "applied" to emptyList<String>(),
            "skipped" to emptyList<String>(),
            "message" to "参数格式无效",
        )
        val applied = mutableListOf<String>()
        val skipped = mutableListOf<String>()
        applyEqualizer(sessionId, payload, applied, skipped)
        applyDynamics(sessionId, payload, applied, skipped)
        applyFx(sessionId, payload, applied, skipped)
        applyBooster(sessionId, payload, applied, skipped)
        if ((payload["convolver"] as? Map<*, *>)?.get("enabled") == true) {
            skipped += "卷积脉冲响应需要原生 DSP，当前系统效果链未启用"
        }
        return mapOf(
            "sessionId" to sessionId,
            "applied" to applied,
            "skipped" to skipped,
            "message" to "",
        )
    }

    private fun applyEqualizer(
        sessionId: Int,
        payload: Map<String, Any?>,
        applied: MutableList<String>,
        skipped: MutableList<String>,
    ) {
        val enabled = payload["enabled"] == true
        val eqMap = payload["eq"] as? Map<*, *> ?: return
        val eqEnabled = enabled && eqMap["enabled"] == true
        val gains = (payload["graphicEq"] as? List<*>)?.mapNotNull { (it as? Number)?.toDouble() } ?: emptyList()
        if (!eqEnabled || gains.isEmpty()) {
            equalizer?.enabled = false
            return
        }
        val effect = equalizer ?: createEqualizer(sessionId)?.also { equalizer = it }
            ?: run {
                skipped += "均衡器不受当前音频设备支持"
                return
            }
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
            applied += "图形均衡器"
        } catch (error: Exception) {
            Log.w(TAG, "equalizer unavailable", error)
            equalizer?.release()
            equalizer = null
            skipped += "均衡器应用失败"
        }
    }

    private fun applyDynamics(
        sessionId: Int,
        payload: Map<String, Any?>,
        applied: MutableList<String>,
        skipped: MutableList<String>,
    ) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.P) {
            skipped += "动态处理需要 Android 9 或更高版本"
            return
        }
        val compressor = payload["compressor"] as? Map<*, *> ?: return
        val limiter = payload["limiter"] as? Map<*, *> ?: return
        val eq = payload["eq"] as? Map<*, *>
        val preamp = (eq?.get("preampDb") as? Number)?.toDouble() ?: 0.0
        val limiterInput = (limiter["inputGainDb"] as? Number)?.toDouble() ?: 0.0
        val needed =
            compressor["enabled"] == true ||
                limiter["enabled"] == true ||
                preamp.absoluteValue > 0.01 ||
                limiterInput.absoluteValue > 0.01
        if (!needed) {
            dynamics?.enabled = false
            return
        }
        val effect = dynamics ?: createDynamics(sessionId)?.also { dynamics = it }
            ?: run {
                skipped += "压缩器/限制器不受当前音频设备支持"
                return
            }
        try {
            effect.enabled = true
            val threshold = (compressor["thresholdDb"] as? Number)?.toDouble() ?: -18.0
            val ratio = (compressor["ratio"] as? Number)?.toDouble() ?: 3.0
            val attack = (compressor["attackMs"] as? Number)?.toDouble() ?: 12.0
            val release = (compressor["releaseMs"] as? Number)?.toDouble() ?: 140.0
            val makeup = (compressor["makeupGainDb"] as? Number)?.toDouble() ?: 0.0
            val ceiling = (limiter["ceilingDb"] as? Number)?.toDouble() ?: -0.8
            val limiterRelease = (limiter["releaseMs"] as? Number)?.toDouble() ?: 80.0
            effect.setInputGainAllChannelsTo((preamp + limiterInput).toFloat())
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
                lim.setReleaseTime(limiterRelease.toFloat())
                effect.setLimiterByChannelIndex(channel, lim)
            }
            if (preamp.absoluteValue > 0.01) applied += "前置放大"
            if (compressor["enabled"] == true) applied += "压缩器"
            if (limiter["enabled"] == true) applied += "限制器"
        } catch (error: Exception) {
            Log.w(TAG, "dynamics unavailable", error)
            dynamics?.release()
            dynamics = null
            skipped += "压缩器/限制器应用失败"
        }
    }

    private fun applyFx(
        sessionId: Int,
        payload: Map<String, Any?>,
        applied: MutableList<String>,
        skipped: MutableList<String>,
    ) {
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
            val effect = reverb ?: createReverb(sessionId)?.also { reverb = it }
                ?: run {
                    skipped += "空间效果不受当前音频设备支持"
                    return
                }
            try {
                effect.enabled = true
                effect.setRoomLevel((-9000 + (mix * 7800)).toInt().toShort())
                val size = (fx["size"] as? Number)?.toDouble() ?: 0.55
                val damp = (fx["damp"] as? Number)?.toDouble() ?: 0.35
                val feedback = (fx["feedback"] as? Number)?.toDouble() ?: 0.35
                effect.setDecayTime((250 + size * 5500).toInt())
                effect.setDensity((size * 1000.0).toInt().toShort())
                effect.setDecayHFRatio((100 + damp * 900.0).toInt().toShort())
                effect.setDiffusion((mix * 1000.0).toInt().toShort())
                effect.setReflectionsLevel((-9000 + feedback * 9000).toInt().toShort())
                applied += "空间混响"
            } catch (error: Exception) {
                Log.w(TAG, "reverb unavailable", error)
                reverb?.release()
                reverb = null
                skipped += "空间混响应用失败"
            }
        }
        if (width > 1.01) {
            val effect = virtualizer ?: createVirtualizer(sessionId)?.also { virtualizer = it }
                ?: run {
                    skipped += "立体声扩展不受当前音频设备支持"
                    return
                }
            try {
                effect.enabled = true
                effect.setStrength(((width.coerceIn(1.0, 2.0) - 1.0) * 1000).toInt().toShort())
                applied += "立体声扩展"
            } catch (error: Exception) {
                Log.w(TAG, "virtualizer unavailable", error)
                virtualizer?.release()
                virtualizer = null
                skipped += "立体声扩展应用失败"
            }
        }
        if (enabled) {
            skipped += "延迟、反馈、节拍、滤波需要原生 DSP，当前系统效果链仅同步混响与宽度"
        }
    }

    private fun applyBooster(
        sessionId: Int,
        payload: Map<String, Any?>,
        applied: MutableList<String>,
        skipped: MutableList<String>,
    ) {
        val gainMb = (payload["extendedVolumeMb"] as? Number)?.toInt() ?: 0
        if (gainMb <= 0) {
            booster?.enabled = false
            return
        }
        val effect = booster ?: createBooster(sessionId)?.also { booster = it }
            ?: run {
                skipped += "扩展音量不受当前音频设备支持"
                return
            }
        try {
            effect.enabled = true
            effect.setTargetGain(gainMb)
            applied += "扩展音量"
        } catch (error: Exception) {
            Log.w(TAG, "boost unavailable", error)
            booster?.release()
            booster = null
            skipped += "扩展音量应用失败"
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

    private fun requestUsbPermission(
        deviceId: String?,
        result: MethodChannel.Result,
    ) {
        if (deviceId.isNullOrBlank()) {
            result.error("INVALID_ARGUMENT", "deviceId is required", null)
            return
        }
        val context = contextProvider()
        if (context == null) {
            result.success(false)
            return
        }
        val audioManager = context.getSystemService(Context.AUDIO_SERVICE) as? AudioManager
        val usbManager = context.getSystemService(Context.USB_SERVICE) as? UsbManager
        val audio = audioManager
            ?.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
            ?.firstOrNull {
                (it.type == AudioDeviceInfo.TYPE_USB_DEVICE ||
                    it.type == AudioDeviceInfo.TYPE_USB_HEADSET) &&
                    it.id.toString() == deviceId
            }
        val usb = audio?.let { findUsbDevice(usbManager?.deviceList?.values.orEmpty(), it) }
        if (usbManager == null || usb == null) {
            result.success(true)
            return
        }
        if (usbManager.hasPermission(usb)) {
            result.success(true)
            return
        }
        if (pendingPermissionResult != null) {
            result.success(false)
            return
        }
        pendingPermissionResult = result
        val receiver = object : BroadcastReceiver() {
            override fun onReceive(receiverContext: Context?, intent: Intent?) {
                if (intent?.action != ACTION_USB_PERMISSION) return
                val granted = intent.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED, false)
                finishPermissionRequest(granted)
            }
        }
        permissionReceiver = receiver
        val filter = IntentFilter(ACTION_USB_PERMISSION)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            context.registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED)
        } else {
            @Suppress("DEPRECATION")
            context.registerReceiver(receiver, filter)
        }
        val permissionIntent = PendingIntent.getBroadcast(
            context,
            usb.deviceId,
            Intent(ACTION_USB_PERMISSION).setPackage(context.packageName),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
        )
        usbManager.requestPermission(usb, permissionIntent)
        val timeout = Runnable { finishPermissionRequest(false) }
        pendingPermissionTimeout = timeout
        handler.postDelayed(timeout, 10_000L)
    }

    private fun finishPermissionRequest(granted: Boolean) {
        pendingPermissionTimeout?.let(handler::removeCallbacks)
        pendingPermissionTimeout = null
        permissionReceiver?.let { receiver ->
            runCatching { contextProvider()?.unregisterReceiver(receiver) }
        }
        permissionReceiver = null
        val result = pendingPermissionResult
        pendingPermissionResult = null
        result?.success(granted)
    }

    private fun cleanupPermissionRequest() {
        if (pendingPermissionResult != null) finishPermissionRequest(false)
    }

    private fun uac2Devices(): List<Map<String, Any?>> {
        val context = contextProvider() ?: return emptyList()
        val manager = context.getSystemService(Context.AUDIO_SERVICE) as? AudioManager ?: return emptyList()
        val usbManager = context.getSystemService(Context.USB_SERVICE) as? UsbManager
        val usbDevices = usbManager?.deviceList?.values.orEmpty()
        val streamMax = manager.getStreamMaxVolume(AudioManager.STREAM_MUSIC).coerceAtLeast(1)
        val streamVolume = manager.getStreamVolume(AudioManager.STREAM_MUSIC)
        return manager.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
            .filter { it.type == AudioDeviceInfo.TYPE_USB_DEVICE || it.type == AudioDeviceInfo.TYPE_USB_HEADSET }
            .map { device ->
                val usb = findUsbDevice(usbDevices, device)
                val rates = device.sampleRates.toList()
                val depths = device.encodings.map { encoding ->
                    when (encoding) {
                        android.media.AudioFormat.ENCODING_PCM_8BIT -> 8
                        android.media.AudioFormat.ENCODING_PCM_16BIT -> 16
                        android.media.AudioFormat.ENCODING_PCM_24BIT_PACKED -> 24
                        android.media.AudioFormat.ENCODING_PCM_32BIT -> 32
                        else -> 0
                    }
                }.filter { it > 0 }.distinct().sorted()
                val channels = device.channelCounts.maxOrNull()?.toInt() ?: 2
                val effectiveRates = if (rates.isEmpty()) listOf(48000) else rates
                val effectiveDepths = if (depths.isEmpty()) listOf(24) else depths
                val formats = buildList {
                    for (rate in effectiveRates) {
                        for (depth in effectiveDepths) {
                            add(
                                mapOf(
                                    "sampleRate" to rate,
                                    "bitDepth" to depth,
                                    "channels" to channels,
                                    "isDop" to false,
                                    "isNativeDsd" to false,
                                ),
                            )
                        }
                    }
                }
                mapOf(
                    "id" to device.id.toString(),
                    "name" to (usb?.productName ?: device.productName?.toString()).orEmpty(),
                    "manufacturer" to (usb?.manufacturerName ?: Build.MANUFACTURER).orEmpty(),
                    "productName" to (usb?.productName ?: device.productName?.toString()).orEmpty(),
                    "serial" to (usb?.serialNumber ?: "").orEmpty(),
                    "vendorId" to (usb?.vendorId ?: 0),
                    "productId" to (usb?.productId ?: 0),
                    "deviceType" to if (device.type == AudioDeviceInfo.TYPE_USB_HEADSET) "USB Headset" else "USB DAC",
                    "isExternal" to true,
                    "sampleRates" to rates,
                    "bitDepths" to depths,
                    "channels" to channels,
                    "formats" to formats,
                    "volumeFraction" to (streamVolume.toDouble() / streamMax).coerceIn(0.0, 1.0),
                    "volumeMode" to "system",
                    "muted" to manager.isStreamMute(AudioManager.STREAM_MUSIC),
                    "active" to (lastRoutedDeviceId == device.id.toString()),
                )
            }
    }

    private fun findUsbDevice(
        devices: Collection<UsbDevice>,
        audio: AudioDeviceInfo,
    ): UsbDevice? {
        val name = audio.productName?.toString()?.lowercase().orEmpty()
        return devices.firstOrNull {
            val product = it.productName?.lowercase().orEmpty()
            product == name ||
                (!name.isEmpty() && product.contains(name))
        } ?: devices.singleOrNull()
    }

    private fun route(arguments: Any?): Map<String, Any?> {
        val deviceId = (arguments as? Map<*, *>)?.get("deviceId") as? String ?: return mapOf("error" to "deviceId required")
        val settings = (arguments as? Map<*, *>)?.get("settings") as? Map<*, *>
        if (settings != null) {
            uac2Settings = settings.entries.associate { (key, value) ->
                key.toString() to value
            }
        }
        val configured = BasicAudioChannel.configureLiteOutput(
            contextProvider(),
            "usbDac",
            deviceId,
        )
        val active = configured["active"] == true
        if (active) lastRoutedDeviceId = deviceId
        return configured + mapOf(
            "deviceId" to deviceId,
            "connected" to active,
            "active" to active,
            "state" to if (active) "streaming" else "error",
            "routeLabel" to if (active) "系统首选 USB 路由" else "",
            "volumeMode" to "system",
            "hasVolumeControl" to true,
            "volumeControlWritable" to false,
            "directUsbRegistered" to false,
            "usbInterfaceClaimed" to false,
            "externalRoute" to active,
            "compatibilityNotice" to
                "Android 公共 API 只提供系统首选路由；比特完美与原生 DSD 需要额外原生直通后端。",
            "warning" to if (active) "" else (configured["error"] as? String ?: "USB 路由未生效"),
        )
    }

    private fun clearRoute(): Map<String, Any?> {
        lastRoutedDeviceId = null
        val configured = BasicAudioChannel.configureLiteOutput(
            contextProvider(),
            "androidManaged",
            null,
        )
        return configured + mapOf(
            "deviceId" to "",
            "connected" to false,
            "active" to false,
            "state" to "idle",
            "routeLabel" to "系统默认输出",
        )
    }

    companion object {
        private const val TAG = "LiteAudio"
        private const val CHANNEL = "rhine.music.database/lite_audio"
        private const val ACTION_USB_PERMISSION =
            "rhine.music.database.lite.USB_PERMISSION"
        private const val REQUEST_PICK_IR = 4101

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

        fun handleActivityResult(
            activity: Activity,
            requestCode: Int,
            resultCode: Int,
            data: Intent?,
        ): Boolean {
            val channel = current ?: return false
            if (requestCode != REQUEST_PICK_IR) return false
            if (channel.contextProvider() !== activity) return false
            return channel.handlePickIrResult(resultCode, data)
        }
    }
}
