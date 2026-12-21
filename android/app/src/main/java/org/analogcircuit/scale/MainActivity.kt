package org.analogcircuit.scale

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.app.AlertDialog
import android.bluetooth.BluetoothAdapter
import android.content.Intent
import android.content.pm.PackageManager
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.location.LocationManager
import android.os.Build
import android.os.Bundle
import android.os.SystemClock
import android.provider.Settings
import android.text.InputType
import android.util.Log
import android.view.Gravity
import android.view.View
import android.view.WindowInsets
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import org.analogcircuit.scale.ScaleProtocol.CalibrationOperation
import org.analogcircuit.scale.ScaleProtocol.CalibrationStatus
import org.analogcircuit.scale.ScaleProtocol.RangeMode
import org.analogcircuit.scale.ScaleProtocol.RecipeAlertState
import org.analogcircuit.scale.ScaleProtocol.SampleSource
import org.analogcircuit.scale.ScaleProtocol.WeightStatus
import org.analogcircuit.scale.ScaleProtocol.WeightUnit
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

class MainActivity : Activity() {
    private lateinit var client: ScaleBleClient
    private lateinit var historyStore: ScaleHistoryStore
    private lateinit var connection: TextView
    private lateinit var batteryBadge: TextView
    private lateinit var quickConnect: Button
    private lateinit var search: Button
    private lateinit var disconnect: Button
    private lateinit var choices: LinearLayout
    private lateinit var reading: LinearLayout
    private lateinit var weight: TextView
    private lateinit var unitText: TextView
    private lateinit var weightStatus: TextView
    private lateinit var source: TextView
    private lateinit var gearInfo: TextView
    private lateinit var btnStandard: Button
    private lateinit var btnPrecision: Button
    private lateinit var btnAutoGear: Button
    private lateinit var btnTare: Button
    private lateinit var btnUnit: Button
    private lateinit var btnSaveRecord: Button
    private lateinit var btnToggleDiag: Button
    private lateinit var diagPanel: TextView
    private lateinit var openCalibration: Button
    private lateinit var chartPanel: LinearLayout
    private lateinit var weightChart: WeightChartView
    private lateinit var chartStats: TextView
    private lateinit var recipePanel: LinearLayout
    private lateinit var recipePresetButtons: List<Button>
    private lateinit var recipeCustomButton: Button
    private lateinit var recipeStepInfo: TextView
    private lateinit var recipeProgressBar: ProgressBar
    private lateinit var recipeAlertSummary: TextView
    private lateinit var btnRecipeAdvance: Button
    private lateinit var btnRecipeStop: Button
    private lateinit var calibrationPanel: LinearLayout
    private lateinit var calibrationStatus: TextView
    private lateinit var zero: Button
    private lateinit var referenceMass: EditText
    private lateinit var reference: Button
    private lateinit var addPoint: Button
    private lateinit var finish: Button
    private lateinit var historyPanel: LinearLayout
    private lateinit var historyList: LinearLayout
    private lateinit var btnExportCsv: Button
    private lateinit var btnClearHistory: Button

    private val recipeSession = ScaleRecipeSession()
    private val windowStats = WeightWindowStats(300)
    private var displayedDevices = emptyList<FoundScale>()
    private var lastFrame: ScaleProtocol.WeightFrame? = null
    private var unit: WeightUnit = WeightUnit.GRAM
    private var viewActive = false
    private var calibrationOpen = false
    private var diagnosticsOpen = false
    private var cancelRequested = false
    private var bluetoothNotice: String? = null
    private var retryAfterPermission = false
    private var connectSavedAfterPermission = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        client = ScaleBleClient(this, ::render)
        historyStore = ScaleHistoryStore(this)

        val scroll = ScrollView(this).apply {
            isFillViewport = true
            setBackgroundColor(getColor(R.color.scale_canvas))
        }
        val body = column().apply {
            setPadding(dp(20), dp(22), dp(20), dp(24))
            isFocusableInTouchMode = true
        }
        scroll.addView(body)
        scroll.setOnApplyWindowInsetsListener { view, insets ->
            applySystemInsets(view, insets)
            insets
        }
        setContentView(scroll)
        scroll.requestApplyInsets()

