package com.volum.engine

data class NativeTelemetry(
    val inDb: Double,
    val outLeftDb: Double,
    val outRightDb: Double,
    val energy: Double,
    val pickAgeMs: Long,
    val tunerNote: String,
    val tunerOctave: Int,
    val tunerHz: Double,
    val tunerCents: Double,
    val tunerValid: Boolean,
    val beat: Int,
    val beatPhase: Double,
    val muted: Boolean,
    val framesProcessed: Long,
    val audioRunning: Boolean,
    val inputOpen: Boolean,
    val disconnected: Boolean,
    val sampleRate: Int,
    val framesPerBurst: Int,
    val xrunCount: Int,
    val loadedMainModel: String,
)

object NativeEngine {
    init {
        System.loadLibrary("volum_engine_jni")
    }

    external fun render(inputPath: String, rigPath: String, outputPath: String): String

    external fun nativeCreate(rigsRoot: String): Long
    external fun nativeDestroy(handle: Long)
    external fun nativeStartAudio(
        handle: Long,
        inputDeviceId: Int,
        outputDeviceId: Int,
        sampleRate: Int,
        bufferFrames: Int,
        enableInput: Boolean,
        inputChannelIndex: Int,
    ): Boolean

    external fun nativeStopAudio(handle: Long)

    external fun nativeSyncParams(
        handle: Long,
        params: DoubleArray,
        irShaping: DoubleArray,
        mainIrEnabled: Boolean,
        supportIrEnabled: Boolean,
        outputMode: Int,
        calibrateInput: Boolean,
        calibrationDbu: Double,
        tunerOpen: Boolean,
        lite: Boolean,
        metroOn: Boolean,
        metroBpm: Double,
        metroVolume: Double,
        metroTimeSig: Int,
        inputMuted: Boolean,
    )

    external fun nativeLoadRig(
        handle: Long,
        mainNam: String,
        mainIr: String,
        supportNam: String,
        supportIr: String,
        preNam1: String,
        preNam2: String,
        lite: Boolean,
        immediate: Boolean,
    )

    external fun nativeSetTestInputTone(handle: Long, freqHz: Double, amplitude: Double)
    external fun nativeProcessOffline(handle: Long, inMono: FloatArray, outLeft: FloatArray, outRight: FloatArray)
    external fun nativeReadTelemetry(handle: Long, outDoubles: DoubleArray, outLongs: LongArray): Array<String>?
}

class VoLumNativeSession(rigsRoot: String) : AutoCloseable {
    private var handle: Long = NativeEngine.nativeCreate(rigsRoot)
    private val doubleBuf = DoubleArray(7)
    private val longBuf = LongArray(12)

    val isOpen: Boolean get() = handle != 0L

    fun startAudio(
        inputDeviceId: Int,
        outputDeviceId: Int,
        sampleRate: Int,
        bufferFrames: Int,
        enableInput: Boolean,
        inputChannelIndex: Int = 0,
    ): Boolean {
        val h = handle
        if (h == 0L) return false
        return NativeEngine.nativeStartAudio(h, inputDeviceId, outputDeviceId, sampleRate, bufferFrames, enableInput, inputChannelIndex)
    }

    fun stopAudio() {
        val h = handle
        if (h != 0L) NativeEngine.nativeStopAudio(h)
    }

    fun syncParams(
        params: DoubleArray,
        irShaping: DoubleArray,
        mainIrEnabled: Boolean,
        supportIrEnabled: Boolean,
        outputMode: Int,
        calibrateInput: Boolean,
        calibrationDbu: Double,
        tunerOpen: Boolean,
        lite: Boolean,
        metroOn: Boolean,
        metroBpm: Double,
        metroVolume: Double,
        metroTimeSig: Int,
        inputMuted: Boolean,
    ) {
        val h = handle
        if (h != 0L) {
            NativeEngine.nativeSyncParams(
                h, params, irShaping, mainIrEnabled, supportIrEnabled, outputMode, calibrateInput, calibrationDbu,
                tunerOpen, lite, metroOn, metroBpm, metroVolume, metroTimeSig, inputMuted,
            )
        }
    }

    fun loadRig(
        mainNam: String,
        mainIr: String = "",
        supportNam: String = "",
        supportIr: String = "",
        preNam1: String = "",
        preNam2: String = "",
        lite: Boolean = false,
        immediate: Boolean = false,
    ) {
        val h = handle
        if (h != 0L) {
            NativeEngine.nativeLoadRig(h, mainNam, mainIr, supportNam, supportIr, preNam1, preNam2, lite, immediate)
        }
    }

    fun setTestInputTone(freqHz: Double, amplitude: Double) {
        val h = handle
        if (h != 0L) NativeEngine.nativeSetTestInputTone(h, freqHz, amplitude)
    }

    fun processOffline(inMono: FloatArray, outLeft: FloatArray, outRight: FloatArray) {
        val h = handle
        if (h != 0L) NativeEngine.nativeProcessOffline(h, inMono, outLeft, outRight)
    }

    fun readTelemetry(): NativeTelemetry {
        val h = handle
        if (h == 0L) {
            return NativeTelemetry(-120.0, -120.0, -120.0, 0.0, -1L, "E", 2, 0.0, 0.0, false, -1, 0.0, true, 0L, false, false, false, 48000, 128, 0, "")
        }
        val strs = NativeEngine.nativeReadTelemetry(h, doubleBuf, longBuf) ?: arrayOf("E", "")
        return NativeTelemetry(
            inDb = doubleBuf[0],
            outLeftDb = doubleBuf[1],
            outRightDb = doubleBuf[2],
            energy = doubleBuf[3],
            pickAgeMs = longBuf[0],
            tunerNote = strs.getOrElse(0) { "E" },
            tunerOctave = longBuf[1].toInt(),
            tunerHz = doubleBuf[4],
            tunerCents = doubleBuf[5],
            tunerValid = longBuf[2] != 0L,
            beat = longBuf[3].toInt(),
            beatPhase = doubleBuf[6],
            muted = longBuf[4] != 0L,
            framesProcessed = longBuf[5],
            audioRunning = longBuf[6] != 0L,
            inputOpen = longBuf[7] != 0L,
            disconnected = longBuf[8] != 0L,
            sampleRate = longBuf[9].toInt(),
            framesPerBurst = longBuf[10].toInt(),
            xrunCount = longBuf[11].toInt(),
            loadedMainModel = strs.getOrElse(1) { "" },
        )
    }

    override fun close() {
        val h = handle
        handle = 0L
        if (h != 0L) NativeEngine.nativeDestroy(h)
    }
}
