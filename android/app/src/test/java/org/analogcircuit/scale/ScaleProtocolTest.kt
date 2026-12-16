package org.analogcircuit.scale

import org.analogcircuit.scale.ScaleProtocol.CalibrationOperation
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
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
                "reject-weight" -> assertNull(name, ScaleProtocol.decodeWeight(bytes))
                "reject-result" -> assertNull(name, ScaleProtocol.decodeCalibrationResult(bytes))
                "reject-command" -> Unit // The firmware receives these malformed commands.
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
    }

    @Test
    fun roundsDisplayToTheNearestFiveGrams() {
        val cases = mapOf(
            0 to 0, 2 to 0, 3 to 5, 503 to 505, -2 to 0, -3 to -5, -503 to -505,
            10000 to 10000, -10000 to -10000,
        )
        for ((grams, expected) in cases) {
            val packet = byteArrayOf(1, 0, 1, 0, 0, 0, grams.toByte(), (grams shr 8).toByte())
            val frame = checkNotNull(ScaleProtocol.decodeWeight(packet))
            assertEquals(grams, frame.grams)
            assertEquals(expected, frame.displayGrams)
        }
    }
}
