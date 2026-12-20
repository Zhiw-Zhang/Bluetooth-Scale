package org.analogcircuit.scale

import org.analogcircuit.scale.ScaleProtocol.CalibrationOperation.*
import org.analogcircuit.scale.ScaleProtocol.CalibrationResult
import org.analogcircuit.scale.ScaleProtocol.CalibrationStatus
import org.analogcircuit.scale.ScaleProtocol.CalibrationStatus.*
import org.junit.Assert.*
import org.junit.Test

class ScaleCalibrationTest {
    @Test
    fun capturesZeroThenSavesReferenceInGrams() {
        val calibration = ScaleCalibration()
        assertNull(calibration.begin(CAPTURE_REFERENCE, 1000))
        calibration.captureZero()
        assertTrue(calibration.zeroCaptured)
        assertNull(calibration.begin(CAPTURE_REFERENCE, 0))
        assertNull(calibration.begin(CAPTURE_REFERENCE, 10001))

        val reference = requireNotNull(calibration.begin(CAPTURE_REFERENCE, 1000))
        assertArrayEquals(byteArrayOf(1, 2, 2, 0, 0xe8.toByte(), 3), reference.encode())
        assertTrue(calibration.applyResult(reference.reply(SUCCEEDED, saved = true, revision = 1)))
        assertTrue(calibration.hasCalibration)
        assertEquals(1, calibration.revision)
        assertFalse(calibration.zeroCaptured)
        assertNull(calibration.pending)
    }

    @Test
    fun ignoresMismatchedRepliesAndWaitsForSamplingToFinish() {
        val calibration = ScaleCalibration()
        val zero = requireNotNull(calibration.begin(CAPTURE_ZERO))
        val sampling = zero.reply(SAMPLING)
        assertFalse(calibration.applyResult(sampling.copy(requestId = zero.id + 1)))
        assertFalse(calibration.applyResult(sampling.copy(operation = CAPTURE_REFERENCE)))
        assertTrue(calibration.applyResult(sampling))
        assertEquals(zero, calibration.pending)
        assertNull(calibration.begin(CAPTURE_ZERO))
        assertTrue(calibration.applyResult(zero.reply(SUCCEEDED, zero = true)))
        assertFalse(calibration.applyResult(sampling))
    }

    @Test
    fun failedReferenceKeepsCapturedZeroAndPreviousCalibration() {
        val calibration = ScaleCalibration()
        assertTrue(calibration.applySnapshot(CalibrationResult(NONE, IDLE, false, true, 0, 7)))
        calibration.captureZero(saved = true, revision = 7)
        val reference = requireNotNull(calibration.begin(CAPTURE_REFERENCE, 10_000))
        assertTrue(calibration.applyResult(reference.reply(UNAVAILABLE, zero = true, saved = true, revision = 7)))
        assertTrue(calibration.zeroCaptured)
        assertTrue(calibration.hasCalibration)
        assertEquals(7, calibration.revision)
        assertNotNull(calibration.begin(CAPTURE_REFERENCE, 10_000))
    }

    @Test
    fun cancelSupersedesPendingRequestWithoutErasingSavedCalibration() {
        val calibration = ScaleCalibration()
        calibration.captureZero(saved = true, revision = 4)
        val reference = requireNotNull(calibration.begin(CAPTURE_REFERENCE, 500))
        val cancel = requireNotNull(calibration.begin(CANCEL))
        assertFalse(calibration.applyResult(reference.reply(SAMPLING, zero = true, saved = true, revision = 4)))
        assertTrue(calibration.applyResult(cancel.reply(CANCELED, saved = true, revision = 4)))
        assertFalse(calibration.zeroCaptured)
        assertTrue(calibration.hasCalibration)
        assertEquals(4, calibration.revision)
        assertNull(calibration.pending)
    }

    @Test
    fun lostLinkRestartsAtZeroAndUsesSavedSnapshotAfterReconnect() {
        val calibration = ScaleCalibration()
        calibration.captureZero(saved = true, revision = 4)
        val reference = requireNotNull(calibration.begin(CAPTURE_REFERENCE, 2000))
        calibration.linkLost()
        calibration.linkLost()
        assertTrue(calibration.interrupted)
        assertNull(calibration.begin(CAPTURE_REFERENCE, 2000))
        assertFalse(calibration.applyResult(reference.reply(SUCCEEDED, saved = true, revision = 5)))
        assertFalse(calibration.applySnapshot(reference.reply(SUCCEEDED, saved = true, revision = 5)))
        assertTrue(calibration.applySnapshot(CalibrationResult(NONE, IDLE, false, true, 0, 5)))
        assertEquals(5, calibration.revision)
        assertTrue(calibration.interrupted)
        assertNotNull(calibration.begin(CAPTURE_ZERO))
        assertFalse(calibration.interrupted)
    }

    @Test
    fun instantTareRangeModeAndMultiPointAddWorkCleanly() {
        val calibration = ScaleCalibration()
        // Cannot add piecewise calibration point before base calibration exists
        assertNull(calibration.begin(ADD_CALIBRATION_POINT, 2000))
        // Instant commands do not block pending calibration
        val modeReq = requireNotNull(calibration.begin(SET_RANGE_MODE, 1))
        assertNull(calibration.pending)
        assertArrayEquals(byteArrayOf(1, 5, 1, 0, 1, 0), modeReq.encode())
        val tareReq = requireNotNull(calibration.begin(TARE, 0))
        assertNull(calibration.pending)
        assertArrayEquals(byteArrayOf(1, 4, 2, 0, 0, 0), tareReq.encode())
        val recipeReq = requireNotNull(calibration.begin(SET_RECIPE_TARGET, 200))
        assertNull(calibration.pending)
        assertArrayEquals(byteArrayOf(1, 7, 3, 0, 0xc8.toByte(), 0), recipeReq.encode())

        // After base calibration exists, ADD_CALIBRATION_POINT succeeds
        assertTrue(calibration.applySnapshot(CalibrationResult(NONE, IDLE, false, true, 0, 2)))
        val addPt = requireNotNull(calibration.begin(ADD_CALIBRATION_POINT, 3000))
        assertEquals(addPt, calibration.pending)
        assertTrue(calibration.applyResult(addPt.reply(SUCCEEDED, saved = true, revision = 3)))
        assertEquals(3, calibration.revision)
        assertNull(calibration.pending)
    }

    @Test
    fun reconnectAttemptsShareOneTenSecondDeadline() {
        val window = ReconnectWindow(75_000)
        assertEquals(10_000L, window.remaining(75_000))
        assertEquals(6_500L, window.remaining(78_500))
        assertEquals(1L, window.remaining(84_999))
        assertEquals(0L, window.remaining(85_000))
        assertEquals(0L, window.remaining(86_000))
    }

    private fun ScaleCalibration.captureZero(saved: Boolean = false, revision: Int = 0) {
        val request = requireNotNull(begin(CAPTURE_ZERO))
        assertTrue(applyResult(request.reply(SUCCEEDED, zero = true, saved = saved, revision = revision)))
    }

    private fun CalibrationRequest.reply(
        status: CalibrationStatus,
        zero: Boolean = false,
        saved: Boolean = false,
        revision: Int = 0,
    ) = CalibrationResult(operation, status, zero, saved, id, revision)
}
