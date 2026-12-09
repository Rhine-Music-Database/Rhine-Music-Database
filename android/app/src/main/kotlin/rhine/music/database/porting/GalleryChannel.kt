package rhine.music.database.porting

import android.Manifest
import android.app.Activity
import android.content.ContentValues
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import android.provider.MediaStore
import android.util.Log
import io.flutter.plugin.common.BinaryMessenger
import io.flutter.plugin.common.MethodCall
import io.flutter.plugin.common.MethodChannel

/**
 * 相册写入通道：把封面字节落进媒体库的通用标准目录（Pictures/RHINE Music），
 * 系统相册应用立即可见。
 *
 * - API 29+：MediaStore scoped storage（RELATIVE_PATH + IS_PENDING），无需任何权限。
 * - API 28（minSdk）：MediaStore 写共享存储需要 WRITE_EXTERNAL_STORAGE 运行时权限；
 *   首次调用发起请求，结果由宿主 [ModeFlutterActivity.onRequestPermissionsResult]
 *   转发给 [dispatchPermissionResult]，授权后继续落盘。只用框架 API，不引 androidx。
 *
 * 通道名是跨语言契约：Dart 侧 lib/platform/gallery.dart 的 GalleryPort 默认通道
 * 必须与 CHANNEL 逐字相同。
 */
