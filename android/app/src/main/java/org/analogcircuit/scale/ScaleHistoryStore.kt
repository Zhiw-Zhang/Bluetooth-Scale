package org.analogcircuit.scale

import android.content.ContentValues
import android.content.Context
import android.database.sqlite.SQLiteDatabase
import android.database.sqlite.SQLiteOpenHelper
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

internal data class WeightRecord(
    val id: Long,
    val timestampMs: Long,
    val grams: Int,
    val stepGrams: Int,
    val rangeMode: ScaleProtocol.RangeMode,
    val unit: ScaleProtocol.WeightUnit,
)

internal object ScaleHistoryCsv {
    fun format(records: List<WeightRecord>): String {
        val fmt = SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US)
        val sb = StringBuilder()
        sb.append("id,timestamp,weight_g,display_value,unit,step_g,range_mode\n")
        for (r in records) {
            val time = fmt.format(Date(r.timestampMs))
            val disp = ScaleProtocol.formatWeightValue(r.grams, r.unit)
            sb.append("${r.id},$time,${r.grams},$disp,${r.unit.symbol},${r.stepGrams},${r.rangeMode.name}\n")
        }
        return sb.toString()
    }
}

internal class ScaleHistoryStore(context: Context) :
    SQLiteOpenHelper(context, "scale_history.db", null, 1) {

    override fun onCreate(db: SQLiteDatabase) {
        db.execSQL(
            """
            CREATE TABLE records (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                timestamp_ms INTEGER NOT NULL,
                grams INTEGER NOT NULL,
                step_g INTEGER NOT NULL,
                range_mode INTEGER NOT NULL,
                unit TEXT NOT NULL
            )
            """.trimIndent()
        )
    }

    override fun onUpgrade(db: SQLiteDatabase, oldVersion: Int, newVersion: Int) = Unit

    fun insert(grams: Int, stepGrams: Int, mode: ScaleProtocol.RangeMode, unit: ScaleProtocol.WeightUnit, nowMs: Long = System.currentTimeMillis()): Long {
        val values = ContentValues().apply {
            put("timestamp_ms", nowMs)
            put("grams", grams)
            put("step_g", stepGrams)
            put("range_mode", mode.code)
            put("unit", unit.name)
        }
        return writableDatabase.insert("records", null, values)
    }

    fun recent(limit: Int = 50): List<WeightRecord> {
        val out = mutableListOf<WeightRecord>()
        readableDatabase.query(
            "records",
            arrayOf("id", "timestamp_ms", "grams", "step_g", "range_mode", "unit"),
            null, null, null, null, "id DESC", limit.toString(),
        ).use { c ->
            while (c.moveToNext()) {
                val modeCode = c.getInt(4)
                val mode = ScaleProtocol.RangeMode.entries.firstOrNull { it.code == modeCode }
                    ?: ScaleProtocol.RangeMode.AUTO_MULTI_INTERVAL
                val unit = runCatching { ScaleProtocol.WeightUnit.valueOf(c.getString(5)) }
                    .getOrDefault(ScaleProtocol.WeightUnit.GRAM)
                out += WeightRecord(c.getLong(0), c.getLong(1), c.getInt(2), c.getInt(3), mode, unit)
            }
        }
        return out
    }

    fun clear() {
        writableDatabase.delete("records", null, null)
    }
}
