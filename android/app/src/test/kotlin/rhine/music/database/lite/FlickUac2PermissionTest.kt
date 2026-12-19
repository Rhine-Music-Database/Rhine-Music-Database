package rhine.music.database.lite

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class FlickUac2PermissionTest {
    @Test
    fun activeAutomaticPermissionRequestCanServeManualSelection() {
        assertTrue(
            uac2CanJoinAutoPermissionRequest(
                requestedDeviceName = "dac-a",
                autoPermissionDeviceName = "dac-a",
                hasActiveTimeout = true,
            ),
        )
    }

    @Test
    fun timedOutAutomaticPermissionRequestRequiresFreshManualRequest() {
        assertFalse(
            uac2CanJoinAutoPermissionRequest(
                requestedDeviceName = "dac-a",
                autoPermissionDeviceName = "dac-a",
                hasActiveTimeout = false,
            ),
        )
    }

    @Test
    fun manualSelectionCannotJoinAnotherDevicesAutomaticRequest() {
        assertFalse(
            uac2CanJoinAutoPermissionRequest(
                requestedDeviceName = "dac-b",
                autoPermissionDeviceName = "dac-a",
                hasActiveTimeout = true,
            ),
        )
        assertTrue(
            uac2AutoPermissionBlocksDifferentDevice(
                requestedDeviceName = "dac-b",
                autoPermissionDeviceName = "dac-a",
                hasActiveTimeout = true,
            ),
        )
    }

    @Test
    fun timedOutAutomaticRequestDoesNotBlockAnotherManualDevice() {
        assertFalse(
            uac2AutoPermissionBlocksDifferentDevice(
                requestedDeviceName = "dac-b",
                autoPermissionDeviceName = "dac-a",
                hasActiveTimeout = false,
            ),
        )
    }

    @Test
    fun failedRouteReportsInterfaceOwnershipWhileReleaseIsPending() {
        assertTrue(
            uac2RouteFailureHoldsInterface(
                hasConnection = true,
                hasPendingReleaseConnection = false,
            ),
        )
        assertTrue(
            uac2RouteFailureHoldsInterface(
                hasConnection = false,
                hasPendingReleaseConnection = true,
            ),
        )
        assertFalse(
            uac2RouteFailureHoldsInterface(
                hasConnection = false,
                hasPendingReleaseConnection = false,
            ),
        )
    }

    @Test
    fun activePermissionRequestStillOwnsItsCallback() {
        assertTrue(
            uac2PermissionCallbackTarget(
                7,
                pendingRequestId = 7,
                expiredRequestIds = emptySet(),
            ),
        )
    }

    @Test
    fun timedOutPermissionRequestAcceptsOneLateAnswer() {
        assertTrue(
            uac2PermissionCallbackTarget(
                7,
                pendingRequestId = null,
                expiredRequestIds = setOf(7),
            ),
        )
    }

    @Test
    fun stalePermissionCallbackIsIgnored() {
        assertFalse(
            uac2PermissionCallbackTarget(
                5,
                pendingRequestId = 7,
                expiredRequestIds = setOf(6),
            ),
        )
        assertFalse(
            uac2PermissionCallbackTarget(
                5,
                pendingRequestId = null,
                expiredRequestIds = emptySet(),
            ),
        )
    }

    @Test
    fun lateCallbackDoesNotNeedToMatchTheNewPendingRequest() {
        assertTrue(
            uac2PermissionCallbackTarget(
                5,
                pendingRequestId = 6,
                expiredRequestIds = setOf(5),
            ),
        )
    }
}
