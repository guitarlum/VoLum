package com.volum.core

/**
 * Stateful MIDI 1.0 byte-stream framer for Android `MidiReceiver.onSend`.
 *
 * Correctly handles:
 * - Multiple messages packed in a single `onSend` call (e.g. Bank Select CC0/CC32 + PC),
 * - Interleaved System Realtime bytes (`0xF8..0xFF`, clock / active sensing) anywhere in the stream,
 * - Messages split across multiple `onSend` packets,
 * - Running Status (`0x80..0xEF`),
 * - SysEx (`0xF0..0xF7`) and non-CC/PC channel/system messages without desyncing.
 */
class MidiByteStreamFramer {
    private var runningStatus: Int = 0
    private var expectedDataBytes: Int = 0
    private var dataCount: Int = 0
    private var data0: Int = 0
    private var inSysEx: Boolean = false

    fun reset() {
        runningStatus = 0
        expectedDataBytes = 0
        dataCount = 0
        data0 = 0
        inSysEx = false
    }

    fun feed(bytes: ByteArray, offset: Int = 0, count: Int = bytes.size - offset): List<MidiEvent> {
        if (count <= 0 || offset < 0 || offset >= bytes.size) return emptyList()
        val end = (offset + count).coerceAtMost(bytes.size)
        val events = mutableListOf<MidiEvent>()

        for (i in offset until end) {
            val b = bytes[i].toInt() and 0xFF

            // System Realtime (0xF8..0xFF): single-byte messages that may appear anywhere
            // without altering running status, SysEx state, or in-flight data bytes.
            if (b >= 0xF8) continue

            if (b >= 0x80) {
                // Any non-realtime status byte terminates SysEx.
                inSysEx = false
                dataCount = 0

                when {
                    b == 0xF0 -> {
                        // Start of SysEx clears running status per MIDI 1.0 spec.
                        runningStatus = 0
                        expectedDataBytes = 0
                        inSysEx = true
                    }
                    b == 0xF7 -> {
                        // End of SysEx clears running status.
                        runningStatus = 0
                        expectedDataBytes = 0
                    }
                    b >= 0xF1 -> {
                        // System Common clears running status.
                        runningStatus = 0
                        expectedDataBytes = when (b) {
                            0xF1, 0xF3 -> 1 // MTC quarter frame, Song Select
                            0xF2 -> 2       // Song Position Pointer
                            else -> 0       // Tune Request (0xF6) and undefined
                        }
                    }
                    else -> {
                        // Channel Voice status (0x80..0xEF): establishes running status.
                        runningStatus = b
                        expectedDataBytes = channelDataLength(b)
                    }
                }
                continue
            }

            // Data byte (0x00..0x7F).
            if (inSysEx) continue
            if (expectedDataBytes == 0) {
                // Stray data byte with no active status (or after System Common); ignore.
                continue
            }

            if (dataCount == 0) {
                data0 = b
                dataCount = 1
                if (expectedDataBytes == 1) {
                    emitIfRelevant(runningStatus, data0, 0, events)
                    // Reset dataCount; keep runningStatus and expectedDataBytes for Running Status.
                    dataCount = 0
                    if (runningStatus == 0) expectedDataBytes = 0
                }
            } else {
                val data1 = b
                emitIfRelevant(runningStatus, data0, data1, events)
                dataCount = 0
                if (runningStatus == 0) expectedDataBytes = 0
            }
        }
        return events
    }

    private fun channelDataLength(status: Int): Int = when (status and 0xF0) {
        0xC0, 0xD0 -> 1 // Program Change, Channel Pressure
        0x80, 0x90, 0xA0, 0xB0, 0xE0 -> 2
        else -> 0
    }

    private fun emitIfRelevant(status: Int, d0: Int, d1: Int, out: MutableList<MidiEvent>) {
        if (status == 0) return
        val channel = (status and 0x0F) + 1
        when (status and 0xF0) {
            0xC0 -> out += MidiEvent.ProgramChange(channel, d0 and 0x7F)
            0xB0 -> out += MidiEvent.ControlChange(channel, d0 and 0x7F, d1 and 0x7F)
        }
    }
}
