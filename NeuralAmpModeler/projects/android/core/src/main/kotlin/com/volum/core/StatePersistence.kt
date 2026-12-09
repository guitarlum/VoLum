package com.volum.core

/**
 * Pure-Kotlin zero-dependency JSON parser and writer for state persistence and Packs.
 * Shared across JVM unit tests and Android production code.
 */
object MiniJson {
    fun stringify(value: Any?): String = buildString { writeValue(this, value) }

    private fun writeValue(sb: StringBuilder, value: Any?) {
        when (value) {
            null -> sb.append("null")
            is Boolean -> sb.append(if (value) "true" else "false")
            is Int -> sb.append(value)
            is Long -> sb.append(value)
            is Double -> sb.append(if (value.isFinite()) value.toString() else "0.0")
            is Float -> sb.append(if (value.isFinite()) value.toString() else "0.0")
            is String -> writeString(sb, value)
            is List<*> -> {
                sb.append('[')
                value.forEachIndexed { i, item ->
                    if (i > 0) sb.append(',')
                    writeValue(sb, item)
                }
                sb.append(']')
            }
            is Map<*, *> -> {
                sb.append('{')
                var first = true
                value.forEach { (k, v) ->
                    if (!first) sb.append(',')
                    first = false
                    writeString(sb, k.toString())
                    sb.append(':')
                    writeValue(sb, v)
                }
                sb.append('}')
            }
            else -> writeString(sb, value.toString())
        }
    }

    private fun writeString(sb: StringBuilder, s: String) {
        sb.append('"')
        for (ch in s) {
            when (ch) {
                '"' -> sb.append("\\\"")
                '\\' -> sb.append("\\\\")
                '\b' -> sb.append("\\b")
                '\u000C' -> sb.append("\\f")
                '\n' -> sb.append("\\n")
                '\r' -> sb.append("\\r")
                '\t' -> sb.append("\\t")
                else -> if (ch.code < 0x20) {
                    sb.append("\\u").append(ch.code.toString(16).padStart(4, '0'))
                } else {
                    sb.append(ch)
                }
            }
        }
        sb.append('"')
    }

    fun parse(text: String): Any? {
        val p = Parser(text)
        val result = p.parseValue()
        p.skipWs()
        if (!p.eof()) throw IllegalArgumentException("Trailing JSON content at ${p.pos}")
        return result
    }

    private class Parser(private val s: String) {
        var pos = 0
        fun eof(): Boolean = pos >= s.length
        fun skipWs() {
            while (pos < s.length && s[pos].isWhitespace()) pos++
        }

        fun parseValue(): Any? {
            skipWs()
            if (eof()) throw IllegalArgumentException("Unexpected end of JSON")
            return when (val c = s[pos]) {
                '{' -> parseObject()
                '[' -> parseArray()
                '"' -> parseString()
                't' -> consume("true", true)
                'f' -> consume("false", false)
                'n' -> consume("null", null)
                '-', in '0'..'9' -> parseNumber()
                else -> throw IllegalArgumentException("Unexpected char '$c' at $pos")
            }
        }

        private fun <T> consume(lit: String, value: T): T {
            if (!s.startsWith(lit, pos)) throw IllegalArgumentException("Expected '$lit' at $pos")
            pos += lit.length
            return value
        }

        private fun parseObject(): Map<String, Any?> {
            pos++ // '{'
            val map = LinkedHashMap<String, Any?>()
            skipWs()
            if (!eof() && s[pos] == '}') {
                pos++
                return map
            }
            while (true) {
                skipWs()
                if (eof() || s[pos] != '"') throw IllegalArgumentException("Expected object key at $pos")
                val key = parseString()
                skipWs()
                if (eof() || s[pos] != ':') throw IllegalArgumentException("Expected ':' at $pos")
                pos++
                map[key] = parseValue()
                skipWs()
                if (eof()) throw IllegalArgumentException("Unterminated object")
                when (s[pos]) {
                    ',' -> pos++
                    '}' -> {
                        pos++
                        return map
                    }
                    else -> throw IllegalArgumentException("Expected ',' or '}' at $pos")
                }
            }
        }

        private fun parseArray(): List<Any?> {
            pos++ // '['
            val list = ArrayList<Any?>()
            skipWs()
            if (!eof() && s[pos] == ']') {
                pos++
                return list
            }
            while (true) {
                list.add(parseValue())
                skipWs()
                if (eof()) throw IllegalArgumentException("Unterminated array")
                when (s[pos]) {
                    ',' -> pos++
                    ']' -> {
                        pos++
                        return list
                    }
                    else -> throw IllegalArgumentException("Expected ',' or ']' at $pos")
                }
            }
        }

