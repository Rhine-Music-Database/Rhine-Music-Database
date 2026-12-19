package rhine.music.database.lite

import android.hardware.usb.UsbManager

internal const val USB_CHANGE_NOTICE_TITLE = "检测到USB变化"
internal const val USB_CHANGE_NOTICE_MESSAGE = "请注意音量，在确认响度安全前请勿佩戴耳机"

internal fun isUsbDeviceStateChange(action: String?): Boolean =
    action == UsbManager.ACTION_USB_DEVICE_ATTACHED ||
        action == UsbManager.ACTION_USB_DEVICE_DETACHED
