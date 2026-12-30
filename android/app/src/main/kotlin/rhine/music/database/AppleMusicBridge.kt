package rhine.music.database

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.util.Log
import org.json.JSONArray
import org.json.JSONObject

/**
 * Android side of the shared AppleMusic C ABI.
 *
 * Stage B: when Apple's MusicKit for Android SDK (.aar, added through the
 * gitignored vendor/apple-musickit-android directory) is present, the bridge
 * drives it through reflection so the same source compiles with or without the
 * proprietary SDK. Without the SDK every entry point degrades safely.
 */
object AppleMusicBridge {
    private const val TAG = "RhineAppleMusic"
    private const val AUTH_FACTORY = "com.apple.android.sdk.authentication.AuthenticationFactory"
    private const val PLAYER_FACTORY = "com.apple.android.music.playback.controller.MediaPlayerControllerFactory"
    private const val AUTH_REQUEST_CODE = 0x4150

    private var controller: Any? = null
    private var controllerContext: Context? = null
    private var musicUserToken: String? = null
    private var developerToken: String? = null
    private var authorizedState = false
    private var playingState = false
    private var requestedState = false
    private var positionMs = 0L
    private var durationMs = 0L
    private var currentTrackId = ""

    private fun classOrNull(name: String): Class<*>? = try {
        Class.forName(name)
    } catch (_: Throwable) {
        null
    }

    private fun sdkAvailable(): Boolean = classOrNull(AUTH_FACTORY) != null || classOrNull(PLAYER_FACTORY) != null

    /** 发起 Apple Music 授权流程；需要在 Activity 中通过 startActivityForResult 启动。 */
    @JvmStatic
    fun beginAuthorization(activity: Activity, token: String): Boolean {
        val factory = classOrNull(AUTH_FACTORY) ?: return false
        if (token.isBlank()) return false
        developerToken = token
        return try {
            val manager = factory.methods.firstOrNull { it.name == "createAuthenticationManager" }
                ?.invoke(null, activity) ?: return false
            val builder = manager.javaClass.methods.firstOrNull { it.name == "createIntentBuilder" }
                ?.invoke(manager, token) ?: return false
            val intent = builder.javaClass.methods.firstOrNull { it.name == "build" }
                ?.invoke(builder) as? Intent ?: return false
            activity.startActivityForResult(intent, AUTH_REQUEST_CODE)
            true
        } catch (t: Throwable) {
            Log.w(TAG, "beginAuthorization failed", t)
            false
        }
    }

    /** 在 Activity.onActivityResult 中调用，解析 MusicKitAuth 返回的 Music User Token。 */
    @JvmStatic
    fun handleAuthResult(activity: Activity, requestCode: Int, data: Intent?): Boolean {
        if (requestCode != AUTH_REQUEST_CODE) return false
        return consumeAuthIntent(activity, data)
    }

    /** 处理 MusicKitAuth 通过 deep link / onNewIntent 回传的结果。 */
    @JvmStatic
    fun handleAuthIntent(activity: Activity, intent: Intent?): Boolean {
        if (intent == null) return false
        return consumeAuthIntent(activity, intent)
    }

    private fun consumeAuthIntent(activity: Activity, data: Intent?): Boolean {
        val factory = classOrNull(AUTH_FACTORY) ?: return false
        return try {
            val manager = factory.methods.firstOrNull { it.name == "createAuthenticationManager" }
                ?.invoke(null, activity) ?: return false
            val result = manager.javaClass.methods.firstOrNull {
                it.name == "handleTokenResult" && it.parameterTypes.size == 1
            }?.invoke(manager, data) ?: return false
            val isError = result.javaClass.methods.firstOrNull { it.name == "isError" }
                ?.invoke(result) as? Boolean ?: true
            if (isError) {
                authorizedState = false
                musicUserToken = null
                return false
            }
            val token = result.javaClass.methods.firstOrNull { it.name == "getMusicUserToken" }
                ?.invoke(result) as? String
            if (token.isNullOrBlank()) return false
            musicUserToken = token
            authorizedState = true
            nativeNotify()
            true
        } catch (t: Throwable) {
            Log.w(TAG, "handleAuthResult failed", t)
            false
        }
    }

