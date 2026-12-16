package org.analogcircuit.scale

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.bluetooth.le.BluetoothLeScanner
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.ParcelUuid
import android.os.SystemClock
import android.util.Log
import org.analogcircuit.scale.ScaleProtocol.CalibrationOperation
import java.util.UUID

internal enum class ScaleLink { IDLE, SCANNING, CHOOSING, CONNECTING, READY, RECONNECTING, LOST }

internal data class FoundScale(val device: BluetoothDevice, val name: String)

// Owns GATT on the main thread. Binder callbacks hand off a copy of their payloads.
@SuppressLint("MissingPermission")
internal class ScaleBleClient(private val context: Context, private val changed: () -> Unit) {
    private enum class GattStep { DISCOVER, WEIGHT_CCCD, RESULT_CCCD, SNAPSHOT, READY }

    val adapter: BluetoothAdapter? = context.getSystemService(BluetoothManager::class.java)?.adapter
    val calibration = ScaleCalibration()
    val devices: List<FoundScale> get() = found.values.sortedWith(compareBy({ it.name }, { it.device.address }))
    val deviceName: String? get() = selected?.name
    val canWrite: Boolean get() = link == ScaleLink.READY && writeRequestId == null

    var link = ScaleLink.IDLE
        private set
    var weight: ScaleProtocol.WeightFrame? = null
        private set
    var notice: String? = null
        private set

    private val handler = Handler(Looper.getMainLooper())
    private val found = linkedMapOf<String, FoundScale>()
    private var scanner: BluetoothLeScanner? = null
    private var scan: ScanCallback? = null
    private var selected: FoundScale? = null
    private var gatt: BluetoothGatt? = null
    private var step = GattStep.DISCOVER
    private var writeRequestId: Int? = null
    private var foreground = false
    private var disposed = false
    private var reconnect: ReconnectWindow? = null
    private var lastWeightAt = 0L

    fun setForeground(active: Boolean) {
        foreground = active
        if (!active && link == ScaleLink.SCANNING) {
            endScan()
            link = ScaleLink.CHOOSING
            changed()
        }
        if (!active && link == ScaleLink.RECONNECTING) {
            closeGatt()
            manualRetry("连接中断，请重新连接")
        }
    }

    fun search() {
        reconnect = null
        endScan()
        closeGatt()
        selected = null
        calibration.selectNewDevice()
        found.clear()
        val available = bluetooth(null) { adapter?.bluetoothLeScanner }
        if (available == null) {
            link = ScaleLink.IDLE
            notice = "蓝牙扫描暂不可用，请检查蓝牙与权限"
            changed()
            return
        }

        val callback = object : ScanCallback() {
            override fun onScanResult(callbackType: Int, result: ScanResult) {
                handler.post { if (scan === this) addDevice(result) }
            }

            override fun onBatchScanResults(results: MutableList<ScanResult>) {
                handler.post { if (scan === this) results.forEach(::addDevice) }
            }

            override fun onScanFailed(errorCode: Int) {
                handler.post { if (scan === this) finishSearch("扫描失败（$errorCode），请重试") }
            }
        }
        scan = callback
        scanner = available
        link = ScaleLink.SCANNING
        notice = null
        val started = bluetooth(false) {
            val filter = ScanFilter.Builder().setServiceUuid(ParcelUuid(SERVICE)).build()
            val settings = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
            available.startScan(listOf(filter), settings, callback)
            true
        }
        if (!started) {
            finishSearch("无法开始扫描，请检查蓝牙与权限")
            return
        }
        changed()
        handler.postDelayed({
            if (scan === callback) finishSearch(if (found.isEmpty()) "附近未找到电子秤" else null)
        }, 10_000)
    }

    fun connect(device: FoundScale) {
        endScan()
        reconnect = null
        closeGatt()
        selected = device
        calibration.selectNewDevice()
        openGatt()
    }

    fun retry() {
        if (selected == null) return
        reconnect = null
        closeGatt()
        openGatt()
    }

    fun disconnect() {
        reconnect = null
        endScan()
        closeGatt()
        calibration.selectNewDevice()
        selected = null
        found.clear()
        link = ScaleLink.IDLE
        notice = null
        changed()
    }

