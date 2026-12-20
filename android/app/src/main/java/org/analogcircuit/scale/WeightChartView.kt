package org.analogcircuit.scale

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.DashPathEffect
import android.graphics.Paint
import android.graphics.Path
import android.view.View
import kotlin.math.max
import kotlin.math.min

// Lightweight pure-Canvas live waveform view (rolling 30 s window at 10 Hz, zero external libraries).
internal class WeightChartView(context: Context) : View(context) {
    private val density = context.resources.displayMetrics.density
    private var data: List<Int> = emptyList()
    private var targetLineGrams: Int? = null

    private val gridPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.rgb(224, 234, 229)
        strokeWidth = 1f * density
        style = Paint.Style.STROKE
    }
    private val targetPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.rgb(22, 163, 74)
        strokeWidth = 1.5f * density
        style = Paint.Style.STROKE
        pathEffect = DashPathEffect(floatArrayOf(6f * density, 4f * density), 0f)
    }
    private val linePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.rgb(17, 89, 67)
        strokeWidth = 2.2f * density
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
    }
    private val fillPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.argb(34, 17, 89, 67)
        style = Paint.Style.FILL
    }
    private val dotPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.rgb(17, 89, 67)
        style = Paint.Style.FILL
    }
    private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.rgb(70, 93, 84)
        textSize = 11f * density
    }
    private val curvePath = Path()
    private val areaPath = Path()

    fun updateData(samples: List<Int>, targetGrams: Int? = null) {
        data = samples
        targetLineGrams = targetGrams
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val padL = 44f * density
        val padR = 10f * density
        val padT = 12f * density
        val padB = 16f * density
        val plotW = (width - padL - padR).coerceAtLeast(1f)
        val plotH = (height - padT - padB).coerceAtLeast(1f)

        if (data.isEmpty()) {
            canvas.drawRect(padL, padT, padL + plotW, padT + plotH, gridPaint)
            val msg = "等待实时称重波形…"
            val tw = textPaint.measureText(msg)
            canvas.drawText(msg, padL + (plotW - tw) / 2f, padT + plotH / 2f + 4f * density, textPaint)
            return
        }

        var rawMin = data.min()
        var rawMax = data.max()
        targetLineGrams?.let { t ->
            rawMin = min(rawMin, t)
            rawMax = max(rawMax, t)
        }
        val span = (rawMax - rawMin).coerceAtLeast(10)
        val margin = max(2, span / 8)
        val yMin = (rawMin - margin).toFloat()
        val yMax = (rawMax + margin).toFloat()
        val yRange = (yMax - yMin).coerceAtLeast(1f)

        fun mapY(v: Float): Float = padT + plotH - ((v - yMin) / yRange) * plotH

        // Horizontal grid & Y axis labels (top, mid, bottom)
        for (i in 0..2) {
            val frac = i / 2f
            val y = padT + frac * plotH
            canvas.drawLine(padL, y, padL + plotW, y, gridPaint)
            val labelVal = (yMax - frac * yRange).toInt()
            canvas.drawText("${labelVal}g", 2f * density, y + 4f * density, textPaint)
        }

        // Optional recipe target dashed line
        targetLineGrams?.let { t ->
            val ty = mapY(t.toFloat()).coerceIn(padT, padT + plotH)
            canvas.drawLine(padL, ty, padL + plotW, ty, targetPaint)
            canvas.drawText("目标 ${t}g", padL + 6f * density, (ty - 4f * density).coerceAtLeast(padT + 10f * density), textPaint)
        }

        // Polyline & shaded area
        curvePath.reset()
        areaPath.reset()
        val n = data.size
        val stepX = if (n > 1) plotW / (n - 1).toFloat() else 0f
        var lastX = padL
        var lastY = mapY(data[0].toFloat())
        for (i in 0 until n) {
            val x = if (n > 1) padL + i * stepX else padL + plotW
            val y = mapY(data[i].toFloat()).coerceIn(padT, padT + plotH)
            if (i == 0) {
                curvePath.moveTo(x, y)
                areaPath.moveTo(x, padT + plotH)
                areaPath.lineTo(x, y)
            } else {
                curvePath.lineTo(x, y)
                areaPath.lineTo(x, y)
            }
            lastX = x
            lastY = y
        }
        areaPath.lineTo(lastX, padT + plotH)
        areaPath.close()

        canvas.drawPath(areaPath, fillPaint)
        canvas.drawPath(curvePath, linePaint)
        canvas.drawCircle(lastX, lastY, 3.5f * density, dotPaint)
    }
}
