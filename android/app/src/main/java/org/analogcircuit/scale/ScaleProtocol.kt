package org.analogcircuit.scale

import java.util.Locale
import kotlin.math.abs

internal object ScaleProtocol {
    const val SERVICE_UUID = "76bdb85c-afd6-4aa4-bd08-1acf3b121c96"
    const val WEIGHT_UUID = "76bdb85d-afd6-4aa4-bd08-1acf3b121c96"
    const val CALIBRATION_COMMAND_UUID = "76bdb85e-afd6-4aa4-bd08-1acf3b121c96"
    const val CALIBRATION_RESULT_UUID = "76bdb85f-afd6-4aa4-bd08-1acf3b121c96"
    const val TELEMETRY_UUID = "76bdb860-afd6-4aa4-bd08-1acf3b121c96"
    const val DIAGNOSTICS_UUID = "76bdb861-afd6-4aa4-bd08-1acf3b121c96"

    const val VERSION = 1
    private const val GRAM_UNIT = 1
    private const val MAX_GRAMS = 10_000
    private const val WEIGHT_SIZE = 8
    private const val RESULT_SIZE = 8
    private const val TELEMETRY_SIZE = 8
    private const val DIAGNOSTICS_SIZE = 12
    const val BATTERY_UNKNOWN = 0xff

    enum class WeightStatus(val code: Int) {
        VALID(0), NEEDS_CALIBRATION(1), UNAVAILABLE(2), OVER_RANGE(3)
    }

    enum class SampleSource(val code: Int) {
        ADC(0), SIMULATION(1)
    }

    enum class RangeMode(val code: Int, val label: String) {
        STANDARD_5G(0, "标准 5g"),
        PRECISION_1G(1, "精密 1g"),
        AUTO_MULTI_INTERVAL(2, "自动换档"),
    }

    enum class WeightUnit(val symbol: String) {
        GRAM("g"), KILOGRAM("kg")
    }

    enum class CalibrationOperation(val code: Int) {
        NONE(0), CAPTURE_ZERO(1), CAPTURE_REFERENCE(2), CANCEL(3),
        TARE(4), SET_RANGE_MODE(5), ADD_CALIBRATION_POINT(6), SET_RECIPE_TARGET(7),
    }

    enum class RecipeAlertState(val code: Int, val label: String) {
        INACTIVE(0, "未启动"),
        BELOW(1, "称量中"),
        APPROACHING(2, "即将达标"),
        REACHED(3, "已达标"),
        OVER_TARGET(4, "超出目标"),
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
            get() = displayGramsFor(5)

        fun displayGramsFor(stepGrams: Int): Int? {
            val weight = grams ?: return null
            if (stepGrams <= 1) return weight
            val half = stepGrams / 2
            val adjustment = if (weight < 0) -half else half
            return (weight + adjustment) / stepGrams * stepGrams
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

    data class TelemetryFrame(
        val batteryPercent: Int,
        val batteryMillivolts: Int,
        val rangeMode: RangeMode,
        val activeStepGrams: Int,
        val tared: Boolean,
        val lowBattery: Boolean,
        val usbPowered: Boolean,
        val stable: Boolean,
        val calibrationPointCount: Int,
    )

    data class DiagnosticsFrame(
        val zeroTrackingEnabled: Boolean,
        val rawValid: Boolean,
        val noisePeakToPeakCodes: Int,
        val rawCode: Int,
        val zeroTrackMilligrams: Int,
        val recipeState: RecipeAlertState,
    )

    fun effectiveStepGrams(grams: Int?, mode: RangeMode, previousStep: Int): Int = when (mode) {
        RangeMode.STANDARD_5G -> 5
        RangeMode.PRECISION_1G -> 1
        RangeMode.AUTO_MULTI_INTERVAL -> {
            val mag = abs(grams ?: return previousStep)
            when {
                previousStep <= 1 && mag >= 3050 -> 5
                previousStep >= 5 && mag <= 2950 -> 1
                else -> previousStep
            }
        }
    }

    fun formatWeightValue(displayGrams: Int?, unit: WeightUnit): String {
        val g = displayGrams ?: return "—"
        return when (unit) {
            WeightUnit.GRAM -> g.toString()
            WeightUnit.KILOGRAM -> String.format(Locale.US, "%.3f", g / 1000.0)
        }
    }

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
        require(when (operation) {
            CalibrationOperation.CAPTURE_REFERENCE, CalibrationOperation.ADD_CALIBRATION_POINT ->
                referenceGrams in 1..MAX_GRAMS
            CalibrationOperation.TARE -> referenceGrams in 0..1
            CalibrationOperation.SET_RANGE_MODE -> referenceGrams in 0..2
            CalibrationOperation.SET_RECIPE_TARGET -> referenceGrams in 0..MAX_GRAMS
            CalibrationOperation.CAPTURE_ZERO, CalibrationOperation.CANCEL -> referenceGrams == 0
            CalibrationOperation.NONE -> false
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

    fun decodeTelemetry(bytes: ByteArray): TelemetryFrame? {
        if (bytes.size != TELEMETRY_SIZE || bytes.u8(0) != VERSION) return null
        val battPct = bytes.u8(1)
        if (battPct > 100 && battPct != BATTERY_UNKNOWN) return null
        val battMv = bytes.u16(2)
        val mode = RangeMode.entries.firstOrNull { it.code == bytes.u8(4) } ?: return null
        val step = bytes.u8(5)
        if (step != 1 && step != 5) return null
        val flags = bytes.u8(6)
        if (flags > 15) return null
        val calPoints = bytes.u8(7)
        if (calPoints > 5) return null
        return TelemetryFrame(
            batteryPercent = battPct,
            batteryMillivolts = battMv,
            rangeMode = mode,
            activeStepGrams = step,
            tared = (flags and 1) != 0,
            lowBattery = (flags and 2) != 0,
            usbPowered = (flags and 4) != 0,
            stable = (flags and 8) != 0,
            calibrationPointCount = calPoints,
        )
    }

    fun decodeDiagnostics(bytes: ByteArray): DiagnosticsFrame? {
        if (bytes.size != DIAGNOSTICS_SIZE || bytes.u8(0) != VERSION) return null
        val flags = bytes.u8(1)
        if (flags > 3) return null
        val noisePP = bytes.u16(2)
        val rawCode = bytes.u8(4) or (bytes.u8(5) shl 8) or (bytes.u8(6) shl 16) or (bytes.u8(7) shl 24)
        val zeroTrackMg = bytes.u16(8).toShort().toInt()
        val recipeState = RecipeAlertState.entries.firstOrNull { it.code == bytes.u8(10) } ?: return null
        if (bytes.u8(11) != 0) return null
        return DiagnosticsFrame(
            zeroTrackingEnabled = (flags and 1) != 0,
            rawValid = (flags and 2) != 0,
            noisePeakToPeakCodes = noisePP,
            rawCode = rawCode,
            zeroTrackMilligrams = zeroTrackMg,
            recipeState = recipeState,
        )
    }

    private fun ByteArray.u8(offset: Int): Int = this[offset].toInt() and 0xff

    private fun ByteArray.u16(offset: Int): Int = u8(offset) or (u8(offset + 1) shl 8)
}
