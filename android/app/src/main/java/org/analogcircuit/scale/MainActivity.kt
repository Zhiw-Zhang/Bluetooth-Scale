package org.analogcircuit.scale

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.bluetooth.BluetoothAdapter
import android.content.Intent
import android.content.pm.PackageManager
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.os.Build
import android.os.Bundle
import android.os.SystemClock
import android.text.InputType
import android.util.Log
import android.view.Gravity
import android.view.View
import android.view.WindowInsets
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import org.analogcircuit.scale.ScaleProtocol.CalibrationOperation
import org.analogcircuit.scale.ScaleProtocol.CalibrationStatus
import org.analogcircuit.scale.ScaleProtocol.SampleSource
import org.analogcircuit.scale.ScaleProtocol.WeightStatus

class MainActivity : Activity() {
    private lateinit var client: ScaleBleClient
    private lateinit var connection: TextView
    private lateinit var search: Button
    private lateinit var disconnect: Button
    private lateinit var choices: LinearLayout
    private lateinit var reading: LinearLayout
    private lateinit var weight: TextView
    private lateinit var weightStatus: TextView
    private lateinit var source: TextView
    private lateinit var openCalibration: Button
    private lateinit var calibrationPanel: LinearLayout
    private lateinit var calibrationStatus: TextView
    private lateinit var zero: Button
    private lateinit var referenceMass: EditText
    private lateinit var reference: Button
    private lateinit var finish: Button
    private var displayedDevices = emptyList<FoundScale>()
    private var lastFrame: ScaleProtocol.WeightFrame? = null
    private var viewActive = false
    private var calibrationOpen = false
    private var cancelRequested = false
    private var bluetoothNotice: String? = null
    private var retryAfterPermission = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        client = ScaleBleClient(this, ::render)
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
        body.addView(label(29, INK, bold = true).apply { setText(R.string.app_name) })
        connection = label(15, MUTED).apply { accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE }
        body.addView(connection, row(top = 8))
        choices = column()
        body.addView(choices, row(top = 8))
        search = action("搜索电子秤") { requestBluetooth(client.link == ScaleLink.LOST) }
        body.addView(search, row(top = 10))
        disconnect = action("断开连接", primary = false) { leaveDevice() }
        body.addView(disconnect, row(top = 8))

        reading = panel()
        body.addView(reading, row(top = 18))
        source = label(14, ACCENT, bold = true)
        reading.addView(source)
        val measurement = LinearLayout(this).apply { gravity = Gravity.CENTER_HORIZONTAL or Gravity.BOTTOM }
        weight = label(54, INK).apply { typeface = Typeface.MONOSPACE }
        measurement.addView(weight)
        measurement.addView(label(22, MUTED).apply { text = "g" }, LinearLayout.LayoutParams(-2, -2).apply {
            marginStart = dp(8)
            bottomMargin = dp(7)
        })
        reading.addView(measurement, row(top = 10))
        weightStatus = label(15, MUTED).apply {
            gravity = Gravity.CENTER
            accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE
        }
        reading.addView(weightStatus, row(top = 6))
        openCalibration = action("进入标定") {
            calibrationOpen = true
            cancelRequested = false
            client.calibration.clearFeedback()
            referenceMass.text.clear()
            render()
        }
        reading.addView(openCalibration, row(top = 18))