    @JvmStatic
    fun authorized(context: Context): Boolean {
        if (authorizedState) return true
        return sdkAvailable() && musicUserToken != null
    }

    @JvmStatic
    fun state(context: Context): String = JSONObject().apply {
        put("authorized", authorized(context))
        put("requested", requestedState)
        put("playing", playingState)
        put("position", positionMs)
        put("duration", durationMs)
        put("musicKitTrack", currentTrackId)
    }.toString()

    @JvmStatic
    fun request(context: Context, json: String): String {
        if (!sdkAvailable()) return error("Apple Music 尚未接入（缺少 MusicKit for Android SDK）")
        return try {
            val message = JSONObject(json)
            when (val operation = message.optString("operation")) {
                "loginBegin", "account" -> login(context)
                "vip", "subscriptionStatus" -> subscriptionState()
                "playback" -> startPlayback(context, message.optJSONArray("args"))
                else -> error("Android Apple Music 暂不支持操作：$operation")
            }
        } catch (t: Throwable) {
            Log.w(TAG, "request failed", t)
            error(t.message ?: "Apple Music 请求失败")
        }
    }

    @JvmStatic
    fun setQueue(context: Context, tracks: String, mode: String) {
        if (!sdkAvailable()) return
        try {
            val ids = JSONArray(tracks)
            if (ids.length() == 0) return
            currentTrackId = ids.optJSONObject(0)?.optString("id") ?: ""
        } catch (t: Throwable) {
            Log.w(TAG, "setQueue failed", t)
        }
    }

    @JvmStatic
    fun control(context: Context, action: String, value: Double) {
        if (!sdkAvailable()) return
        try {
            val c = controller ?: return
            when (action) {
                "play", "resume", "manual-resume" -> {
                    invokeNoArgs(c, "play")
                    playingState = true
                    requestedState = true
                }
                "pause", "manual-pause" -> {
                    invokeNoArgs(c, "pause")
                    playingState = false
                    requestedState = false
                }
                "stop" -> {
                    invokeNoArgs(c, "stop")
                    playingState = false
                    requestedState = false
                    positionMs = 0
                }
                "seek" -> {
                    invokeSeek(c, value.toLong())
                    positionMs = value.toLong()
                }
                "next" -> invokeNoArgs(c, "skipToNextItem")
                "previous" -> invokeNoArgs(c, "skipToPreviousItem")
            }
            nativeNotify()
        } catch (t: Throwable) {
            Log.w(TAG, "control($action) failed", t)
        }
    }

    @JvmStatic
    fun reset(context: Context) {
        try {
            controller?.let { invokeNoArgs(it, "stop") }
        } catch (_: Throwable) {
        }
        controller = null
        controllerContext = null
        musicUserToken = null
        authorizedState = false
        playingState = false
        requestedState = false
        positionMs = 0
        durationMs = 0
        currentTrackId = ""
    }

    @JvmStatic
    fun observe(context: Context) {
        if (!sdkAvailable()) return
        ensureController(context)
    }

    @JvmStatic
    fun startImport(context: Context, options: String) {
        // 歌单导入由 Qt 侧现有 MusicKit REST 逻辑负责；Android SDK 未提供等价导入接口。
        nativeImportUpdate("""{"phase":"failed","message":"Android Apple Music 歌单导入暂未接入"}""")
    }

    @JvmStatic
    fun cancelImport(context: Context) = Unit

    @JvmStatic
    private external fun nativeNotify()

    @JvmStatic
    private external fun nativeSubscriptionChanged()

    @JvmStatic
    private external fun nativeLibraryChanged()