        private fun parseString(): String {
            pos++ // '"'
            val sb = StringBuilder()
            while (pos < s.length) {
                val c = s[pos++]
                if (c == '"') return sb.toString()
                if (c == '\\') {
                    if (eof()) throw IllegalArgumentException("Unterminated escape")
                    when (val esc = s[pos++]) {
                        '"' -> sb.append('"')
                        '\\' -> sb.append('\\')
                        '/' -> sb.append('/')
                        'b' -> sb.append('\b')
                        'f' -> sb.append('\u000C')
                        'n' -> sb.append('\n')
                        'r' -> sb.append('\r')
                        't' -> sb.append('\t')
                        'u' -> {
                            if (pos + 4 > s.length) throw IllegalArgumentException("Bad unicode escape")
                            val hex = s.substring(pos, pos + 4)
                            sb.append(hex.toInt(16).toChar())
                            pos += 4
                        }
                        else -> throw IllegalArgumentException("Bad escape '\\$esc'")
                    }
                } else {
                    sb.append(c)
                }
            }
            throw IllegalArgumentException("Unterminated string")
        }

        private fun parseNumber(): Double {
            val start = pos
            if (s[pos] == '-') pos++
            while (pos < s.length && s[pos].isDigit()) pos++
            if (pos < s.length && s[pos] == '.') {
                pos++
                while (pos < s.length && s[pos].isDigit()) pos++
            }
            if (pos < s.length && (s[pos] == 'e' || s[pos] == 'E')) {
                pos++
                if (pos < s.length && (s[pos] == '+' || s[pos] == '-')) pos++
                while (pos < s.length && s[pos].isDigit()) pos++
            }
            return s.substring(start, pos).toDouble()
        }
    }
}

data class CustomFilePaths(
    val irPaths: Map<String, String> = emptyMap(),
    val pedalPaths: Map<Int, String> = emptyMap(),
    val ampFilePaths: Map<String, String> = emptyMap(),
)

/**
 * Serializes and restores user-authored VoLum state + custom file path mappings across
 * Activity recreation and Android process death.
 */
object AppStateCodec {
    private const val VERSION = 1

    fun encode(state: VoLumState, customPaths: CustomFilePaths = CustomFilePaths()): String {
        val root = linkedMapOf<String, Any?>(
            "version" to VERSION,
            "ampId" to state.ampId,
            "rigs" to state.rigs.mapValues { (_, rig) -> encodeRig(rig) },
            "customAmps" to state.library.amps.filter { it.custom }.map { encodeAmp(it) },
            "userPresets" to state.library.presets.filter { !it.factory }.map { encodePreset(it) },
            "irs" to state.library.irs.map { encodeIr(it) },
            "customPedals" to state.library.pedals.filter { it.custom }.map { mapOf("index" to it.index, "name" to it.name) },
            "sounds" to state.library.sounds.entries.associate { (k, v) -> k.toString() to mapOf("ampId" to v.ampId, "presetId" to v.presetId) },
            "live" to state.library.live,
            "signal" to mapOf(
                "calibrationDbu" to state.signal.calibrationDbu,
                "calibrate" to state.signal.calibrate,
                "outputMode" to state.signal.outputMode,
                "lite" to state.signal.lite,
                "animateArt" to state.signal.animateArt,
            ),
            "midi" to mapOf(
                "channel" to state.midi.channel,
                "lastOneChannel" to state.midi.lastOneChannel,
                "recallCc" to state.midi.recallCc,
                "bank" to state.midi.bank,
            ),
            "metronome" to mapOf(
                "bpm" to state.metronome.bpm,
                "volume" to state.metronome.volume,
                "sig" to state.metronome.sig.name,
            ),
            "audio" to mapOf(
                "inputId" to state.audio.inputId,
                "outputId" to state.audio.outputId,
                "inputChannel" to state.audio.inputChannel,
                "sampleRate" to state.audio.sampleRate,
                "bufferFrames" to state.audio.bufferFrames,
                "midiDeviceId" to state.audio.midiDeviceId,
            ),
            "updateAuto" to state.update.auto,
            "customPaths" to mapOf(
                "irs" to customPaths.irPaths,
                "pedals" to customPaths.pedalPaths.entries.associate { (k, v) -> k.toString() to v },
                "ampFiles" to customPaths.ampFilePaths,
            ),
        )
        return MiniJson.stringify(root)
    }

