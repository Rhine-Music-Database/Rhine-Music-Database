package rhine.music.database.lite

import android.hardware.usb.UsbManager
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class UsbChangeNoticeTest {
    @Test
    fun noticeCopyMatchesTheRequiredVolumeWarning() {
        assertEquals("检测到USB变化", USB_CHANGE_NOTICE_TITLE)
        assertEquals(
            "请注意音量，在确认响度安全前请勿佩戴耳机",
            USB_CHANGE_NOTICE_MESSAGE,
        )
    }

    @Test
    fun onlyDeviceAttachAndDetachAreUsbStateChanges() {
        assertTrue(isUsbDeviceStateChange(UsbManager.ACTION_USB_DEVICE_ATTACHED))
        assertTrue(isUsbDeviceStateChange(UsbManager.ACTION_USB_DEVICE_DETACHED))
        assertFalse(isUsbDeviceStateChange(UsbManager.ACTION_USB_ACCESSORY_ATTACHED))
        assertFalse(isUsbDeviceStateChange(null))
    }
}
