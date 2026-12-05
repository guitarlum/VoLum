package com.volum.core

import org.junit.Assert.assertEquals
import org.junit.Test

/** Pins `Param` enum ordinals against `engine/src/main/cpp/volum_engine.h` (`ParamIndex`). */
class ParamOrdinalPinTest {
    @Test
    fun paramOrdinalsMatchNativeEngineLayout() {
        assertEquals(85, Param.entries.size)
        assertEquals(0, Param.INPUT.ordinal)
        assertEquals(5, Param.OUTPUT.ordinal)
        assertEquals(8, Param.SUPPORT_INPUT.ordinal)
        assertEquals(16, Param.SUPPORT_POLARITY.ordinal)
        assertEquals(17, Param.DUAL_ON.ordinal)
        assertEquals(20, Param.PITCH_ON.ordinal)
        assertEquals(30, Param.COMP_ON.ordinal)
        assertEquals(35, Param.NAM1_ON.ordinal)
        assertEquals(43, Param.NAM2_ON.ordinal)
        assertEquals(51, Param.CHORUS_ON.ordinal)
        assertEquals(58, Param.DELAY_ON.ordinal)
        assertEquals(68, Param.REVERB_ON.ordinal)
        assertEquals(76, Param.TREM_ON.ordinal)
        assertEquals(84, Param.TREM_DIVISION.ordinal)
    }
}
