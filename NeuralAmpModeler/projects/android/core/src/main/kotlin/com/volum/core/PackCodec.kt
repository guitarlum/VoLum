package com.volum.core

import com.volum.core.AppStateCodec.asArr
import com.volum.core.AppStateCodec.asObj
import com.volum.core.AppStateCodec.bool
import com.volum.core.AppStateCodec.dbl
import com.volum.core.AppStateCodec.int
import com.volum.core.AppStateCodec.str

/**
 * Real VoLum Pack export/import codec used in production Android builds instead of
 * `FakeEngine.packPreview`. Serializes user presets, MIDI sound assignments, and
 * machine settings as `"volum-pack-v1"` JSON.
 */
object PackCodec {
    const val FORMAT = "volum-pack-v1"

    data class DecodedPack(
        val everything: Boolean,
        val presets: List<Preset>,
        val sounds: Map<Int, Sound>,
        val signal: SignalSettings?,
        val midi: MidiSettings?,
    )

    fun encodePack(state: VoLumState): String {
        val scope = state.packExport.scope
        val presets = when (scope) {
            ExportScope.EVERYTHING -> state.library.presets.filter { !it.factory }
            ExportScope.SOUNDS -> state.library.presets.filter { !it.factory && it.id in state.packExport.ticked }
            ExportScope.AMP -> state.library.presets.filter { !it.factory && it.ampId == state.packExport.ampId }
        }
        val payload = linkedMapOf<String, Any?>(
            "format" to FORMAT,
            "everything" to (scope == ExportScope.EVERYTHING),
            "presets" to presets.map { AppStateCodec.encodePreset(it) },
            "sounds" to if (scope == ExportScope.EVERYTHING) {
                state.library.sounds.entries.associate { (k, v) -> k.toString() to mapOf("ampId" to v.ampId, "presetId" to v.presetId) }
            } else emptyMap<String, Any?>(),
            "signal" to if (scope == ExportScope.EVERYTHING) mapOf(
                "calibrationDbu" to state.signal.calibrationDbu,
                "calibrate" to state.signal.calibrate,
                "outputMode" to state.signal.outputMode,
                "lite" to state.signal.lite,
                "animateArt" to state.signal.animateArt,
            ) else null,
            "midi" to if (scope == ExportScope.EVERYTHING) mapOf(
                "channel" to state.midi.channel,
                "lastOneChannel" to state.midi.lastOneChannel,
                "recallCc" to state.midi.recallCc,
                "bank" to state.midi.bank,
            ) else null,
        )
        return MiniJson.stringify(payload)
    }

    fun previewPack(state: VoLumState, fileName: String, json: String): Pair<PackImportState, DecodedPack?> {
        val parsed = runCatching { MiniJson.parse(json).asObj() }.getOrNull()
        if (parsed == null || parsed.str("format") != FORMAT) {
            return PackImportState(name = fileName, damaged = true) to null
        }

        val everything = parsed.bool("everything") ?: false
        val presets = parsed["presets"].asArr()?.mapNotNull { AppStateCodec.decodePreset(it.asObj()) }.orEmpty()
        val sounds = parsed["sounds"].asObj()?.mapNotNull { (k, v) ->
            val prog = k.toIntOrNull()?.takeIf { it in 0..127 } ?: return@mapNotNull null
            val m = v.asObj() ?: return@mapNotNull null
            val aId = m.str("ampId") ?: return@mapNotNull null
            val pId = m.str("presetId") ?: return@mapNotNull null
            prog to Sound(aId, pId)
        }?.toMap().orEmpty()

        val sigObj = parsed["signal"].asObj()
        val signal = sigObj?.let {
            state.signal.copy(
                calibrationDbu = (it.dbl("calibrationDbu") ?: state.signal.calibrationDbu).coerceIn(-60.0, 60.0),
                calibrate = it.bool("calibrate") ?: state.signal.calibrate,
                outputMode = (it.int("outputMode") ?: state.signal.outputMode).coerceIn(0, 2),
                lite = it.bool("lite") ?: state.signal.lite,
                animateArt = it.bool("animateArt") ?: state.signal.animateArt,
            )
        }
        val midiObj = parsed["midi"].asObj()
        val midi = midiObj?.let {
            state.midi.copy(
                channel = (it.int("channel") ?: state.midi.channel).coerceIn(0, 16),
                lastOneChannel = (it.int("lastOneChannel") ?: state.midi.lastOneChannel).coerceIn(1, 16),
                recallCc = (it.int("recallCc") ?: state.midi.recallCc).coerceIn(0, 119),
                bank = (it.int("bank") ?: state.midi.bank).coerceIn(0, 15),
            )
        }

        val rows = presets.map { p ->
            val existing = state.library.preset(p.id)
            val outcome = when {
                state.library.amp(p.ampId) == null -> PackOutcome.SKIP
                existing?.factory == true -> PackOutcome.SKIP
                existing != null -> PackOutcome.REPLACE
                else -> PackOutcome.ADD
            }
            PackRow(id = p.id, name = p.name, kind = "preset", outcome = outcome, ticked = outcome != PackOutcome.SKIP)
        }
        val preview = PackImportState(name = fileName, everything = everything, rows = rows)
        return preview to DecodedPack(everything, presets, sounds, signal, midi)
    }

    fun applyImport(state: VoLumState, pack: DecodedPack): VoLumState {
        val pi = state.packImport ?: return state
        if (pi.damaged || pi.refused || pi.imported) return state

        var lib = state.library.copy(packBackups = state.library.packBackups + 1)
        if (pi.merge == MergeMode.RESET) {
            lib = lib.copy(presets = lib.presets.filter { it.factory })
        }

        val tickedIds = pi.rows
            .filter { it.ticked && it.outcome != PackOutcome.SKIP && !(pi.merge == MergeMode.ADD && it.outcome == PackOutcome.REPLACE) }
            .map { it.id }
            .toSet()

        pack.presets.filter { it.id in tickedIds }.forEach { preset ->
            lib = if (lib.presets.any { it.id == preset.id }) {
                lib.copy(presets = lib.presets.map { if (it.id == preset.id) preset else it })
            } else {
                lib.copy(presets = lib.presets + preset)
            }
        }

        if (pack.everything && pack.sounds.isNotEmpty()) {
            val validSounds = pack.sounds.filterValues { s -> lib.preset(s.presetId) != null && lib.amp(s.ampId) != null }
            lib = if (pi.merge == MergeMode.RESET) {
                lib.copy(sounds = validSounds, live = lib.live?.takeIf { it in validSounds })
            } else {
                lib.copy(sounds = lib.sounds + validSounds)
            }
        }

        var next = state.copy(library = lib, packImport = pi.copy(imported = true))
        if (pi.restoreMachine && pack.everything) {
            if (pack.signal != null) next = next.copy(signal = pack.signal)
            if (pack.midi != null) next = next.copy(midi = pack.midi)
        }
        val poppedOverlays = if (next.ui.top is Overlay.PackImport) next.ui.overlays.dropLast(1) else next.ui.overlays
        return next.copy(ui = next.ui.copy(overlays = poppedOverlays, banner = Banner(BannerKind.INFO, "Pack imported.")))
    }
}