    fun dispose() {
        disposed = true
        endScan()
        closeGatt()
        handler.removeCallbacksAndMessages(null)
    }

    fun send(operation: CalibrationOperation, grams: Int = 0) {
        val active = gatt ?: return
        if (!canWrite) return
        val characteristic = active.getService(SERVICE)?.getCharacteristic(COMMAND)
        if (characteristic == null) {
            fail(active, "标定指令特征值不可用")
            return
        }
        val request = calibration.begin(operation, grams) ?: return
        writeRequestId = request.id
        if (!writeCommand(active, characteristic, request.encode())) {
            fail(active, "无法发送标定指令")
            return
        }
        changed()
        handler.postDelayed({
            if (gatt !== active) return@postDelayed
            if (writeRequestId == request.id) fail(active, "标定指令写入超时")
            else if (calibration.pending?.id == request.id) fail(active, "标定回执超时")
        }, 13_000)
    }

    private fun addDevice(result: ScanResult) {
        val device = result.device
        val name = result.scanRecord?.deviceName ?: bluetooth(null) { device.name }
            ?: "电子秤 " + device.address.takeLast(5)
        val entry = FoundScale(device, name)
        if (found.put(device.address, entry) != entry) changed()
    }

    private fun finishSearch(message: String?) {
        endScan()
        link = ScaleLink.CHOOSING
        notice = message
        changed()
    }

    private fun endScan() {
        val callback = scan
        val activeScanner = scanner
        scan = null
        scanner = null
        if (callback != null && activeScanner != null) bluetooth(Unit) { activeScanner.stopScan(callback) }
    }

    private fun openGatt() {
        if (disposed) return
        val target = selected ?: return
        val window = reconnect
        val remaining = window?.remaining(now()) ?: 10_000
        if (remaining == 0L || (window != null && !foreground)) {
            manualRetry("自动重连结束")
            return
        }
        val timeout = if (window == null) remaining else remaining.coerceAtMost(3_000)
        link = if (window == null) ScaleLink.CONNECTING else ScaleLink.RECONNECTING
        notice = null
        step = GattStep.DISCOVER
        changed()
        val active = bluetooth(null) { target.device.connectGatt(context, false, callbacks, BluetoothDevice.TRANSPORT_LE) }
        gatt = active
        if (active == null) {
            attemptFailed("无法启动蓝牙连接")
            return
        }
        handler.postDelayed({
            if (gatt === active && step != GattStep.READY) fail(active, "连接超时")
        }, timeout)
    }

    private fun fail(active: BluetoothGatt, message: String) {
        if (gatt !== active || disposed) return
        if (link == ScaleLink.READY && foreground) reconnect = ReconnectWindow(now())
        closeGatt()
        calibration.linkLost()
        attemptFailed(message)
    }

    private fun attemptFailed(message: String) {
        val window = reconnect
        val remaining = window?.remaining(now()) ?: 0
        if (window == null || remaining == 0L || !foreground) {
            manualRetry(message)
            return
        }
        link = ScaleLink.RECONNECTING
        notice = null
        changed()
        handler.postDelayed({
            if (reconnect === window && gatt == null) openGatt()
        }, remaining.coerceAtMost(650))
    }

    private fun manualRetry(message: String) {
        reconnect = null
        link = ScaleLink.LOST
        notice = message
        changed()
    }

    private fun closeGatt() {
        val previous = gatt
        gatt = null
        weight = null
        writeRequestId = null
        handler.removeCallbacks(watchWeight)
        if (previous != null) {
            bluetooth(Unit) { previous.disconnect() }
            bluetooth(Unit) { previous.close() }
        }
    }

    private val watchWeight = Runnable {
        if (link == ScaleLink.READY && now() - lastWeightAt >= 1000L && weight != null) {
            weight = null
            changed()
        }
    }