    fun decode(
        json: String,
        base: VoLumState,
        fileExists: (String) -> Boolean = { true },
    ): Pair<VoLumState, CustomFilePaths>? = runCatching {
        val root = MiniJson.parse(json).asObj() ?: return null
        if (root.int("version") != VERSION) return null

        val cpObj = root["customPaths"].asObj()
        val irPaths = cpObj?.get("irs").asObj()?.mapNotNull { (k, v) ->
            val p = v as? String
            if (p != null && fileExists(p)) k to p else null
        }?.toMap().orEmpty()
        val pedalPaths = cpObj?.get("pedals").asObj()?.mapNotNull { (k, v) ->
            val idx = k.toIntOrNull()
            val p = v as? String
            if (idx != null && p != null && fileExists(p)) idx to p else null
        }?.toMap().orEmpty()
        val ampFilePaths = cpObj?.get("ampFiles").asObj()?.mapNotNull { (k, v) ->
            val p = v as? String
            if (p != null && fileExists(p)) k to p else null
        }?.toMap().orEmpty()
        val paths = CustomFilePaths(irPaths, pedalPaths, ampFilePaths)

        val customAmps = root["customAmps"].asArr()?.mapNotNull { decodeAmp(it.asObj()) }.orEmpty()
        val amps = base.library.amps.filter { !it.custom } + customAmps

        val userPresets = root["userPresets"].asArr()?.mapNotNull { decodePreset(it.asObj()) }.orEmpty()
        val presets = base.library.presets.filter { it.factory } + userPresets

        val decodedIrs = root["irs"].asArr()?.mapNotNull { decodeIr(it.asObj()) }.orEmpty()
        val decodedIrIds = decodedIrs.map { it.id }.toSet()
        val irs = base.library.irs.filter { it.id !in decodedIrIds } + decodedIrs
        val customPedals = root["customPedals"].asArr()?.mapNotNull { obj ->
            val m = obj.asObj() ?: return@mapNotNull null
            val idx = m.int("index") ?: return@mapNotNull null
            val name = m.str("name") ?: return@mapNotNull null
            Pedal(idx, name, custom = true)
        }.orEmpty()
        val pedals = base.library.pedals.filter { !it.custom } + customPedals

        val sounds = root["sounds"].asObj()?.mapNotNull { (k, v) ->
            val prog = k.toIntOrNull()?.takeIf { it in 0..127 } ?: return@mapNotNull null
            val m = v.asObj() ?: return@mapNotNull null
            val aId = m.str("ampId") ?: return@mapNotNull null
            val pId = m.str("presetId") ?: return@mapNotNull null
            prog to Sound(aId, pId)
        }?.toMap() ?: base.library.sounds
        val live = root.int("live")?.takeIf { it in sounds }

        val lib = base.library.copy(
            amps = amps,
            presets = presets,
            irs = irs,
            pedals = pedals,
            sounds = sounds,
            live = live,
        )

        val decodedRigs = root["rigs"].asObj()?.mapNotNull { (k, v) ->
            val rig = decodeRig(v.asObj()) ?: return@mapNotNull null
            k to rig
        }?.toMap().orEmpty()
        val rigs = base.rigs + decodedRigs
        val ampId = root.str("ampId")?.takeIf { lib.amp(it) != null } ?: base.ampId

        val sigObj = root["signal"].asObj()
        val signal = if (sigObj != null) {
            base.signal.copy(
                calibrationDbu = (sigObj.dbl("calibrationDbu") ?: base.signal.calibrationDbu).coerceIn(-60.0, 60.0),
                calibrate = sigObj.bool("calibrate") ?: base.signal.calibrate,
                outputMode = (sigObj.int("outputMode") ?: base.signal.outputMode).coerceIn(0, 2),
                lite = sigObj.bool("lite") ?: base.signal.lite,
                animateArt = sigObj.bool("animateArt") ?: base.signal.animateArt,
            )
        } else base.signal

        val midiObj = root["midi"].asObj()
        val midi = if (midiObj != null) {
            base.midi.copy(
                channel = (midiObj.int("channel") ?: base.midi.channel).coerceIn(0, 16),
                lastOneChannel = (midiObj.int("lastOneChannel") ?: base.midi.lastOneChannel).coerceIn(1, 16),
                recallCc = (midiObj.int("recallCc") ?: base.midi.recallCc).coerceIn(0, 119),
                bank = (midiObj.int("bank") ?: base.midi.bank).coerceIn(0, 15),
            )
        } else base.midi

        val metroObj = root["metronome"].asObj()
        val metro = if (metroObj != null) {
            val sig = metroObj.str("sig")?.let { n -> TimeSig.entries.firstOrNull { it.name == n } } ?: base.metronome.sig
            base.metronome.copy(
                on = false,
                bpm = (metroObj.dbl("bpm") ?: base.metronome.bpm).coerceIn(30.0, 300.0),
                volume = (metroObj.dbl("volume") ?: base.metronome.volume).coerceIn(0.0, 1.0),
                sig = sig,
            )
        } else base.metronome

        val audObj = root["audio"].asObj()
        val audio = if (audObj != null) {
            val sr = audObj.int("sampleRate")?.takeIf { it in base.audio.sampleRates } ?: base.audio.sampleRate
            val buf = audObj.int("bufferFrames")?.takeIf { it in base.audio.buffers } ?: base.audio.bufferFrames
            base.audio.copy(
                inputId = audObj.str("inputId"),
                outputId = audObj.str("outputId"),
                inputChannel = (audObj.int("inputChannel") ?: 0).coerceAtLeast(0),
                sampleRate = sr,
                bufferFrames = buf,
                midiDeviceId = audObj.str("midiDeviceId"),
            )
        } else base.audio

        val update = base.update.copy(auto = root.bool("updateAuto") ?: base.update.auto)

        base.copy(
            library = lib,
            ampId = ampId,
            rigs = rigs,
            signal = signal,
            midi = midi,
            metronome = metro,
            audio = audio,
            update = update,
        ) to paths
    }.getOrNull()

