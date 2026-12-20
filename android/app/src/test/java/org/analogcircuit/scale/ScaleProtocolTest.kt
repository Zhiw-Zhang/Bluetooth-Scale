package org.analogcircuit.scale

import org.analogcircuit.scale.ScaleProtocol.CalibrationOperation
import org.analogcircuit.scale.ScaleProtocol.RangeMode
import org.analogcircuit.scale.ScaleProtocol.WeightUnit
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test

class ScaleProtocolTest {
    @Test
    fun sharedWireExamples() {
        val rows = checkNotNull(javaClass.getResourceAsStream("/v1-vectors.txt")) { "Missing BLE fixtures" }
            .bufferedReader().use { it.readLines() }
            .filter { it.isNotBlank() && !it.startsWith("#") }
        val uuids = mapOf(
            "service" to ScaleProtocol.SERVICE_UUID,
            "weight" to ScaleProtocol.WEIGHT_UUID,
            "calibration-command" to ScaleProtocol.CALIBRATION_COMMAND_UUID,
            "calibration-result" to ScaleProtocol.CALIBRATION_RESULT_UUID,
            "telemetry" to ScaleProtocol.TELEMETRY_UUID,
            "diagnostics" to ScaleProtocol.DIAGNOSTICS_UUID,
        )

        for (row in rows) {
            val fields = row.split(Regex("\\s+"))
            val (kind, name, encoded) = fields
            if (kind == "uuid") {
                assertEquals(name, uuids.getValue(name), encoded)
                continue
            }
            val bytes = encoded.chunked(2).map { it.toInt(16).toByte() }.toByteArray()
            val expected = fields.drop(3).map { it.toIntOrNull() }
            when (kind) {
                "weight" -> {
                    val frame = checkNotNull(ScaleProtocol.decodeWeight(bytes)) { name }
                    assertEquals(name, expected, listOf(frame.status.code, frame.source.code, frame.sampleSequence, frame.grams))
                    if (frame.grams == null) assertNull(name, frame.displayGrams)
                }
                "command" -> {
                    val operation = CalibrationOperation.entries.single { it.code == expected[0] }
                    val actual = ScaleProtocol.encodeCalibrationCommand(operation, expected[1]!!, expected[2]!!)
                    assertArrayEquals(name, bytes, actual)
                }
                "result" -> {
                    val frame = checkNotNull(ScaleProtocol.decodeCalibrationResult(bytes)) { name }
                    assertEquals(name, expected, listOf(
                        frame.operation.code, frame.status.code,
                        if (frame.zeroCaptured) 1 else 0, if (frame.hasCalibration) 1 else 0,
                        frame.requestId, frame.revision,
                    ))
                }
                "telemetry" -> {
                    val frame = checkNotNull(ScaleProtocol.decodeTelemetry(bytes)) { name }
                    val flags = (if (frame.tared) 1 else 0) or
                        (if (frame.lowBattery) 2 else 0) or
                        (if (frame.usbPowered) 4 else 0) or
                        (if (frame.stable) 8 else 0)
                    assertEquals(name, expected, listOf(
                        frame.batteryPercent, frame.batteryMillivolts, frame.rangeMode.code,
                        frame.activeStepGrams, flags, frame.calibrationPointCount,
                    ))
                }
                "diagnostics" -> {
                    val frame = checkNotNull(ScaleProtocol.decodeDiagnostics(bytes)) { name }
                    val flags = (if (frame.zeroTrackingEnabled) 1 else 0) or (if (frame.rawValid) 2 else 0)
                    assertEquals(name, expected, listOf(
                        flags, frame.noisePeakToPeakCodes, frame.rawCode,
                        frame.zeroTrackMilligrams, frame.recipeState.code,
                    ))
                }
                "reject-weight" -> assertNull(name, ScaleProtocol.decodeWeight(bytes))
                "reject-result" -> assertNull(name, ScaleProtocol.decodeCalibrationResult(bytes))
                "reject-telemetry" -> assertNull(name, ScaleProtocol.decodeTelemetry(bytes))
                "reject-diagnostics" -> assertNull(name, ScaleProtocol.decodeDiagnostics(bytes))
                "reject-command" -> Unit
                else -> error("Unknown vector kind: $kind")
            }
        }
    }