    private val callbacks = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(active: BluetoothGatt, status: Int, newState: Int) {
            handler.post {
                if (gatt !== active) return@post
                Log.d(TAG, "connection ms=${now()} status=$status state=$newState")
                if (status != BluetoothGatt.GATT_SUCCESS || newState == BluetoothProfile.STATE_DISCONNECTED) {
                    fail(active, "连接中断（$status）")
                } else if (newState == BluetoothProfile.STATE_CONNECTED && !bluetooth(false) { active.discoverServices() }) {
                    fail(active, "无法搜索秤的蓝牙服务")
                }
            }
        }

        override fun onServicesDiscovered(active: BluetoothGatt, status: Int) {
            handler.post {
                if (gatt !== active || step != GattStep.DISCOVER) return@post
                val service = active.getService(SERVICE)
                val weights = service?.getCharacteristic(WEIGHT)
                val results = service?.getCharacteristic(RESULT)
                val commands = service?.getCharacteristic(COMMAND)
                if (status != BluetoothGatt.GATT_SUCCESS || weights == null ||
                    !hasProperty(weights, BluetoothGattCharacteristic.PROPERTY_NOTIFY) ||
                    !hasProperty(results, BluetoothGattCharacteristic.PROPERTY_INDICATE) ||
                    !hasProperty(results, BluetoothGattCharacteristic.PROPERTY_READ) ||
                    !hasProperty(commands, BluetoothGattCharacteristic.PROPERTY_WRITE)
                ) {
                    fail(active, "设备的称重服务不完整")
                    return@post
                }
                step = GattStep.WEIGHT_CCCD
                if (!subscribe(active, weights, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)) fail(active, "无法订阅重量")
            }
        }

        override fun onDescriptorWrite(active: BluetoothGatt, descriptor: BluetoothGattDescriptor, status: Int) {
            handler.post {
                if (gatt !== active || descriptor.uuid != CCCD) return@post
                val expected = when (step) {
                    GattStep.WEIGHT_CCCD -> WEIGHT
                    GattStep.RESULT_CCCD -> RESULT
                    else -> return@post
                }
                if (descriptor.characteristic.uuid != expected) return@post
                if (status != BluetoothGatt.GATT_SUCCESS) {
                    fail(active, "蓝牙订阅失败（$status）")
                    return@post
                }
                val result = active.getService(SERVICE)?.getCharacteristic(RESULT)
                if (result == null) {
                    fail(active, "标定回执特征值不可用")
                    return@post
                }
                if (step == GattStep.WEIGHT_CCCD) {
                    step = GattStep.RESULT_CCCD
                    if (!subscribe(active, result, BluetoothGattDescriptor.ENABLE_INDICATION_VALUE)) fail(active, "无法订阅标定回执")
                } else {
                    step = GattStep.SNAPSHOT
                    if (!bluetooth(false) { active.readCharacteristic(result) }) fail(active, "无法读取标定状态")
                }
            }
        }

        override fun onCharacteristicRead(
            active: BluetoothGatt, characteristic: BluetoothGattCharacteristic, value: ByteArray, status: Int,
        ) = readSnapshot(active, characteristic.uuid, value.copyOf(), status)

        @Deprecated("Used for Android 8 through 12L")
        @Suppress("DEPRECATION")
        override fun onCharacteristicRead(active: BluetoothGatt, characteristic: BluetoothGattCharacteristic, status: Int) =
            readSnapshot(active, characteristic.uuid, characteristic.value?.copyOf(), status)

        override fun onCharacteristicChanged(
            active: BluetoothGatt, characteristic: BluetoothGattCharacteristic, value: ByteArray,
        ) = receive(active, characteristic.uuid, value.copyOf())

        @Deprecated("Used for Android 8 through 12L")
        @Suppress("DEPRECATION")
        override fun onCharacteristicChanged(active: BluetoothGatt, characteristic: BluetoothGattCharacteristic) {
            characteristic.value?.copyOf()?.let { receive(active, characteristic.uuid, it) }
        }

