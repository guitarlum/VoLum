package com.volum.core

/**
 * Shared ID derivation, filename hygiene, and SAF import mapping used by both
 * [Reducer] and the Android importer so resolver keys always match library IDs.
 */
object CustomIds {
    fun irId(name: String, bytes: Int): String = "ir:$name:$bytes"

    const val MAX_CUSTOM_PEDALS: Int = 64
    const val FIRST_CUSTOM_PEDAL_INDEX: Int = 64

    data class CopiedImportFile(
        val storedName: String,
        val absolutePath: String,
        val bytes: Int,
        val valid: Boolean,
    )

    data class ImportPlan(
        val pickedFiles: List<PickedFile>,
        val irPaths: Map<String, String>,
        val pedalPaths: Map<Int, String>,
        val ampFilePaths: Map<String, String>,
    )

    /** Computes the exact pedal indices [Reducer] will assign to [validCount] newly imported pedals. */
    fun nextCustomPedalIndices(existing: List<Pedal>, validCount: Int): List<Int> {
        val existingCustom = existing.filter { it.custom }
        var count = existingCustom.size
        var maxIdx = existingCustom.maxOfOrNull { it.index } ?: (FIRST_CUSTOM_PEDAL_INDEX - 1)
        val out = mutableListOf<Int>()
        repeat(validCount) {
            if (count >= MAX_CUSTOM_PEDALS) return@repeat
            maxIdx += 1
            count += 1
            out += maxIdx
        }
        return out
    }

    /**
     * Pure mapping from copied SAF files to the exact [PickedFile] list dispatched to [Reducer]
     * and the exact resolver path maps registered in `RigAssetResolver`.
     */
    fun planImportedFiles(
        kind: PickKind,
        copied: List<CopiedImportFile>,
        existingPedals: List<Pedal>,
    ): ImportPlan {
        val picked = mutableListOf<PickedFile>()
        val irPaths = linkedMapOf<String, String>()
        val pedalPaths = linkedMapOf<Int, String>()
        val ampPaths = linkedMapOf<String, String>()
        val validPedals = mutableListOf<CopiedImportFile>()

        for (item in copied) {
            picked += PickedFile(name = item.storedName, bytes = item.bytes, valid = item.valid)
            if (!item.valid || item.bytes <= 0) continue
            when (kind) {
                PickKind.NAM_AMP_FILES -> ampPaths[item.storedName] = item.absolutePath
                PickKind.IR_FILES -> irPaths[irId(item.storedName, item.bytes)] = item.absolutePath
                PickKind.PEDAL_FILES -> validPedals += item
                PickKind.PACK_OPEN, PickKind.PACK_SAVE -> Unit
            }
        }

        if (kind == PickKind.PEDAL_FILES && validPedals.isNotEmpty()) {
            val indices = nextCustomPedalIndices(existingPedals, validPedals.size)
            indices.forEachIndexed { i, pedalIndex ->
                pedalPaths[pedalIndex] = validPedals[i].absolutePath
            }
        }
        return ImportPlan(picked, irPaths, pedalPaths, ampPaths)
    }

    /** Strips path traversal and unsafe characters from a SAF display name. */
    fun sanitizeImportFileName(raw: String?, fallbackStem: String = "imported"): String {
        val leaf = raw?.substringAfterLast('/')?.substringAfterLast('\\')?.trim().orEmpty()
        val safe = leaf.replace(Regex("[^A-Za-z0-9._ -]"), "_").trim('.', ' ')
        return safe.ifEmpty { fallbackStem }
    }
}
