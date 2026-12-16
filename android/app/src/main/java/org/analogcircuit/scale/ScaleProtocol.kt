package org.analogcircuit.scale

internal object ScaleProtocol {
    const val SERVICE_UUID = "76bdb85c-afd6-4aa4-bd08-1acf3b121c96"
    const val WEIGHT_UUID = "76bdb85d-afd6-4aa4-bd08-1acf3b121c96"
    const val CALIBRATION_COMMAND_UUID = "76bdb85e-afd6-4aa4-bd08-1acf3b121c96"
    const val CALIBRATION_RESULT_UUID = "76bdb85f-afd6-4aa4-bd08-1acf3b121c96"

    const val VERSION = 1
    private const val GRAM_UNIT = 1
    private const val MAX_GRAMS = 10_000
    private const val WEIGHT_SIZE = 8
    private const val RESULT_SIZE = 8

    enum class WeightStatus(val code: Int) {
        VALID(0), NEEDS_CALIBRATION(1), UNAVAILABLE(2), OVER_RANGE(3)
    }

    enum class SampleSource(val code: Int) {
        ADC(0), SIMULATION(1)
    }

    enum class CalibrationOperation(val code: Int) {
        NONE(0), CAPTURE_ZERO(1), CAPTURE_REFERENCE(2), CANCEL(3)
    }

    enum class CalibrationStatus(val code: Int) {
        IDLE(0), SAMPLING(1), SUCCEEDED(2), UNSTABLE(3), UNAVAILABLE(4),
        ZERO_REQUIRED(5), SPAN_TOO_SMALL(6), STORAGE_ERROR(7), BUSY(8), CANCELED(9)
    }

    data class WeightFrame(
        val status: WeightStatus,
        val source: SampleSource,
        val sampleSequence: Int,
        val grams: Int?,
    ) {
        val displayGrams: Int?
            get() {
                val weight = grams ?: return null
                val adjustment = if (weight < 0) -2 else 2
                return (weight + adjustment) / 5 * 5
            }
    }

    data class CalibrationResult(
        val operation: CalibrationOperation,
        val status: CalibrationStatus,
        val zeroCaptured: Boolean,
        val hasCalibration: Boolean,
        val requestId: Int,
        val revision: Int,
    )

    fun decodeWeight(bytes: ByteArray): WeightFrame? {
        if (bytes.size != WEIGHT_SIZE || bytes.u8(0) != VERSION || bytes.u8(2) != GRAM_UNIT) {
            return null
        }
        val status = WeightStatus.entries.firstOrNull { it.code == bytes.u8(1) } ?: return null
        val source = SampleSource.entries.firstOrNull { it.code == bytes.u8(3) } ?: return null
        val grams = bytes.u16(6).toShort().toInt()
        if (status == WeightStatus.VALID && grams !in -MAX_GRAMS..MAX_GRAMS) return null
        if (status != WeightStatus.VALID && grams != 0) return null

        return WeightFrame(status, source, bytes.u16(4), grams.takeIf { status == WeightStatus.VALID })
    }

    fun encodeCalibrationCommand(
        operation: CalibrationOperation,
        requestId: Int,
        referenceGrams: Int = 0,
    ): ByteArray {
        require(operation != CalibrationOperation.NONE && requestId in 1..0xffff)
        require(if (operation == CalibrationOperation.CAPTURE_REFERENCE) {
            referenceGrams in 1..MAX_GRAMS
        } else {
            referenceGrams == 0
        })
        return byteArrayOf(
            VERSION.toByte(), operation.code.toByte(), requestId.toByte(), (requestId shr 8).toByte(),
            referenceGrams.toByte(), (referenceGrams shr 8).toByte(),
        )
    }

    fun decodeCalibrationResult(bytes: ByteArray): CalibrationResult? {
        if (bytes.size != RESULT_SIZE || bytes.u8(0) != VERSION) return null
        val operation = CalibrationOperation.entries.firstOrNull { it.code == bytes.u8(1) } ?: return null
        val status = CalibrationStatus.entries.firstOrNull { it.code == bytes.u8(2) } ?: return null
        val flags = bytes.u8(3)
        val requestId = bytes.u16(4)
        val snapshot = operation == CalibrationOperation.NONE
        if (flags > 3 || snapshot != (requestId == 0) || snapshot != (status == CalibrationStatus.IDLE)) {
            return null
        }

        return CalibrationResult(operation, status, flags and 1 != 0, flags and 2 != 0, requestId, bytes.u16(6))
    }

    private fun ByteArray.u8(offset: Int): Int = this[offset].toInt() and 0xff

    private fun ByteArray.u16(offset: Int): Int = u8(offset) or (u8(offset + 1) shl 8)
}