        override fun onCharacteristicWrite(active: BluetoothGatt, characteristic: BluetoothGattCharacteristic, status: Int) {
            handler.post {
                if (gatt !== active || characteristic.uuid != COMMAND || writeRequestId == null) return@post
                writeRequestId = null
                if (status == BluetoothGatt.GATT_SUCCESS) changed() else fail(active, "标定指令写入失败（$status）")
            }
        }
    }

    private fun readSnapshot(active: BluetoothGatt, uuid: UUID, bytes: ByteArray?, status: Int) {
        handler.post {
            if (gatt !== active || step != GattStep.SNAPSHOT || uuid != RESULT) return@post
            val snapshot = bytes?.let(ScaleProtocol::decodeCalibrationResult)
            if (status != BluetoothGatt.GATT_SUCCESS || snapshot == null || !calibration.applySnapshot(snapshot)) {
                fail(active, "标定状态报文无效")
                return@post
            }
            val window = reconnect
            if (window != null && window.remaining(now()) == 0L) {
                fail(active, "自动重连超时")
                return@post
            }
            step = GattStep.READY
            reconnect = null
            weight = null
            link = ScaleLink.READY
            Log.d(TAG, "calibration_snapshot saved=${snapshot.hasCalibration} revision=${snapshot.revision} zero=${snapshot.zeroCaptured}")
            changed()
        }
    }

    private fun receive(active: BluetoothGatt, uuid: UUID, bytes: ByteArray) {
        handler.post {
            if (gatt !== active || link != ScaleLink.READY) return@post
            when (uuid) {
                WEIGHT -> {
                    val frame = ScaleProtocol.decodeWeight(bytes) ?: return@post
                    lastWeightAt = now()
                    weight = frame
                    handler.removeCallbacks(watchWeight)
                    handler.postDelayed(watchWeight, 1000)
                    Log.d(TAG, "weight_frame ms=$lastWeightAt seq=${frame.sampleSequence} status=${frame.status.code}")
                    changed()
                }
                RESULT -> {
                    val result = ScaleProtocol.decodeCalibrationResult(bytes) ?: return@post
                    if (calibration.applyResult(result)) {
                        Log.d(TAG, "calibration_result id=${result.requestId} operation=${result.operation} status=${result.status} revision=${result.revision}")
                        changed()
                    }
                }
            }
        }
    }

    @Suppress("DEPRECATION")
    private fun subscribe(active: BluetoothGatt, characteristic: BluetoothGattCharacteristic, value: ByteArray): Boolean =
        bluetooth(false) {
            val descriptor = characteristic.getDescriptor(CCCD) ?: return@bluetooth false
            if (!active.setCharacteristicNotification(characteristic, true)) return@bluetooth false
            if (Build.VERSION.SDK_INT >= 33) {
                active.writeDescriptor(descriptor, value) == BluetoothStatusCodes.SUCCESS
            } else {
                descriptor.value = value
                active.writeDescriptor(descriptor)
            }
        }

    @Suppress("DEPRECATION")
    private fun writeCommand(active: BluetoothGatt, characteristic: BluetoothGattCharacteristic, data: ByteArray): Boolean =
        bluetooth(false) {
            val type = BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
            if (Build.VERSION.SDK_INT >= 33) {
                active.writeCharacteristic(characteristic, data, type) == BluetoothStatusCodes.SUCCESS
            } else {
                characteristic.writeType = type
                characteristic.value = data
                active.writeCharacteristic(characteristic)
            }
        }

    private fun hasProperty(characteristic: BluetoothGattCharacteristic?, property: Int): Boolean =
        characteristic != null && characteristic.properties and property != 0

    private fun now(): Long = SystemClock.elapsedRealtime()

    private inline fun <T> bluetooth(fallback: T, operation: () -> T): T =
        try {
            operation()
        } catch (_: SecurityException) {
            fallback
        } catch (_: IllegalStateException) {
            fallback
        }

    private companion object {
        const val TAG = "ScaleBLE"
        val SERVICE: UUID = UUID.fromString(ScaleProtocol.SERVICE_UUID)
        val WEIGHT: UUID = UUID.fromString(ScaleProtocol.WEIGHT_UUID)
        val COMMAND: UUID = UUID.fromString(ScaleProtocol.CALIBRATION_COMMAND_UUID)
        val RESULT: UUID = UUID.fromString(ScaleProtocol.CALIBRATION_RESULT_UUID)
        val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
    }
}