        val titleRow = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }
        titleRow.addView(label(28, INK, bold = true).apply { setText(R.string.app_name) },
            LinearLayout.LayoutParams(0, -2, 1f))
        batteryBadge = label(13, ACCENT, bold = true).apply {
            setPadding(dp(10), dp(4), dp(10), dp(4))
            background = shape(PALE, 12)
            visibility = View.GONE
        }
        titleRow.addView(batteryBadge)
        body.addView(titleRow)

        connection = label(15, MUTED).apply { accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE }
        body.addView(connection, row(top = 8))
        choices = column()
        body.addView(choices, row(top = 8))

        quickConnect = action("直连上次设备", primary = true) {
            connectSavedAfterPermission = true
            requestBluetooth(false)
        }
        body.addView(quickConnect, row(top = 10))
        search = action("搜索电子秤") {
            connectSavedAfterPermission = false
            requestBluetooth(client.link == ScaleLink.LOST)
        }
        body.addView(search, row(top = 8))
        disconnect = action("断开连接", primary = false) { leaveDevice() }
        body.addView(disconnect, row(top = 8))

        // Main Weighing Card
        reading = panel()
        body.addView(reading, row(top = 16))
        val topMeta = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }
        source = label(13, ACCENT, bold = true)
        topMeta.addView(source, LinearLayout.LayoutParams(0, -2, 1f))
        gearInfo = label(13, MUTED, bold = true)
        topMeta.addView(gearInfo)
        reading.addView(topMeta)

        val measurement = LinearLayout(this).apply { gravity = Gravity.CENTER_HORIZONTAL or Gravity.BOTTOM }
        weight = label(54, INK).apply { typeface = Typeface.MONOSPACE }
        measurement.addView(weight)
        unitText = label(22, ACCENT, bold = true).apply {
            text = unit.symbol
            setPadding(dp(8), dp(4), dp(6), dp(7))
            setOnClickListener { toggleUnit() }
        }
        measurement.addView(unitText, LinearLayout.LayoutParams(-2, -2).apply { marginStart = dp(4) })
        reading.addView(measurement, row(top = 8))

        weightStatus = label(15, MUTED).apply {
            gravity = Gravity.CENTER
            accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE
        }
        reading.addView(weightStatus, row(top = 4))

        // Three-gear switcher row: Standard 5g / Precision 1g / Auto Multi-Interval
        val gearRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        btnStandard = compactAction(RangeMode.STANDARD_5G.label) { client.selectRangeMode(RangeMode.STANDARD_5G) }
        btnPrecision = compactAction(RangeMode.PRECISION_1G.label) { client.selectRangeMode(RangeMode.PRECISION_1G) }
        btnAutoGear = compactAction(RangeMode.AUTO_MULTI_INTERVAL.label) { client.selectRangeMode(RangeMode.AUTO_MULTI_INTERVAL) }
        gearRow.addView(btnStandard, hSlot(end = 6))
        gearRow.addView(btnPrecision, hSlot(end = 6))
        gearRow.addView(btnAutoGear, hSlot())
        reading.addView(gearRow, row(top = 14))

        // Quick action row: Tare / Unit Toggle / Save Record
        val actionRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        btnTare = compactAction("去皮") {
            val isTared = client.telemetry?.tared == true
            client.tare(clear = isTared)
        }
        btnUnit = compactAction("切换 kg") { toggleUnit() }
        btnSaveRecord = compactAction("保存记录") { saveCurrentRecord() }
        actionRow.addView(btnTare, hSlot(end = 6))
        actionRow.addView(btnUnit, hSlot(end = 6))
        actionRow.addView(btnSaveRecord, hSlot())
        reading.addView(actionRow, row(top = 8))

        // Guarded calibration entry + collapsible hardware ADC diagnostics
        val utilRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        btnToggleDiag = compactAction("ADC 诊断") {
            diagnosticsOpen = !diagnosticsOpen
            render()
        }
        openCalibration = compactAction("进入标定（口令）") { promptCalibrationPin() }.apply {
            setOnLongClickListener {
                enterCalibration()
                true
            }
        }
        utilRow.addView(btnToggleDiag, hSlot(end = 6))
        utilRow.addView(openCalibration, hSlot())
        reading.addView(utilRow, row(top = 10))

        diagPanel = label(12, MUTED).apply {
            typeface = Typeface.MONOSPACE
            setPadding(dp(10), dp(8), dp(10), dp(8))
            background = shape(PALE, 10)
            visibility = View.GONE
        }
        reading.addView(diagPanel, row(top = 8))

        // Live Waveform & Jitter Statistics Card
        chartPanel = panel()
        body.addView(chartPanel, row(top = 16))
        val chartHeader = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }
        chartHeader.addView(label(17, INK, bold = true).apply { text = "实时滤波波形（近 30 s）" },
            LinearLayout.LayoutParams(0, -2, 1f))
        chartHeader.addView(compactAction("清空波形") {
            windowStats.clear()
            weightChart.updateData(emptyList(), recipeSession.currentStep?.targetGrams)
            render()
        }, LinearLayout.LayoutParams(-2, -2))
        chartPanel.addView(chartHeader)
        weightChart = WeightChartView(this)
        chartPanel.addView(weightChart, LinearLayout.LayoutParams(-1, dp(148)).apply { topMargin = dp(8) })
        chartStats = label(13, MUTED).apply { typeface = Typeface.MONOSPACE }
        chartPanel.addView(chartStats, row(top = 8))

        // Three-Step Smart Recipe Assistant Card (recipe_alert)
        recipePanel = panel()
        body.addView(recipePanel, row(top = 16))
        recipePanel.addView(label(17, INK, bold = true).apply { text = "三步智能配料助手（声光提示）" })
        val presetRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        recipePresetButtons = ScaleRecipeSession.PRESETS.mapIndexed { idx, preset ->
            compactAction(preset.title) {
                recipeSession.selectPreset(idx)
                if (client.canWrite) client.setRecipeTarget(0)
                render()
            }.also { presetRow.addView(it, hSlot(end = 4)) }
        }
        recipeCustomButton = compactAction("自定义") { promptCustomRecipe() }
        presetRow.addView(recipeCustomButton, hSlot())
        recipePanel.addView(presetRow, row(top = 8))

        recipeStepInfo = label(15, INK, bold = true)
        recipePanel.addView(recipeStepInfo, row(top = 10))
        recipeProgressBar = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply {
            max = 100
            progress = 0
        }
        recipePanel.addView(recipeProgressBar, row(top = 6))
        recipeAlertSummary = label(13, MUTED)
        recipePanel.addView(recipeAlertSummary, row(top = 6))

        val recipeBtnRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        btnRecipeAdvance = action("启动配料", primary = true) { advanceRecipeStep() }
        btnRecipeStop = action("停止", primary = false) { stopRecipe() }
        recipeBtnRow.addView(btnRecipeAdvance, LinearLayout.LayoutParams(0, -2, 2f).apply { marginEnd = dp(8) })
        recipeBtnRow.addView(btnRecipeStop, LinearLayout.LayoutParams(0, -2, 1f))
        recipePanel.addView(recipeBtnRow, row(top = 10))

        // Multi-Point Calibration Card
        calibrationPanel = panel()
        body.addView(calibrationPanel, row(top = 16))
        calibrationPanel.addView(label(22, INK, bold = true).apply { text = "多点分段标定" })
        calibrationStatus = label(15, MUTED).apply { accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE }
        calibrationPanel.addView(calibrationStatus, row(top = 8))
        zero = action("1. 采集空载") { client.send(CalibrationOperation.CAPTURE_ZERO) }
        calibrationPanel.addView(zero, row(top = 14))
        val massLabel = label(15, INK).apply { text = "砝码质量（g，推荐 500 / 2000 / 5000 / 10000）" }
        calibrationPanel.addView(massLabel, row(top = 14))
        referenceMass = EditText(this).apply {
            id = View.generateViewId()
            inputType = InputType.TYPE_CLASS_NUMBER
            setSingleLine(true)
            setTextColor(INK)
            setHintTextColor(MUTED)
            hint = "1–10000"
            minHeight = dp(48)
        }
        massLabel.labelFor = referenceMass.id
        calibrationPanel.addView(referenceMass, row())
        reference = action("2. 采集基础砝码并保存") {
            val grams = referenceGram()
            if (grams == null) referenceMass.error = "请输入 1 至 10000 之间的整数"
            else client.send(CalibrationOperation.CAPTURE_REFERENCE, grams)
        }
        calibrationPanel.addView(reference, row(top = 10))
        addPoint = action("3. 追加分段校准点（多点提精）", primary = false) {
            val grams = referenceGram()
            if (grams == null) referenceMass.error = "请输入 1 至 10000 之间的整数"
            else client.send(CalibrationOperation.ADD_CALIBRATION_POINT, grams)
        }
        calibrationPanel.addView(addPoint, row(top = 8))
        finish = action("返回称重", primary = false, onClick = ::leaveCalibration)
        calibrationPanel.addView(finish, row(top = 8))

        // History Records Card
        historyPanel = panel()
        body.addView(historyPanel, row(top = 16))
        val histHeader = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }
        histHeader.addView(label(18, INK, bold = true).apply { text = "历史称重记录" },
            LinearLayout.LayoutParams(0, -2, 1f))
        btnExportCsv = compactAction("导出 CSV") { exportHistoryCsv() }
        btnClearHistory = compactAction("清空") {
            historyStore.clear()
            renderHistory()
        }
        histHeader.addView(btnExportCsv, LinearLayout.LayoutParams(-2, -2).apply { marginEnd = dp(6) })
        histHeader.addView(btnClearHistory, LinearLayout.LayoutParams(-2, -2))
        historyPanel.addView(histHeader)
        historyList = column()
        historyPanel.addView(historyList, row(top = 8))

        renderHistory()
        render()
    }

    override fun onStart() {
        super.onStart()
        viewActive = true
        client.setForeground(true)
        render()
    }

    override fun onStop() {
        viewActive = false
        client.setForeground(false)
        super.onStop()
    }

    override fun onDestroy() {
        client.dispose()
        historyStore.close()
        super.onDestroy()
    }

    @Deprecated("Uses the Activity back callback to finish calibration.")
    @Suppress("DEPRECATION")
    override fun onBackPressed() {
        if (calibrationOpen) leaveCalibration() else super.onBackPressed()
    }

    private fun toggleUnit() {
        unit = if (unit == WeightUnit.GRAM) WeightUnit.KILOGRAM else WeightUnit.GRAM
        render()
    }

    private fun advanceRecipeStep() {
        val step = if (!recipeSession.active) {
            recipeSession.start()
        } else {
            recipeSession.nextStep()
        }
        if (step == null) {
            if (client.canWrite) client.setRecipeTarget(0)
            Toast.makeText(this, "全部配料步骤已完成！", Toast.LENGTH_SHORT).show()
        } else {
            client.tareAndSetRecipeTarget(step.targetGrams)
            Toast.makeText(this, "已去皮，开始：${step.name}（目标 ${step.targetGrams} g）", Toast.LENGTH_SHORT).show()
        }
        render()
    }

    private fun stopRecipe() {
        recipeSession.stop()
        if (client.canWrite) client.setRecipeTarget(0)
        render()
    }

    private fun promptCustomRecipe() {
        val currentText = recipeSession.steps.joinToString(",") { "${it.name}:${it.targetGrams}" }
        val input = EditText(this).apply {
            setText(currentText)
            hint = "名称:克数，用逗号分隔（如 面粉:200,糖:50,水:150）"
        }
        AlertDialog.Builder(this)
            .setTitle("自定义多步配方")
            .setMessage("输入 1–5 步配方（格式 名称:克数，逗号分隔）：")
            .setView(input)
            .setPositiveButton("应用") { _, _ ->
                val parsed = input.text.toString().split(",", "，").mapNotNull { token ->
                    val parts = token.trim().split(":", "：")
                    val name = parts.getOrNull(0)?.trim().orEmpty()
                    val mass = parts.getOrNull(1)?.trim()?.toIntOrNull()
                    if (name.isNotEmpty() && mass != null && mass in 1..10_000) RecipeStep(name, mass) else null
                }.take(5)
                if (parsed.isEmpty()) {
                    Toast.makeText(this, "格式无效，示例：面粉:200,糖:50", Toast.LENGTH_SHORT).show()
                } else {
                    recipeSession.setCustomSteps(parsed)
                    if (client.canWrite) client.setRecipeTarget(0)
                    render()
                }
            }
            .setNegativeButton("取消", null)
            .show()
    }

    private fun promptCalibrationPin() {
        val input = EditText(this).apply {
            inputType = InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_VARIATION_PASSWORD
            hint = "请输入标定口令（默认 1234）"
        }
        AlertDialog.Builder(this)
            .setTitle("标定安全验证")
            .setMessage("为防误触修改校准参数，请输入口令（或长按按钮直入）：")
            .setView(input)
            .setPositiveButton("确认") { _, _ ->
                if (input.text.toString().trim() == CALIBRATION_PIN) {
                    enterCalibration()
                } else {
                    Toast.makeText(this, "口令不正确", Toast.LENGTH_SHORT).show()
                }
            }
            .setNegativeButton("取消", null)
            .show()
    }

    private fun enterCalibration() {
        calibrationOpen = true
        cancelRequested = false
        client.calibration.clearFeedback()
        referenceMass.text.clear()
        render()
    }

    private fun saveCurrentRecord() {
        val frame = client.weight
        val step = client.activeStepGrams
        val disp = frame?.displayGramsFor(step)
        if (frame == null || frame.status != WeightStatus.VALID || disp == null) {
            Toast.makeText(this, "当前无有效称重读数", Toast.LENGTH_SHORT).show()
            return
        }
        historyStore.insert(disp, step, client.rangeMode, unit)
        renderHistory()
        Toast.makeText(this, "已保存：${ScaleProtocol.formatWeightValue(disp, unit)} ${unit.symbol}", Toast.LENGTH_SHORT).show()
    }

    private fun exportHistoryCsv() {
        val records = historyStore.recent(200)
        if (records.isEmpty()) {
            Toast.makeText(this, "暂无历史记录可导出", Toast.LENGTH_SHORT).show()
            return
        }
        val csv = ScaleHistoryCsv.format(records)
        val share = Intent(Intent.ACTION_SEND).apply {
            type = "text/csv"
            putExtra(Intent.EXTRA_SUBJECT, "BLE Scale 称重历史记录.csv")
            putExtra(Intent.EXTRA_TEXT, csv)
        }
        startActivity(Intent.createChooser(share, "导出称重记录 CSV"))
    }

    private fun renderHistory() {
        historyList.removeAllViews()
        val records = historyStore.recent(20)
        btnExportCsv.isEnabled = records.isNotEmpty()
        btnClearHistory.isEnabled = records.isNotEmpty()
        if (records.isEmpty()) {
            historyList.addView(label(14, MUTED).apply { text = "暂无保存记录，称重稳定后可点击“保存记录”。" })
            return
        }
        val fmt = SimpleDateFormat("MM-dd HH:mm:ss", Locale.US)
        for (r in records) {
            val time = fmt.format(Date(r.timestampMs))
            val value = "${ScaleProtocol.formatWeightValue(r.grams, r.unit)} ${r.unit.symbol}"
            val item = label(14, INK).apply {
                text = "$time  ·  $value  (${r.rangeMode.label} / ${r.stepGrams}g)"
                setPadding(0, dp(3), 0, dp(3))
            }
            historyList.addView(item)
        }
    }

    private fun render() {
        val link = client.link
        val ready = link == ScaleLink.READY
        val selected = client.deviceName
        val state = when (link) {
            ScaleLink.IDLE -> "通过蓝牙连接电子秤"
            ScaleLink.SCANNING -> "正在搜索附近的电子秤…"
            ScaleLink.CHOOSING -> "选择要连接的电子秤"
            ScaleLink.CONNECTING -> "正在连接 ${selected.orEmpty()}…"
            ScaleLink.READY -> "已连接 · ${selected.orEmpty()}"
            ScaleLink.RECONNECTING -> "连接中断，正在重连 ${selected.orEmpty()}…"
            ScaleLink.LOST -> "已断开 · ${selected.orEmpty()}"
        }
        val notice = bluetoothNotice ?: client.notice
        connection.updateText(listOfNotNull(state, notice).joinToString("\n"))

        val telem = client.telemetry
        if (ready && telem != null) {
            batteryBadge.visibility = View.VISIBLE
            val text = when {
                telem.usbPowered && telem.batteryPercent != ScaleProtocol.BATTERY_UNKNOWN && telem.batteryMillivolts > 0 ->
                    "USB 充电 · ${telem.batteryPercent}% · ${String.format(Locale.US, "%.2fV", telem.batteryMillivolts / 1000.0)}"
                telem.usbPowered -> "USB 供电"
                telem.batteryPercent == ScaleProtocol.BATTERY_UNKNOWN -> "电量未知"
                telem.lowBattery -> "低电量 ${telem.batteryPercent}% · ${String.format(Locale.US, "%.2fV", telem.batteryMillivolts / 1000.0)}"
                else -> "电量 ${telem.batteryPercent}% · ${String.format(Locale.US, "%.2fV", telem.batteryMillivolts / 1000.0)}"
            }
            batteryBadge.updateText(text)
            batteryBadge.setTextColor(if (telem.lowBattery) Color.rgb(180, 35, 24) else ACCENT)
        } else {
            batteryBadge.visibility = View.GONE
        }

        val saved = client.rememberedDevice()
        quickConnect.visibility = if (link == ScaleLink.IDLE && saved != null) View.VISIBLE else View.GONE
        if (saved != null) quickConnect.updateText("直连上次设备（${saved.name}）")

        search.visibility = if (link in SEARCH_LINKS) View.VISIBLE else View.GONE
        search.updateText(if (link == ScaleLink.LOST) "重新连接" else "搜索电子秤")
        disconnect.visibility = if (selected != null) View.VISIBLE else View.GONE
        disconnect.updateText(if (link == ScaleLink.LOST) "选择其他电子秤" else "断开连接")
        choices.visibility = if (link == ScaleLink.SCANNING || link == ScaleLink.CHOOSING) View.VISIBLE else View.GONE
        renderDevices()

        reading.visibility = if (selected != null) View.VISIBLE else View.GONE
        val frame = client.weight
        val tags = buildList {
            if (frame?.source == SampleSource.SIMULATION || selected?.startsWith("Scale-Sim-") == true) add("模拟采样")
            if (telem?.tared == true) add("已去皮")
            if (telem?.stable == true) add("稳态")
        }
        source.visibility = if (tags.isNotEmpty()) View.VISIBLE else View.INVISIBLE
        source.updateText(tags.joinToString(" · "))

        val step = client.activeStepGrams
        val calPts = telem?.calibrationPointCount ?: if (client.calibration.hasCalibration) 2 else 0
        gearInfo.updateText("${client.rangeMode.label}（${step}g）" + if (calPts >= 2) " · ${calPts}点校准" else "")

        val dispGrams = frame?.displayGramsFor(step)
        val numericChange = weight.updateText(ScaleProtocol.formatWeightValue(dispGrams, unit))
        unitText.updateText(unit.symbol)
        btnUnit.updateText(if (unit == WeightUnit.GRAM) "切换 kg" else "切换 g")
        btnTare.updateText(if (telem?.tared == true) "清皮" else "去皮")
        btnTare.isEnabled = ready && client.canWrite
        btnSaveRecord.isEnabled = ready && frame?.status == WeightStatus.VALID && dispGrams != null

        styleGearButton(btnStandard, client.rangeMode == RangeMode.STANDARD_5G)
        styleGearButton(btnPrecision, client.rangeMode == RangeMode.PRECISION_1G)
        styleGearButton(btnAutoGear, client.rangeMode == RangeMode.AUTO_MULTI_INTERVAL)

        weightStatus.updateText(when (frame?.status) {
            WeightStatus.VALID -> if (telem?.lowBattery == true) "电量偏低，请尽快充电" else ""
            WeightStatus.NEEDS_CALIBRATION -> "请先标定"
            WeightStatus.UNAVAILABLE -> "称重数据暂不可用"
            WeightStatus.OVER_RANGE -> "超出量程"
            null -> if (ready) "等待重量数据" else "等待连接"
        })
        if (viewActive && frame != null && frame !== lastFrame) {
            Log.d("ScaleBLE", "weight_view ms=${SystemClock.elapsedRealtime()} seq=${frame.sampleSequence} grams=$dispGrams step=$step changed=$numericChange")
            if (frame.status == WeightStatus.VALID && frame.grams != null) {
                windowStats.add(frame.grams)
            }
        }
        lastFrame = frame

        // Hardware ADC Diagnostics Strip
        val diag = client.diagnostics
        btnToggleDiag.updateText(if (diagnosticsOpen) "收起诊断" else "ADC 诊断")
        diagPanel.visibility = if (ready && diagnosticsOpen) View.VISIBLE else View.GONE
        if (ready && diagnosticsOpen) {
            diagPanel.updateText(if (diag == null) {
                "等待固件诊断帧（旧版固件不含 76bdb861 特征值）"
            } else {
                val rawStr = if (diag.rawValid) diag.rawCode.toString() else "无效"
                val ztSign = if (diag.zeroTrackMilligrams >= 0) "+" else ""
                "ADC 原码: $rawStr   |   噪声 P-P: ${diag.noisePeakToPeakCodes} codes\n" +
                    "温漂零点追踪: ${if (diag.zeroTrackingEnabled) "开" else "关"} (${ztSign}${diag.zeroTrackMilligrams} mg)   |   配料态: ${diag.recipeState.label}"
            })
        }

        // Live Waveform & Recipe Cards (hidden during calibration)
        val showLiveTools = ready && !calibrationOpen
        chartPanel.visibility = if (showLiveTools) View.VISIBLE else View.GONE
        recipePanel.visibility = if (showLiveTools) View.VISIBLE else View.GONE
        if (showLiveTools) {
            val activeTarget = recipeSession.currentStep?.targetGrams
            weightChart.updateData(windowStats.samples(), activeTarget)
            val stats = windowStats.snapshot()
            chartStats.updateText(if (stats == null) {
                "峰值 — · 均值 — · 抖动 P-P —（0 帧）"
            } else {
                "峰 ${stats.maxGrams}g · 谷 ${stats.minGrams}g · 均 ${String.format(Locale.US, "%.1f", stats.avgGrams)}g · 抖动 ±${stats.peakToPeakGrams}g (${stats.count}帧)"
            })

            recipePresetButtons.forEachIndexed { idx, btn ->
                styleGearButton(btn, !recipeSession.active && recipeSession.presetIndex == idx)
            }
            val rStatus = recipeSession.evaluate(frame?.grams, step)
            if (rStatus == null) {
                val preview = recipeSession.steps.joinToString(" → ") { "${it.name}${it.targetGrams}g" }
                recipeStepInfo.updateText("待启动：$preview")
                recipeProgressBar.progress = 0
                recipeProgressBar.progressTintList = ColorStateList.valueOf(ACCENT)
                recipeAlertSummary.updateText("点击“启动配料”将自动去皮并开启板载蜂鸣器/LED 声光提示")
                btnRecipeAdvance.updateText("启动配料（自动去皮）")
                btnRecipeAdvance.isEnabled = client.canWrite
                btnRecipeStop.isEnabled = false
            } else {
                val stateColor = when (rStatus.state) {
                    RecipeAlertState.OVER_TARGET -> Color.rgb(185, 28, 28)
                    RecipeAlertState.REACHED -> Color.rgb(22, 163, 74)
                    RecipeAlertState.APPROACHING -> Color.rgb(217, 119, 6)
                    else -> ACCENT
                }
                val remText = when {
                    rStatus.remainingGrams > 0 -> "还差 ${rStatus.remainingGrams} g"
                    rStatus.remainingGrams == 0 -> "刚好达标！"
                    else -> "超出 ${-rStatus.remainingGrams} g"
                }
                val fwTag = diag?.recipeState?.takeIf { it != RecipeAlertState.INACTIVE }?.let { " · 板载提示：${it.label}" } ?: ""
                recipeStepInfo.updateText("步骤 ${rStatus.stepIndex + 1}/${rStatus.totalSteps}：${rStatus.step.name} · 目标 ${rStatus.step.targetGrams} g")
                recipeProgressBar.progress = rStatus.progressPercent.coerceIn(0, 100)
                recipeProgressBar.progressTintList = ColorStateList.valueOf(stateColor)
                recipeAlertSummary.setTextColor(stateColor)
                recipeAlertSummary.updateText("当前 ${rStatus.currentGrams} g（${rStatus.progressPercent}%）· $remText · ${rStatus.state.label}$fwTag")
                btnRecipeAdvance.updateText(if (recipeSession.hasNextStep) "去皮进入下一步" else "完成配料")
                btnRecipeAdvance.isEnabled = client.canWrite
                btnRecipeStop.isEnabled = client.canWrite
            }
        }

        val stateOfCalibration = client.calibration
        if (cancelRequested && (stateOfCalibration.result?.status == CalibrationStatus.CANCELED || !ready)) {
            calibrationOpen = false
            cancelRequested = false
        }
        val result = stateOfCalibration.result
        val savedBase = result?.operation == CalibrationOperation.CAPTURE_REFERENCE && result.status == CalibrationStatus.SUCCEEDED
        val savedExtra = result?.operation == CalibrationOperation.ADD_CALIBRATION_POINT && result.status == CalibrationStatus.SUCCEEDED
        openCalibration.visibility = if (ready && !calibrationOpen) View.VISIBLE else View.GONE
        calibrationPanel.visibility = if (calibrationOpen) View.VISIBLE else View.GONE
        if (!calibrationOpen) return

        calibrationStatus.updateText(when {
            cancelRequested -> "正在取消标定…"
            stateOfCalibration.interrupted -> "本次标定已中断，请从采集空载开始"
            !ready -> "连接后取下秤上的物品，再采集空载"
            stateOfCalibration.pending?.operation == CalibrationOperation.CAPTURE_ZERO -> "正在采集空载，请保持秤盘空置"
            stateOfCalibration.pending?.operation == CalibrationOperation.CAPTURE_REFERENCE -> "正在采集基础砝码并保存，请保持静止"
            stateOfCalibration.pending?.operation == CalibrationOperation.ADD_CALIBRATION_POINT -> "正在追加分段校准点，请保持静止"
            savedExtra -> "分段校准点已追加保存（当前 ${calPts} 点，修订 #${stateOfCalibration.revision}）"
            savedBase -> "基础标定完成（修订 #${stateOfCalibration.revision}），可继续追加更多砝码点做多点分段修正"
            result != null && result.status != CalibrationStatus.SUCCEEDED -> calibrationError(result.status, stateOfCalibration.zeroCaptured)
            stateOfCalibration.zeroCaptured -> "空载已记录。放上砝码，输入质量并点击“2. 采集基础砝码并保存”"
            else -> "当前已保存校准点数：$calPts / 5。可从“1. 采集空载”重新标定，或直接放砝码追加分段校准点"
        })
        val canSample = client.canWrite && stateOfCalibration.pending == null
        zero.isEnabled = canSample
        referenceMass.isEnabled = canSample && (stateOfCalibration.zeroCaptured || stateOfCalibration.hasCalibration)
        reference.isEnabled = canSample && stateOfCalibration.zeroCaptured
        addPoint.isEnabled = canSample && stateOfCalibration.hasCalibration && calPts < 5
        val needsCancel = stateOfCalibration.zeroCaptured || stateOfCalibration.pending != null
        finish.isEnabled = !cancelRequested && (!ready || client.canWrite || !needsCancel)
        finish.updateText(if (ready && needsCancel) "取消标定" else "返回称重")
    }

    private fun styleGearButton(button: Button, selected: Boolean) {
        val fill = if (selected) ACCENT else PALE
        val fg = if (selected) Color.WHITE else ACCENT
        button.setTextColor(fg)
        button.background = RippleDrawable(ColorStateList.valueOf(0x26367560), shape(fill, 10), null)
    }

    private fun renderDevices() {
        val found = client.devices
        if (found == displayedDevices) return
        displayedDevices = found
        choices.removeAllViews()
        for (item in found) {
            val name = "${item.name}\n${item.device.address}"
            choices.addView(action(name, primary = false) {
                bluetoothNotice = null
                client.connect(item)
            }, row(top = 8))
        }
    }

    private fun leaveCalibration() {
        if (cancelRequested) return
        val state = client.calibration
        if (client.link == ScaleLink.READY && (state.zeroCaptured || state.pending != null)) {
            if (client.canWrite) {
                cancelRequested = true
                client.send(CalibrationOperation.CANCEL)
            }
            return
        }
        calibrationOpen = false
        render()
    }

    private fun leaveDevice() {
        val searchAgain = client.link == ScaleLink.LOST
        calibrationOpen = false
        cancelRequested = false
        recipeSession.stop()
        windowStats.clear()
        bluetoothNotice = null
        client.disconnect()
        if (searchAgain) requestBluetooth(false)
    }

    private fun referenceGram(): Int? = referenceMass.text.toString().trim().toIntOrNull()?.takeIf { it in 1..10_000 }

    private fun calibrationError(status: CalibrationStatus, hasZero: Boolean): String {
        val retry = if (hasZero) "请重试砝码采集" else "请重新采集空载"
        return when (status) {
            CalibrationStatus.UNSTABLE -> "读数未稳定，$retry"
            CalibrationStatus.UNAVAILABLE -> "暂时无法采样，$retry"
            CalibrationStatus.ZERO_REQUIRED -> "请先完成空载或基础标定"
            CalibrationStatus.SPAN_TOO_SMALL -> "砝码差值过小或未单调递增，请核对砝码后重试"
            CalibrationStatus.STORAGE_ERROR -> "参数保存失败，$retry"
            CalibrationStatus.BUSY -> "秤正在处理另一条指令，$retry"
            CalibrationStatus.CANCELED -> "已取消标定"
            else -> "等待采样结果"
        }
    }

    private fun isLocationServiceEnabled(): Boolean {
        val lm = getSystemService(LOCATION_SERVICE) as? LocationManager ?: return true
        return if (Build.VERSION.SDK_INT >= 28) {
            lm.isLocationEnabled
        } else {
            @Suppress("DEPRECATION")
            lm.isProviderEnabled(LocationManager.GPS_PROVIDER) || lm.isProviderEnabled(LocationManager.NETWORK_PROVIDER)
        }
    }

    @SuppressLint("MissingPermission")
    private fun requestBluetooth(retry: Boolean) {
        retryAfterPermission = retry
        val permissions = if (Build.VERSION.SDK_INT >= 31) {
            arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
        } else arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)
        val missing = permissions.filter { checkSelfPermission(it) != PackageManager.PERMISSION_GRANTED }
        if (missing.isNotEmpty()) {
            requestPermissions(missing.toTypedArray(), BLUETOOTH_PERMISSIONS)
            return
        }
        val adapter = client.adapter
        if (adapter == null) {
            bluetoothNotice = "此设备无法使用蓝牙"
            render()
            return
        }
        try {
            if (!adapter.isEnabled) {
                startActivityForResult(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE), ENABLE_BLUETOOTH)
                return
            }
        } catch (_: SecurityException) {
            bluetoothNotice = "请在系统设置中允许使用蓝牙"
            render()
            return
        }
        // Android 8-11 (API 26-30) requires system Location Services toggle ON for BLE scan results.
        if (Build.VERSION.SDK_INT < 31 && !retry && !connectSavedAfterPermission && !isLocationServiceEnabled()) {
            bluetoothNotice = "Android 8–11 扫描蓝牙需开启系统“位置信息/GPS”开关"
            render()
            AlertDialog.Builder(this)
                .setTitle("需要开启位置服务")
                .setMessage("Android 8–11 系统关闭定位总开关时无法扫描到 BLE 电子秤，是否前往系统设置开启？")
                .setPositiveButton("去开启") { _, _ -> startActivity(Intent(Settings.ACTION_LOCATION_SOURCE_SETTINGS)) }
                .setNegativeButton("取消", null)
                .show()
            return
        }
        bluetoothNotice = null
        when {
            connectSavedAfterPermission -> {
                connectSavedAfterPermission = false
                if (!client.connectRemembered()) client.search()
            }
            retry -> client.retry()
            else -> client.search()
        }
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, results: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, results)
        if (requestCode != BLUETOOTH_PERMISSIONS) return
        if (results.isNotEmpty() && results.all { it == PackageManager.PERMISSION_GRANTED }) {
            requestBluetooth(retryAfterPermission)
        } else {
            connectSavedAfterPermission = false
            bluetoothNotice = "请在系统设置中授予${if (Build.VERSION.SDK_INT >= 31) "附近设备" else "位置"}权限"
            render()
        }
    }

    @Deprecated("Uses the platform Bluetooth enable dialog.")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode != ENABLE_BLUETOOTH) return
        if (resultCode == RESULT_OK) requestBluetooth(retryAfterPermission) else {
            connectSavedAfterPermission = false
            bluetoothNotice = "请开启蓝牙后重试"
            render()
        }
    }

    @Suppress("DEPRECATION")
    private fun applySystemInsets(view: View, insets: WindowInsets) {
        if (Build.VERSION.SDK_INT >= 30) {
            val bars = insets.getInsets(WindowInsets.Type.systemBars() or WindowInsets.Type.displayCutout() or WindowInsets.Type.ime())
            view.setPadding(bars.left, bars.top, bars.right, bars.bottom)
        } else {
            view.setPadding(insets.systemWindowInsetLeft, insets.systemWindowInsetTop, insets.systemWindowInsetRight, insets.systemWindowInsetBottom)
        }
    }

    private fun column() = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }

    private fun panel() = column().apply {
        background = shape(Color.WHITE, 20)
        setPadding(dp(16), dp(17), dp(16), dp(17))
    }

    private fun label(size: Int, color: Int, bold: Boolean = false) = TextView(this).apply {
        textSize = size.toFloat()
        setTextColor(color)
        if (bold) setTypeface(typeface, Typeface.BOLD)
    }

    private fun action(title: String, primary: Boolean = true, onClick: () -> Unit) = Button(this).apply {
        text = title
        textSize = 16f
        isAllCaps = false
        stateListAnimator = null
        minimumHeight = dp(48)
        setPadding(dp(12), dp(10), dp(12), dp(10))
        val enabled = intArrayOf(android.R.attr.state_enabled)
        val states = arrayOf(enabled, intArrayOf())
        val fg = if (primary) Color.WHITE else ACCENT
        val fill = if (primary) ACCENT else PALE
        setTextColor(ColorStateList(states, intArrayOf(fg, MUTED)))
        background = RippleDrawable(ColorStateList.valueOf(0x26367560), shape(fill, 12).apply {
            color = ColorStateList(states, intArrayOf(fill, PALE))
        }, null)
        setOnClickListener { onClick() }
    }

    private fun compactAction(title: String, onClick: () -> Unit) = Button(this).apply {
        text = title
        textSize = 13f
        isAllCaps = false
        stateListAnimator = null
        minimumHeight = dp(40)
        minHeight = dp(40)
        setPadding(dp(8), dp(6), dp(8), dp(6))
        val enabled = intArrayOf(android.R.attr.state_enabled)
        val states = arrayOf(enabled, intArrayOf())
        setTextColor(ColorStateList(states, intArrayOf(ACCENT, MUTED)))
        background = RippleDrawable(ColorStateList.valueOf(0x26367560), shape(PALE, 10), null)
        setOnClickListener { onClick() }
    }

    private fun shape(fill: Int, radius: Int) = GradientDrawable().apply {
        setColor(fill)
        cornerRadius = dp(radius).toFloat()
    }

    private fun row(top: Int = 0) = LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(top) }

    private fun hSlot(end: Int = 0) = LinearLayout.LayoutParams(0, -2, 1f).apply { marginEnd = dp(end) }

    private fun dp(px: Int): Int = (px * resources.displayMetrics.density + 0.5f).toInt()

    private fun TextView.updateText(value: String): Boolean {
        if (text.toString() == value) return false
        text = value
        return true
    }

    private companion object {
        const val BLUETOOTH_PERMISSIONS = 1
        const val ENABLE_BLUETOOTH = 2
        const val CALIBRATION_PIN = "1234"
        val SEARCH_LINKS = setOf(ScaleLink.IDLE, ScaleLink.CHOOSING, ScaleLink.LOST)
        val INK = Color.rgb(20, 40, 33)
        val MUTED = Color.rgb(70, 93, 84)
        val ACCENT = Color.rgb(17, 89, 67)
        val PALE = Color.rgb(225, 238, 231)
    }
}
