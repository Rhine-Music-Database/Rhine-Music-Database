package rhine.music.database

import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.text.SpannableString
import android.text.method.LinkMovementMethod
import android.text.util.Linkify
import android.util.Log
import android.widget.TextView
import java.lang.ref.WeakReference
import java.util.concurrent.Executors
import java.util.concurrent.Future

/** 仅在许可放行之后查询模式。只启动固定的内部组件，不转发外部 Intent 数据。 */
class ModeGateActivity : Activity() {
    private val mainHandler = Handler(Looper.getMainLooper())
    private var probe: Future<*>? = null
    private var dialog: AlertDialog? = null
    private var receivedRegion = false
    private var restoredMode: RhineMode? = null
    private val regionTimeout = Runnable {
        if (!receivedRegion && !isFinishing && !isDestroyed) {
            Log.i(TAG, "Region probe exceeded its budget; allow this launch as other region")
            resolveProbe(GeoIp.REGION_OTHER)
        }
    }

    internal fun fromRestoredBusiness(mode: RhineMode): ModeGateActivity = apply { restoredMode = mode }

    override fun onCreate(savedInstanceState: Bundle?) {
        // 由系统恢复旧业务记录时，可能携带属于旧 Flutter Activity 的状态。
        super.onCreate(if (restoredMode != null) null else savedInstanceState)
        val running = ModeLaunchSession.runningMode()
        if (running != null && restoredMode == null) {
            openExisting(running)
            return
        }
        when (val consent = StartupConsentStore(this).read()) {
            is StartupConsent.Allowed -> afterConsent(consent.region)
            StartupConsent.Probe -> startRegionProbe()
            is StartupConsent.Prompt -> error("Stored consent cannot require a prompt")
        }
    }

    override fun onRestoreInstanceState(savedInstanceState: Bundle) {
        // Android 在 onStart 后仍会传回旧业务记录的 Bundle，不能恢复它的视图层级。
        if (restoredMode == null) super.onRestoreInstanceState(savedInstanceState)
    }

    override fun onPostCreate(savedInstanceState: Bundle?) {
        // 该回调要求调用父类；被替换宿主的状态仍不得传给原生 Gate。
        super.onPostCreate(if (restoredMode != null) null else savedInstanceState)
    }

    private fun startRegionProbe() {
        val application = applicationContext
        val gate = WeakReference(this)
        val handler = mainHandler
        val worker = Executors.newSingleThreadExecutor { runnable ->
            Thread(runnable, "rhine-consent-region").apply { isDaemon = true }
        }
        // DNS 可超出 HttpURLConnection 的超时，因此启动页自己的截止时间设在主线程。
        mainHandler.postDelayed(regionTimeout, GeoIp.TOTAL_TIMEOUT_MS.toLong())
        probe = worker.submit {
            val region = runCatching { GeoIp.resolveRegion(application) }
                .getOrDefault(GeoIp.REGION_OTHER)
            handler.post { gate.get()?.resolveProbe(region) }
        }
        worker.shutdown()
    }

    private fun resolveProbe(region: Int) {
        if (receivedRegion || isFinishing || isDestroyed) return
        receivedRegion = true
        stopProbe()
        when (val consent = StartupConsent.fromProbe(region)) {
            is StartupConsent.Prompt -> showConsent(consent.region)
            is StartupConsent.Allowed -> afterConsent(consent.region)
            StartupConsent.Probe -> error("A region result cannot require a probe")
        }
    }

    private fun stopProbe() {
        mainHandler.removeCallbacks(regionTimeout)
        probe?.cancel(true)
        probe = null
    }

    private fun showConsent(region: Int, saveFailed: Boolean = false) {
        val mainland = region == GeoIp.REGION_CN
        val text = SpannableString(
            (if (mainland) CN_MESSAGE else EU_MESSAGE) + if (saveFailed) {
                if (mainland) "\n\n未能保存许可，请重试。" else "\n\nCould not save consent. Please try again."
            } else "",
        )
        Linkify.addLinks(text, Linkify.WEB_URLS)
        showDialog(
            AlertDialog.Builder(this)
                .setTitle(if (mainland) "隐私与数据传输许可" else "Data Transfer Consent")
                .setMessage(text)
                .setPositiveButton(if (mainland) "同意" else "Agree") { _, _ ->
                    if (StartupConsentStore(this).grant(region)) {
                        afterConsent(region)
                    } else {
                        showConsent(region, saveFailed = true)
                    }
                }
                .setNegativeButton(if (mainland) "退出" else "Exit") { _, _ -> finishAffinity() },
        )
        dialog?.findViewById<TextView>(android.R.id.message)?.movementMethod =
            LinkMovementMethod.getInstance()
    }

