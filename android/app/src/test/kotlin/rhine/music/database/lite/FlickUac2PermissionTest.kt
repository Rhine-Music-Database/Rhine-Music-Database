package rhine.music.database.lite

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class FlickUac2PermissionTest {
    @Test
    fun activePermissionRequestStillOwnsItsCallback() {
        assertTrue(uac2PermissionCallbackTarget(7, pendingRequestId = 7, expiredRequestId = null))
    }

    @Test
    fun timedOutPermissionRequestAcceptsOneLateAnswer() {
        assertTrue(uac2PermissionCallbackTarget(7, pendingRequestId = null, expiredRequestId = 7))
    }

    @Test
    fun stalePermissionCallbackIsIgnored() {
        assertFalse(uac2PermissionCallbackTarget(5, pendingRequestId = 7, expiredRequestId = 6))
        assertFalse(uac2PermissionCallbackTarget(5, pendingRequestId = null, expiredRequestId = null))
    }
}