class GalleryChannel private constructor(
    private val appContext: Context,
    private val activity: Activity?,
) : MethodChannel.MethodCallHandler {

    companion object {
        const val CHANNEL = "rhine.music.database/gallery"

        private const val TAG = "RhineGallery"

        /** 通用标准目录：所有相册应用都聚合 Pictures。 */
        private const val RELATIVE_PATH = "Pictures/RHINE Music"

        private const val REQUEST_CODE_WRITE_STORAGE = 4101

        @Volatile
        private var installed: GalleryChannel? = null

        @Volatile
        private var installedMessenger: BinaryMessenger? = null

        /** 装配到当前 engine 的 messenger（Activity 重建时新建对象，与 BasicSettingsChannel 同策略）。 */
        fun install(messenger: BinaryMessenger, context: Context, activity: Activity?) {
            val channel = GalleryChannel(context.applicationContext, activity)
            MethodChannel(messenger, CHANNEL).setMethodCallHandler(channel)
            installed = channel
            installedMessenger = messenger
        }

        /** 归属校验后摘 handler：旧宿主的 onDestroy 不能拆掉新宿主刚装上的通道。 */
        fun uninstall(messenger: BinaryMessenger?) {
            if (installed == null || installedMessenger !== messenger || messenger == null) {
                return
            }
            MethodChannel(messenger, CHANNEL).setMethodCallHandler(null)
            installed = null
            installedMessenger = null
        }

        /** 宿主 onRequestPermissionsResult 转发入口：只认本通道的请求码。 */
        fun dispatchPermissionResult(requestCode: Int, grantResults: IntArray) {
            if (requestCode != REQUEST_CODE_WRITE_STORAGE) {
                return
            }
            installed?.onPermissionResult(
                grantResults.isNotEmpty() &&
                    grantResults[0] == PackageManager.PERMISSION_GRANTED,
            )
        }
    }

    /** API 28：等待运行时授权结果期间挂起的调用（同一时刻至多一个请求窗口）。 */
    private var pendingSave: PendingSave? = null

    private class PendingSave(
        val bytes: ByteArray,
        val name: String,
        val mime: String,
        val result: MethodChannel.Result,
    )

    override fun onMethodCall(call: MethodCall, result: MethodChannel.Result) {
        try {
            if (call.method != "save") {
                result.notImplemented()
                return
            }
            val bytes = call.argument<ByteArray>("bytes")
            val name = call.argument<String>("name")
            val mime = call.argument<String>("mime")
            if (bytes == null || bytes.isEmpty() || name.isNullOrEmpty() || mime.isNullOrEmpty()) {
                result.error("bad_args", "save 需要 bytes/name/mime", null)
                return
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                result.success(insert(bytes, sanitize(name), mime))
                return
            }
            // API 28：先查权限；缺失就请求并挂起，结果回 onPermissionResult 续办。
            val act = activity
            if (act == null) {
                result.error("no_activity", "相册写入需要 Activity 上下文", null)
                return
            }
            if (
                act.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) ==
                PackageManager.PERMISSION_GRANTED
            ) {
                result.success(insertLegacy(bytes, sanitize(name), mime))
                return
            }
            pendingSave = PendingSave(bytes, sanitize(name), mime, result)
            act.requestPermissions(
                arrayOf(Manifest.permission.WRITE_EXTERNAL_STORAGE),
                REQUEST_CODE_WRITE_STORAGE,
            )
        } catch (error: Throwable) {
            Log.w(TAG, "save failed", error)
            pendingSave = null
            result.error("gallery_failed", error.toString(), null)
        }
    }

    /** 授权结果续办：授予则落盘，拒绝则让 Dart 侧收到失败。 */
    private fun onPermissionResult(granted: Boolean) {
        val save = pendingSave
        pendingSave = null
        if (save == null) {
            return
        }
        if (!granted) {
            save.result.error("permission", "WRITE_EXTERNAL_STORAGE 被拒绝", null)
            return
        }
        try {
            save.result.success(insertLegacy(save.bytes, save.name, save.mime))
        } catch (error: Throwable) {
            Log.w(TAG, "save failed", error)
            save.result.error("gallery_failed", error.toString(), null)
        }
    }

    /** 文件名只留安全字符：Dart 侧已清理一次，这里兜底（系统边界不信任入参）。 */
    private fun sanitize(name: String): String =
        name.replace(Regex("[\\\\/:*?\"<>|]"), "_").trim().ifEmpty { "cover" }

    private fun extension(mime: String): String = when (mime) {
        "image/jpeg" -> "jpg"
        "image/png" -> "png"
        "image/webp" -> "webp"
        "image/gif" -> "gif"
        else -> "img"
    }

    /** API 29+：scoped storage 落盘，Pictures/RHINE Music 下，无需权限。 */
    private fun insert(bytes: ByteArray, name: String, mime: String): String {
        val resolver = appContext.contentResolver
        val displayName = "$name.${extension(mime)}"
        val values = ContentValues().apply {
            put(MediaStore.MediaColumns.DISPLAY_NAME, displayName)
            put(MediaStore.MediaColumns.MIME_TYPE, mime)
            put(MediaStore.MediaColumns.RELATIVE_PATH, RELATIVE_PATH)
            put(MediaStore.MediaColumns.IS_PENDING, 1)
        }
        val collection = MediaStore.Images.Media.getContentUri(
            MediaStore.VOLUME_EXTERNAL_PRIMARY,
        )
        val uri = resolver.insert(collection, values)
            ?: throw IllegalStateException("MediaStore insert 返回 null")
        resolver.openOutputStream(uri)?.use { stream -> stream.write(bytes) }
            ?: throw IllegalStateException("openOutputStream 返回 null")
        values.clear()
        values.put(MediaStore.MediaColumns.IS_PENDING, 0)
        resolver.update(uri, values, null, null)
        return uri.toString()
    }

    /** API 28：传统 MediaStore 插入（已持有 WRITE_EXTERNAL_STORAGE）。 */
    @Suppress("DEPRECATION")
    private fun insertLegacy(bytes: ByteArray, name: String, mime: String): String {
        val resolver = appContext.contentResolver
        val values = ContentValues().apply {
            put(MediaStore.Images.Media.DISPLAY_NAME, "$name.${extension(mime)}")
            put(MediaStore.Images.Media.MIME_TYPE, mime)
        }
        val uri = resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values)
            ?: throw IllegalStateException("MediaStore insert 返回 null")
        resolver.openOutputStream(uri)?.use { stream -> stream.write(bytes) }
            ?: throw IllegalStateException("openOutputStream 返回 null")
        return uri.toString()
    }
}