    @Test
    fun rejectsInvalidCommandArguments() {
        assertThrows(IllegalArgumentException::class.java) {
            ScaleProtocol.encodeCalibrationCommand(CalibrationOperation.CAPTURE_REFERENCE, 1, 0)
        }
        assertThrows(IllegalArgumentException::class.java) {
            ScaleProtocol.encodeCalibrationCommand(CalibrationOperation.CAPTURE_REFERENCE, 1, 10_001)
        }
        assertThrows(IllegalArgumentException::class.java) {
            ScaleProtocol.encodeCalibrationCommand(CalibrationOperation.CAPTURE_ZERO, 0)
        }
        assertThrows(IllegalArgumentException::class.java) {
            ScaleProtocol.encodeCalibrationCommand(CalibrationOperation.TARE, 1, 2)
        }
        assertThrows(IllegalArgumentException::class.java) {
            ScaleProtocol.encodeCalibrationCommand(CalibrationOperation.SET_RANGE_MODE, 1, 3)
        }
        assertThrows(IllegalArgumentException::class.java) {
            ScaleProtocol.encodeCalibrationCommand(CalibrationOperation.ADD_CALIBRATION_POINT, 1, 0)
        }
        assertThrows(IllegalArgumentException::class.java) {
            ScaleProtocol.encodeCalibrationCommand(CalibrationOperation.SET_RECIPE_TARGET, 1, 10_001)
        }
    }

    @Test
    fun roundsDisplayToFiveGramsOrOneGramAndFormatsKg() {
        val cases = mapOf(
            0 to 0, 2 to 0, 3 to 5, 503 to 505, -2 to 0, -3 to -5, -503 to -505,
            10000 to 10000, -10000 to -10000,
        )
        for ((grams, expected5g) in cases) {
            val packet = byteArrayOf(1, 0, 1, 0, 0, 0, grams.toByte(), (grams shr 8).toByte())
            val frame = checkNotNull(ScaleProtocol.decodeWeight(packet))
            assertEquals(grams, frame.grams)
            assertEquals(expected5g, frame.displayGrams)
            assertEquals(grams, frame.displayGramsFor(1))
        }
        assertEquals("0.503", ScaleProtocol.formatWeightValue(503, WeightUnit.KILOGRAM))
        assertEquals("503", ScaleProtocol.formatWeightValue(503, WeightUnit.GRAM))
        assertEquals("—", ScaleProtocol.formatWeightValue(null, WeightUnit.KILOGRAM))
    }

    @Test
    fun autoMultiIntervalGearHysteresis() {
        assertEquals(1, ScaleProtocol.effectiveStepGrams(2500, RangeMode.AUTO_MULTI_INTERVAL, 1))
        assertEquals(1, ScaleProtocol.effectiveStepGrams(3049, RangeMode.AUTO_MULTI_INTERVAL, 1))
        assertEquals(5, ScaleProtocol.effectiveStepGrams(3050, RangeMode.AUTO_MULTI_INTERVAL, 1))
        assertEquals(5, ScaleProtocol.effectiveStepGrams(2951, RangeMode.AUTO_MULTI_INTERVAL, 5))
        assertEquals(1, ScaleProtocol.effectiveStepGrams(2950, RangeMode.AUTO_MULTI_INTERVAL, 5))
        assertEquals(1, ScaleProtocol.effectiveStepGrams(9000, RangeMode.PRECISION_1G, 5))
        assertEquals(5, ScaleProtocol.effectiveStepGrams(100, RangeMode.STANDARD_5G, 1))
    }

    @Test
    fun formatsHistoryCsvCleanly() {
        val csv = ScaleHistoryCsv.format(listOf(
            WeightRecord(1, 1700000000000L, 1235, 1, RangeMode.PRECISION_1G, WeightUnit.KILOGRAM)
        ))
        assertTrue(csv.startsWith("id,timestamp,weight_g,display_value,unit,step_g,range_mode\n"))
        assertTrue(csv.contains(",1235,1.235,kg,1,PRECISION_1G\n"))
    }

    @Test
    fun recipeSessionAndWeightWindowStatsBehaveCorrectly() {
        val recipe = ScaleRecipeSession()
        val first = checkNotNull(recipe.start())
        assertEquals(200, first.targetGrams)
        assertEquals(ScaleProtocol.RecipeAlertState.BELOW, checkNotNull(recipe.evaluate(100, 1)).state)
        assertEquals(ScaleProtocol.RecipeAlertState.APPROACHING, checkNotNull(recipe.evaluate(185, 1)).state)
        assertEquals(ScaleProtocol.RecipeAlertState.REACHED, checkNotNull(recipe.evaluate(200, 1)).state)
        assertEquals(ScaleProtocol.RecipeAlertState.OVER_TARGET, checkNotNull(recipe.evaluate(205, 1)).state)
        val second = checkNotNull(recipe.nextStep())
        assertEquals(50, second.targetGrams)
        val third = checkNotNull(recipe.nextStep())
        assertEquals(150, third.targetGrams)
        assertNull(recipe.nextStep())

        val stats = WeightWindowStats(capacity = 4)
        stats.add(100)
        stats.add(102)
        stats.add(99)
        stats.add(101)
        stats.add(104)  // evicts 100
        val snap = checkNotNull(stats.snapshot())
        assertEquals(4, snap.count)
        assertEquals(99, snap.minGrams)
        assertEquals(104, snap.maxGrams)
        assertEquals(5, snap.peakToPeakGrams)
        assertEquals(101.5, snap.avgGrams, 0.01)
    }
}
