package com.volum.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class MidiClearConfirmTest {
    @Test
    fun requestClearSoundOpensConfirmAndDoesNotClearImmediately() {
        val store = VoLumStore(Fixtures.build("default"))
        val beforeCount = store.current.library.sounds.size
        assertTrue(0 in store.current.library.sounds)

        store.dispatch(Action.RequestClearSound(0))

        val confirm = store.current.ui.confirm
        assertNotNull("clearing a MIDI slot must ask for confirmation", confirm)
        assertEquals(ConfirmKind.CLEAR_SOUND, confirm!!.kind)
        assertEquals("0", confirm.targetId)
        assertTrue("confirm message should name program 000", confirm.message.contains("000"))
        assertEquals("slot must remain until accepted", beforeCount, store.current.library.sounds.size)
        assertTrue(0 in store.current.library.sounds)
    }

    @Test
    fun cancelConfirmKeepsMidiSlotIntact() {
        val store = VoLumStore(Fixtures.build("default"))
        val beforeSounds = store.current.library.sounds

        store.dispatch(Action.RequestClearSound(0))
        store.dispatch(Action.CancelConfirm)

        assertNull(store.current.ui.confirm)
        assertEquals(beforeSounds, store.current.library.sounds)
    }

    @Test
    fun acceptConfirmClearsMidiSlotAndLiveSelection() {
        val store = VoLumStore(Fixtures.build("default"))
        store.dispatch(Action.RecallSound(0))
        assertEquals(0, store.current.library.live)

        store.dispatch(Action.RequestClearSound(0))
        store.dispatch(Action.AcceptConfirm)

        assertNull(store.current.ui.confirm)
        assertFalse(0 in store.current.library.sounds)
        assertNull("clearing the live program must clear live index", store.current.library.live)
    }

    @Test
    fun requestClearOnEmptyProgramIsNoOp() {
        val store = VoLumStore(Fixtures.build("default"))
        assertFalse(99 in store.current.library.sounds)

        store.dispatch(Action.RequestClearSound(99))

        assertNull(store.current.ui.confirm)
    }
}