    private fun afterConsent(region: Int) {
        StartupBugly.start(this, region)
        readMode()
    }

    private fun readMode() {
        when (val selected = LiteModeStore(this).read()) {
            ModeSelection.Missing -> showModeChoices()
            ModeSelection.Invalid -> showInvalidMode()
            is ModeSelection.Selected -> openSelected(restoredMode ?: selected.mode)
        }
    }

    private fun showModeChoices(saveFailed: Boolean = false) {
        showDialog(
            AlertDialog.Builder(this)
                .setTitle("选择使用模式")
                .setMessage((if (saveFailed) "未能保存模式，请重试。\n\n" else "") + MODE_MESSAGE)
                .setPositiveButton("行动模式") { _, _ -> saveMode(RhineMode.LITE) }
                .setNegativeButton("完全模式") { _, _ -> saveMode(RhineMode.FULL) }
                .setNeutralButton("退出") { _, _ -> finishAffinity() },
        )
    }

    private fun saveMode(mode: RhineMode) {
        if (LiteModeStore(this).write(mode)) openSelected(mode) else showModeChoices(saveFailed = true)
    }

    private fun showInvalidMode() {
        showDialog(
            AlertDialog.Builder(this)
                .setTitle("无法读取使用模式")
                .setMessage("已保存的模式无效。请重试或退出应用。")
                .setPositiveButton("重试") { _, _ -> readMode() }
                .setNegativeButton("退出") { _, _ -> finishAffinity() },
        )
    }

    private fun showDialog(builder: AlertDialog.Builder) {
        if (isFinishing || isDestroyed) return
        dialog?.dismiss()
        dialog = builder.setCancelable(false).create().also {
            it.setCanceledOnTouchOutside(false)
            it.show()
        }
    }

    private fun openExisting(mode: RhineMode) {
        startActivity(ModeLaunchSession.intent(this, mode).addFlags(
            Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP,
        ))
        finish()
    }

    private fun openSelected(mode: RhineMode) {
        ModeLaunchSession.allow(mode)
        // 旧业务组件被替换成此 Gate 时，CLEAR_TOP 会把 Intent 递回这个替代实例。
        val intent = ModeLaunchSession.intent(this, mode)
        if (restoredMode == null) {
            intent.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP)
        }
        startActivity(intent)
        finish()
    }

    @Deprecated("The consent and first-run dialogs are only dismissed by their explicit choices")
    override fun onBackPressed() = Unit

    override fun onDestroy() {
        stopProbe()
        dialog?.dismiss()
        dialog = null
        super.onDestroy()
    }

    private companion object {
        const val TAG = "RhineConsent"
        const val MODE_MESSAGE = """完全模式
和其他平台接近的界面样式和性能开销；不建议 GPU 性能低于 Snapdragon 8 Gen 5 的设备选择。

行动模式
更多动画和新功能，性能更好，但是没有 3D 功能。"""

        // 与 Qt/android/src/rhine/music/database/ConsentActivity.java 对应，保留完整披露。
        const val CN_MESSAGE = """以下第三方 SDK 会处理必要的信息：

1.Microsoft Clarity
  服务提供：Microsoft
  可能收集：界面点击与浏览路径、设备型号、系统版本、屏幕尺寸、应用版本。
  上述数据可能会传输至中国境外的服务器，使用这些服务即代表授予数据跨境传输许可。

2.Bugly SDK
  服务提供：腾讯
  可能收集：手机型号、品牌、Android 系统版本与 API 等级、厂商系统版本、CPU 架构、是否 Root、磁盘/内存/存储占用、网络类型、应用进程名与 PID。
  收集的数据用于排查质量问题、提升应用运行质量。
  隐私政策：https://privacy.qq.com/document/preview/fc748b3d96224fdb825ea79e132c1a56

仅适用于中国大陆联网使用。无互联网连接时将不会使用这些服务。"""

        const val EU_MESSAGE = """Before you agree, this app does not start its interface and does not transmit any data.

With your consent, Microsoft Clarity (session analytics) collects de-identified
interaction data — taps and navigation, device model, OS version, screen size and
app version — and transfers it to servers outside the European Union.

You may decline; the app will then close and no data will be uploaded.
You can use the app without connect to the internet."""
    }
}
