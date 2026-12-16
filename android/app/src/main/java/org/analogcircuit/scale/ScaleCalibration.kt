package org.analogcircuit.scale

import org.analogcircuit.scale.ScaleProtocol.CalibrationOperation
import org.analogcircuit.scale.ScaleProtocol.CalibrationResult
import org.analogcircuit.scale.ScaleProtocol.CalibrationStatus

internal data class CalibrationRequest(
    val operation: CalibrationOperation,
    val id: Int,
    val referenceGrams: Int,
) {
    fun encode(): ByteArray = ScaleProtocol.encodeCalibrationCommand(operation, id, referenceGrams)
}

internal class ScaleCalibration {
    var pending: CalibrationRequest? = null
        private set
    var zeroCaptured = false
        private set
    var hasCalibration = false
        private set
    var revision = 0
        private set
    var result: CalibrationResult? = null
        private set
    var interrupted = false
        private set
    private var requestId = 0

    fun begin(operation: CalibrationOperation, grams: Int = 0): CalibrationRequest? {
        if (operation == CalibrationOperation.NONE || (pending != null && operation != CalibrationOperation.CANCEL)) {
            return null
        }
        if (operation == CalibrationOperation.CAPTURE_REFERENCE && (!zeroCaptured || grams !in 1..10_000)) {
            return null
        }
        if (operation != CalibrationOperation.CAPTURE_REFERENCE && grams != 0) return null
        requestId = requestId % 65535 + 1
        clearFeedback()
        return CalibrationRequest(operation, requestId, grams).also { pending = it }
    }

    fun clearFeedback() {
        result = null
        interrupted = false
    }

    fun applySnapshot(snapshot: CalibrationResult): Boolean {
        if (snapshot.operation != CalibrationOperation.NONE || snapshot.status != CalibrationStatus.IDLE) return false
        zeroCaptured = snapshot.zeroCaptured
        hasCalibration = snapshot.hasCalibration
        revision = snapshot.revision
        return true
    }

    fun applyResult(incoming: CalibrationResult): Boolean {
        val request = pending ?: return false
        if (incoming.requestId != request.id || incoming.operation != request.operation) return false
        zeroCaptured = incoming.zeroCaptured
        hasCalibration = incoming.hasCalibration
        revision = incoming.revision
        result = incoming
        if (incoming.status != CalibrationStatus.SAMPLING) pending = null
        return true
    }

    fun linkLost() {
        interrupted = interrupted || zeroCaptured || pending != null
        zeroCaptured = false
        pending = null
        result = null
    }

    fun selectNewDevice() {
        linkLost()
        hasCalibration = false
        revision = 0
        interrupted = false
        requestId = 0
    }
}

internal class ReconnectWindow(startMs: Long) {
    fun remaining(nowMs: Long): Long = (startMs + 10_000 - nowMs).coerceAtLeast(0)

    private val startMs = startMs
}