    internal fun encodeRig(rig: Rig): Map<String, Any?> = linkedMapOf(
        "channel" to rig.channel,
        "cab" to rig.cab.name,
        "irId" to rig.irId,
        "presetId" to rig.presetId,
        "dirty" to rig.dirty,
        "dualPannedOnce" to rig.dualPannedOnce,
        "support" to mapOf(
            "ampId" to rig.support.ampId,
            "channel" to rig.support.channel,
            "cab" to rig.support.cab.name,
            "irId" to rig.support.irId,
        ),
        "params" to rig.params.entries.associate { (p, v) -> p.name to v },
    )

    internal fun decodeRig(obj: Map<String, Any?>?): Rig? {
        if (obj == null) return null
        val cab = obj.str("cab")?.let { n -> Cab.entries.firstOrNull { it.name == n } } ?: Cab.G12
        val supObj = obj["support"].asObj()
        val supCab = supObj?.str("cab")?.let { n -> Cab.entries.firstOrNull { it.name == n } } ?: Cab.V30
        val support = SupportLane(
            ampId = supObj?.str("ampId"),
            channel = supObj?.int("channel") ?: 0,
            cab = supCab,
            irId = supObj?.str("irId"),
        )
        val params = Param.defaults.toMutableMap()
        obj["params"].asObj()?.forEach { (k, v) ->
            val p = Param.entries.firstOrNull { it.name == k } ?: return@forEach
            val d = (v as? Number)?.toDouble() ?: return@forEach
            params[p] = p.clamp(d)
        }
        return Rig(
            params = params,
            channel = (obj.int("channel") ?: 0).coerceAtLeast(0),
            cab = cab,
            irId = obj.str("irId"),
            support = support,
            presetId = obj.str("presetId"),
            dirty = obj.bool("dirty") ?: false,
            dualPannedOnce = obj.bool("dualPannedOnce") ?: false,
        )
    }

    internal fun encodeAmp(a: Amp): Map<String, Any?> = linkedMapOf(
        "id" to a.id,
        "name" to a.name,
        "channels" to a.channels,
        "art" to a.art,
        "noCabChannels" to a.noCabChannels.sorted(),
        "files" to a.files.map { mapOf("name" to it.name, "cabSlot" to it.cabSlot, "channel" to it.channel) },
        "cabNames" to a.cabNames,
    )

    internal fun decodeAmp(obj: Map<String, Any?>?): Amp? {
        if (obj == null) return null
        val id = obj.str("id") ?: return null
        val name = obj.str("name") ?: return null
        val channels = (obj.int("channels") ?: 1).coerceIn(1, 6)
        val art = (obj.int("art") ?: 0).coerceIn(0, 5)
        val noCab = obj["noCabChannels"].asArr()?.mapNotNull { (it as? Number)?.toInt() }?.toSet() ?: emptySet()
        val files = obj["files"].asArr()?.mapNotNull { item ->
            val m = item.asObj() ?: return@mapNotNull null
            AmpFile(m.str("name") ?: return@mapNotNull null, m.int("cabSlot") ?: 0, m.int("channel") ?: 1)
        }.orEmpty()
        val cabNames = obj["cabNames"].asArr()?.mapNotNull { it as? String }?.takeIf { it.size == 4 }
            ?: listOf("DIRECT", "CAB 1", "CAB 2", "CAB 3")
        return Amp(id, name, channels, custom = true, art = art, noCabChannels = noCab, files = files, cabNames = cabNames)
    }

