package com.volum.core

/**
 * Shared ID derivation and filename hygiene used by both [Reducer] and the Android
 * SAF importer so resolver keys always match library IDs.
 */
object CustomIds {
    fun irId(name: String, bytes: Int): String = "ir:$name:$bytes"

    const val MAX_CUSTOM_PEDALS: Int = 64
    const val FIRST_CUSTOM_PEDAL_INDEX: Int = 64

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

    /** Strips path traversal and unsafe characters from a SAF display name. */
    fun sanitizeImportFileName(raw: String?, fallbackStem: String = "imported"): String {
        val leaf = raw?.substringAfterLast('/')?.substringAfterLast('\\')?.trim().orEmpty()
        val safe = leaf.replace(Regex("[^A-Za-z0-9._ -]"), "_").trim('.', ' ')
        return safe.ifEmpty { fallbackStem }
    }
}
