package org.analogcircuit.scale

import org.analogcircuit.scale.ScaleProtocol.RecipeAlertState
import kotlin.math.max
import kotlin.math.roundToInt

internal data class RecipeStep(val name: String, val targetGrams: Int)

internal data class RecipePreset(val title: String, val steps: List<RecipeStep>)

internal data class RecipeStepStatus(
    val stepIndex: Int,
    val totalSteps: Int,
    val step: RecipeStep,
    val currentGrams: Int,
    val remainingGrams: Int,
    val progressPercent: Int,
    val state: RecipeAlertState,
)

internal class ScaleRecipeSession {
    var active: Boolean = false
        private set
    var presetIndex: Int = 0
        private set
    var steps: List<RecipeStep> = PRESETS[0].steps
        private set
    var stepIndex: Int = 0
        private set

    val currentStep: RecipeStep?
        get() = if (active && stepIndex in steps.indices) steps[stepIndex] else null

    val hasNextStep: Boolean
        get() = active && stepIndex + 1 < steps.size

    fun selectPreset(index: Int) {
        if (index !in PRESETS.indices) return
        presetIndex = index
        steps = PRESETS[index].steps
        stepIndex = 0
        active = false
    }

    fun setCustomSteps(custom: List<RecipeStep>) {
        val valid = custom.filter { it.name.isNotBlank() && it.targetGrams in 1..10_000 }
        if (valid.isEmpty()) return
        steps = valid
        stepIndex = 0
        active = false
    }

    fun start(): RecipeStep? {
        if (steps.isEmpty()) return null
        stepIndex = 0
        active = true
        return currentStep
    }

    fun nextStep(): RecipeStep? {
        if (!active) return start()
        if (stepIndex + 1 >= steps.size) {
            active = false
            return null
        }
        stepIndex += 1
        return currentStep
    }

    fun stop() {
        active = false
        stepIndex = 0
    }

    fun evaluate(currentGrams: Int?, activeStepGrams: Int): RecipeStepStatus? {
        val step = currentStep ?: return null
        val cur = currentGrams ?: 0
        val target = step.targetGrams
        val tol = if (activeStepGrams <= 1) 2 else 5
        val approachMin = max(target - 20, (target * 90) / 100)
        val state = when {
            cur > target + tol -> RecipeAlertState.OVER_TARGET
            cur >= target - tol -> RecipeAlertState.REACHED
            cur >= approachMin -> RecipeAlertState.APPROACHING
            else -> RecipeAlertState.BELOW
        }
        val pct = if (target > 0) ((cur.toDouble() / target.toDouble()) * 100.0).roundToInt().coerceIn(0, 150) else 0
        return RecipeStepStatus(
            stepIndex = stepIndex,
            totalSteps = steps.size,
            step = step,
            currentGrams = cur,
            remainingGrams = target - cur,
            progressPercent = pct,
            state = state,
        )
    }

    companion object {
        val PRESETS = listOf(
            RecipePreset(
                "烘焙 3 步",
                listOf(RecipeStep("低筋面粉", 200), RecipeStep("细砂糖", 50), RecipeStep("牛奶", 150)),
            ),
            RecipePreset(
                "手冲咖啡",
                listOf(RecipeStep("咖啡豆", 18), RecipeStep("闷蒸注水", 36), RecipeStep("总注水量", 270)),
            ),
            RecipePreset(
                "实验配料",
                listOf(RecipeStep("料 A", 100), RecipeStep("料 B", 300), RecipeStep("料 C", 500)),
            ),
        )
    }
}

internal data class WeightStatsSnapshot(
    val count: Int,
    val minGrams: Int,
    val maxGrams: Int,
    val avgGrams: Double,
    val peakToPeakGrams: Int,
)

internal class WeightWindowStats(private val capacity: Int = 300) {
    private val buffer = ArrayDeque<Int>(capacity)

    fun add(grams: Int) {
        if (buffer.size >= capacity) {
            buffer.removeFirst()
        }
        buffer.addLast(grams)
    }

    fun clear() {
        buffer.clear()
    }

    fun samples(): List<Int> = buffer.toList()

    fun snapshot(): WeightStatsSnapshot? {
        if (buffer.isEmpty()) return null
        var minV = Int.MAX_VALUE
        var maxV = Int.MIN_VALUE
        var sum = 0L
        for (v in buffer) {
            if (v < minV) minV = v
            if (v > maxV) maxV = v
            sum += v
        }
        return WeightStatsSnapshot(
            count = buffer.size,
            minGrams = minV,
            maxGrams = maxV,
            avgGrams = sum.toDouble() / buffer.size.toDouble(),
            peakToPeakGrams = maxV - minV,
        )
    }
}
