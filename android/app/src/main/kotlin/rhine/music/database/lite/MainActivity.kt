package rhine.music.database.lite

import rhine.music.database.ModeFlutterActivity
import rhine.music.database.RhineMode

/** 行动模式仅注册非 3D 通道，返回键由 Flutter 与系统按默认顺序处理。 */
class MainActivity : ModeFlutterActivity() {
    override val rhineMode = RhineMode.LITE
    override val installLiteAudio: Boolean = true

    override fun getDartEntrypointFunctionName(): String = "liteMain"
}