    internal fun encodePreset(p: Preset): Map<String, Any?> = linkedMapOf(
        "id" to p.id,
        "ampId" to p.ampId,
        "name" to p.name,
        "rig" to encodeRig(p.rig),
    )

    internal fun decodePreset(obj: Map<String, Any?>?): Preset? {
        if (obj == null) return null
        val id = obj.str("id") ?: return null
        val ampId = obj.str("ampId") ?: return null
        val name = obj.str("name") ?: return null
        val rig = decodeRig(obj["rig"].asObj()) ?: return null
        return Preset(id, ampId, name, factory = false, rig = rig)
    }

    internal fun encodeIr(ir: Ir): Map<String, Any?> = linkedMapOf(
        "id" to ir.id,
        "name" to ir.name,
        "levelDb" to ir.levelDb,
        "lowCutHz" to ir.lowCutHz,
        "highCutHz" to ir.highCutHz,
    )

    internal fun decodeIr(obj: Map<String, Any?>?): Ir? {
        if (obj == null) return null
        val id = obj.str("id") ?: return null
        val name = obj.str("name") ?: return null
        return Ir(
            id = id,
            name = name,
            levelDb = (obj.dbl("levelDb") ?: 0.0).coerceIn(-20.0, 20.0),
            lowCutHz = (obj.dbl("lowCutHz") ?: 20.0).coerceIn(20.0, 500.0),
            highCutHz = (obj.dbl("highCutHz") ?: 20000.0).coerceIn(2000.0, 20000.0),
        )
    }

    @Suppress("UNCHECKED_CAST")
    internal fun Any?.asObj(): Map<String, Any?>? = this as? Map<String, Any?>
    internal fun Any?.asArr(): List<Any?>? = this as? List<Any?>
    internal fun Map<String, Any?>.str(key: String): String? = this[key] as? String
    internal fun Map<String, Any?>.bool(key: String): Boolean? = this[key] as? Boolean
    internal fun Map<String, Any?>.dbl(key: String): Double? = (this[key] as? Number)?.toDouble()
    internal fun Map<String, Any?>.int(key: String): Int? = (this[key] as? Number)?.toInt()
}

/**
 * Thread-safe, generation-ordered atomic JSON file writer with `.bak` fallback.
 *
 * Prevents concurrent main-thread (`onPause`/`close`) and background-executor writes from
 * colliding on a shared `.tmp` file or overwriting a newer snapshot with a stale queued write.
 */
class AtomicStateFile(private val file: java.io.File) {
    private val backupFile = java.io.File(file.parentFile, "${file.name}.bak")
    private val generation = java.util.concurrent.atomic.AtomicLong(0L)
    private var lastWrittenGen: Long = 0L

    fun nextGeneration(): Long = generation.incrementAndGet()

    @Synchronized
    fun write(gen: Long, content: String): Boolean {
        if (gen < lastWrittenGen) return false
        val dir = file.parentFile ?: return false
        dir.mkdirs()
        val tmp = java.io.File.createTempFile("${file.name}.", ".tmp", dir)
        return try {
            tmp.writeText(content, Charsets.UTF_8)
            if (file.isFile) {
                runCatching { file.copyTo(backupFile, overwrite = true) }
            }
            if (!tmp.renameTo(file)) {
                tmp.copyTo(file, overwrite = true)
                tmp.delete()
            }
            lastWrittenGen = gen
            true
        } catch (_: Throwable) {
            runCatching { tmp.delete() }
            false
        }
    }

    @Synchronized
    fun <T> readWithBackupFallback(decode: (String) -> T?): T? {
        if (file.isFile) {
            runCatching { file.readText(Charsets.UTF_8) }.getOrNull()?.let { text ->
                decode(text)?.let { return it }
            }
        }
        if (backupFile.isFile) {
            runCatching { backupFile.readText(Charsets.UTF_8) }.getOrNull()?.let { text ->
                decode(text)?.let { return it }
            }
        }
        return null
    }
}
