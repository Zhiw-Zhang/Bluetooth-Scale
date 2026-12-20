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
        if (operation == CalibrationOperation.NONE) return null
        val instantOp = operation == CalibrationOperation.TARE ||
            operation == CalibrationOperation.SET_RANGE_MODE ||
            operation == CalibrationOperation.SET_RECIPE_TARGET
        if (pending != null && operation != CalibrationOperation.CANCEL && !instantOp) {
            return null
        }
        when (operation) {
            CalibrationOperation.CAPTURE_REFERENCE ->
                if (!zeroCaptured || grams !in 1..10_000) return null
            CalibrationOperation.ADD_CALIBRATION_POINT ->
                if (!hasCalibration || grams !in 1..10_000) return null
            CalibrationOperation.TARE ->
                if (grams !in 0..1) return null
            CalibrationOperation.SET_RANGE_MODE ->
                if (grams !in 0..2) return null
            CalibrationOperation.SET_RECIPE_TARGET ->
                if (grams !in 0..10_000) return null
            CalibrationOperation.CAPTURE_ZERO, CalibrationOperation.CANCEL ->
                if (grams != 0) return null
            CalibrationOperation.NONE -> return null
        }
        requestId = requestId % 65535 + 1
        if (!instantOp) {
            clearFeedback()
        }
        val req = CalibrationRequest(operation, requestId, grams)
        if (!instantOp) {
            pending = req
        }
        return req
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
        if (incoming.operation == CalibrationOperation.TARE ||
            incoming.operation == CalibrationOperation.SET_RANGE_MODE ||
            incoming.operation == CalibrationOperation.SET_RECIPE_TARGET
        ) {
            zeroCaptured = incoming.zeroCaptured
            hasCalibration = incoming.hasCalibration
            revision = incoming.revision
            return true
        }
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