        calibrationPanel = panel()
        body.addView(calibrationPanel, row(top = 16))
        calibrationPanel.addView(label(22, INK, bold = true).apply { text = "标定" })
        calibrationStatus = label(15, MUTED).apply { accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE }
        calibrationPanel.addView(calibrationStatus, row(top = 8))
        zero = action("采集空载") { client.send(CalibrationOperation.CAPTURE_ZERO) }
        calibrationPanel.addView(zero, row(top = 14))
        val massLabel = label(15, INK).apply { text = "砝码质量（g）" }
        calibrationPanel.addView(massLabel, row(top = 16))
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
        reference = action("采集砝码并标定") {
            val grams = referenceGram()
            if (grams == null) referenceMass.error = "请输入 1 至 10000 之间的整数"
            else client.send(CalibrationOperation.CAPTURE_REFERENCE, grams)
        }
        calibrationPanel.addView(reference, row(top = 12))
        finish = action("返回称重", primary = false, onClick = ::leaveCalibration)
        calibrationPanel.addView(finish, row(top = 8))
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
        super.onDestroy()
    }

    @Deprecated("Uses the Activity back callback to finish calibration.")
    @Suppress("DEPRECATION")
    override fun onBackPressed() {
        if (calibrationOpen) leaveCalibration() else super.onBackPressed()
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
        search.visibility = if (link in SEARCH_LINKS) View.VISIBLE else View.GONE
        search.updateText(if (link == ScaleLink.LOST) "重新连接" else "搜索电子秤")
        disconnect.visibility = if (selected != null) View.VISIBLE else View.GONE
        disconnect.updateText(if (link == ScaleLink.LOST) "选择其他电子秤" else "断开连接")
        choices.visibility = if (link == ScaleLink.SCANNING || link == ScaleLink.CHOOSING) View.VISIBLE else View.GONE
        renderDevices()

        reading.visibility = if (selected != null) View.VISIBLE else View.GONE
        val frame = client.weight
        source.visibility = if (frame?.source == SampleSource.SIMULATION || selected?.startsWith("Scale-Sim-") == true) {
            View.VISIBLE
        } else View.GONE
        source.updateText("模拟采样")
        val numericChange = weight.updateText(frame?.displayGrams?.toString() ?: "—")
        weightStatus.updateText(when (frame?.status) {
            WeightStatus.VALID -> ""
            WeightStatus.NEEDS_CALIBRATION -> "请先标定"
            WeightStatus.UNAVAILABLE -> "称重数据暂不可用"
            WeightStatus.OVER_RANGE -> "超出量程"
            null -> if (ready) "等待重量数据" else "等待连接"
        })
        if (viewActive && frame != null && frame !== lastFrame) {
            Log.d("ScaleBLE", "weight_view ms=${SystemClock.elapsedRealtime()} seq=${frame.sampleSequence} grams=${frame.displayGrams} changed=$numericChange")
        }
        lastFrame = frame

        val stateOfCalibration = client.calibration
        if (cancelRequested && (stateOfCalibration.result?.status == CalibrationStatus.CANCELED || !ready)) {
            calibrationOpen = false
            cancelRequested = false
        }
        val result = stateOfCalibration.result
        val saved = result?.operation == CalibrationOperation.CAPTURE_REFERENCE && result.status == CalibrationStatus.SUCCEEDED
        openCalibration.visibility = if (ready && !calibrationOpen) View.VISIBLE else View.GONE
        calibrationPanel.visibility = if (calibrationOpen) View.VISIBLE else View.GONE
        if (!calibrationOpen) return

        calibrationStatus.updateText(when {
            cancelRequested -> "正在取消标定…"
            stateOfCalibration.interrupted -> "本次标定已中断，请从采集空载开始"
            !ready -> "连接后取下秤上的物品，再采集空载"
            stateOfCalibration.pending?.operation == CalibrationOperation.CAPTURE_ZERO -> "正在采集空载，请保持秤盘空置"
            stateOfCalibration.pending?.operation == CalibrationOperation.CAPTURE_REFERENCE -> "正在采集砝码并保存，请保持砝码静止"
            saved -> "标定完成，参数已保存"
            result != null && result.status != CalibrationStatus.SUCCEEDED -> calibrationError(result.status, stateOfCalibration.zeroCaptured)
            stateOfCalibration.zeroCaptured -> "空载已记录。放上砝码，再输入砝码质量"
            else -> "取下秤上的物品，等秤盘稳定后采集空载"
        })
        val canSample = client.canWrite && stateOfCalibration.pending == null && !saved
        zero.isEnabled = canSample
        referenceMass.isEnabled = canSample && stateOfCalibration.zeroCaptured
        reference.isEnabled = referenceMass.isEnabled
        val needsCancel = stateOfCalibration.zeroCaptured || stateOfCalibration.pending != null
        finish.isEnabled = !cancelRequested && (!ready || client.canWrite || !needsCancel)
        finish.updateText(if (ready && needsCancel) "取消标定" else "返回称重")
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
            CalibrationStatus.ZERO_REQUIRED -> "请先采集空载"
            CalibrationStatus.SPAN_TOO_SMALL -> "砝码与空载读数差值太小，请核对砝码后重试"
            CalibrationStatus.STORAGE_ERROR -> "参数保存失败，$retry"
            CalibrationStatus.BUSY -> "秤正在处理另一条指令，$retry"
            CalibrationStatus.CANCELED -> "已取消标定"
            else -> "等待采样结果"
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
        bluetoothNotice = null
        if (retry) client.retry() else client.search()
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, results: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, results)
        if (requestCode != BLUETOOTH_PERMISSIONS) return
        if (results.isNotEmpty() && results.all { it == PackageManager.PERMISSION_GRANTED }) {
            requestBluetooth(retryAfterPermission)
        } else {
            bluetoothNotice = "请在系统设置中授予${if (Build.VERSION.SDK_INT >= 31) "附近设备" else "位置"}权限"
            render()
        }
    }

    @Deprecated("Uses the platform Bluetooth enable dialog.")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode != ENABLE_BLUETOOTH) return
        if (resultCode == RESULT_OK) requestBluetooth(retryAfterPermission) else {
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

    private fun shape(fill: Int, radius: Int) = GradientDrawable().apply {
        setColor(fill)
        cornerRadius = dp(radius).toFloat()
    }

    private fun row(top: Int = 0) = LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(top) }

    private fun dp(px: Int): Int = (px * resources.displayMetrics.density + 0.5f).toInt()

    private fun TextView.updateText(value: String): Boolean {
        if (text.toString() == value) return false
        text = value
        return true
    }

    private companion object {
        const val BLUETOOTH_PERMISSIONS = 1
        const val ENABLE_BLUETOOTH = 2
        val SEARCH_LINKS = setOf(ScaleLink.IDLE, ScaleLink.CHOOSING, ScaleLink.LOST)
        val INK = Color.rgb(20, 40, 33)
        val MUTED = Color.rgb(70, 93, 84)
        val ACCENT = Color.rgb(17, 89, 67)
        val PALE = Color.rgb(225, 238, 231)
    }
}