    @JvmStatic
    private external fun nativeImportUpdate(json: String)

    private fun error(message: String): String =
        JSONObject().put("code", 501).put("message", message).toString()

    private fun login(context: Context): String {
        if (musicUserToken != null) {
            authorizedState = true
            return JSONObject().put("code", 200).put("value", JSONObject().put("uid", "apple")).toString()
        }
        val token = developerToken?.takeIf { it.isNotBlank() }
            ?: BuildConfig.APPLE_MUSIC_DEVELOPER_TOKEN.takeIf { it.isNotBlank() }
        if (token == null) {
            return JSONObject().put("code", 501)
                .put("message", "缺少 Apple Music Developer Token，请在构建时注入").toString()
        }
        val activity = context as? Activity
        if (activity == null) {
            return JSONObject().put("code", 501)
                .put("message", "无法启动 Apple Music 授权界面").toString()
        }
        val started = beginAuthorization(activity, token)
        return if (started) {
            JSONObject().put("code", 200).put("value", JSONObject().put("authorizing", true)).toString()
        } else {
            JSONObject().put("code", 501).put("message", "无法启动 Apple Music 授权流程").toString()
        }
    }

    private fun subscriptionState(): String {
        val canPlay = authorizedState
        return JSONObject().put("code", 200).put(
            "value",
            JSONObject().put("vipLevel", if (canPlay) "vip" else "none").put("canPlay", canPlay),
        ).toString()
    }

    private fun startPlayback(context: Context, args: JSONArray?): String {
        val track = args?.optJSONObject(0) ?: JSONObject()
        currentTrackId = track.optString("id")
        ensureController(context)
        val c = controller ?: return error("无法创建 Apple Music 播放控制器")
        try {
            invokeNoArgs(c, "play")
            playingState = true
            requestedState = true
            return JSONObject().put("code", 200).put(
                "value",
                JSONObject().put("qualityId", "system").put("playing", true),
            ).toString()
        } catch (t: Throwable) {
            Log.w(TAG, "startPlayback failed", t)
            return error(t.message ?: "Apple Music 播放失败")
        }
    }

    private fun ensureController(context: Context) {
        if (controller != null && controllerContext === context) return
        if (developerToken.isNullOrBlank()) {
            developerToken = BuildConfig.APPLE_MUSIC_DEVELOPER_TOKEN.takeIf { it.isNotBlank() }
        }
        val factory = classOrNull(PLAYER_FACTORY) ?: return
        try {
            val created = factory.methods.firstOrNull {
                it.name == "createLocalController" && it.parameterTypes.size == 2
            }?.invoke(null, context.applicationContext, tokenProvider())
            if (created != null) {
                controller = created
                controllerContext = context
            }
        } catch (t: Throwable) {
            Log.w(TAG, "createLocalController failed", t)
        }
    }

    private fun tokenProvider(): Any? {
        val provider = classOrNull("com.apple.android.sdk.authentication.TokenProvider") ?: return null
        return java.lang.reflect.Proxy.newProxyInstance(
            provider.classLoader,
            arrayOf(provider),
        ) { _, method, _ ->
            when (method.name) {
                "getDeveloperToken" -> developerToken
                "getMusicUserToken" -> musicUserToken
                else -> null
            }
        }
    }

    private fun invokeNoArgs(target: Any, name: String) {
        target.javaClass.methods.firstOrNull { it.name == name && it.parameterTypes.isEmpty() }?.invoke(target)
    }

    private fun invokeSeek(target: Any, positionMs: Long) {
        val method = target.javaClass.methods.firstOrNull {
            it.name == "seekToTime" && it.parameterTypes.size == 1
        } ?: return
        val type = method.parameterTypes[0]
        val value: Any = if (type == Long::class.javaPrimitiveType || type == Long::class.javaObjectType) {
            positionMs
        } else {
            positionMs.toDouble()
        }
        method.invoke(target, value)
    }
}
