package com.volum.core

/**
 * Pure audio hardware hot-plug and permission reconciliation policy.
 *
 * Key safety invariants:
 * 1. Never report [Permission.GRANTED] when `RECORD_AUDIO` is actually missing.
 * 2. When ANY selected external interface (USB audio interface OR wired headset / iRig-style
 *    analog adapter) is unplugged, NEVER auto-switch to the phone microphone + speaker (which
 *    causes howling feedback through high-gain amps). Instead transition to
 *    [InterfaceStatus.UNPLUGGED] and stop/mute audio until an external interface returns or
 *    the user explicitly chooses built-in mic.
 * 3. When an external interface is plugged back in, automatically prefer it and resume.
 * 4. Avoid redundant audio stream restarts when Android fires an initial no-op device callback.
 */
object AudioDevicePolicy {
    data class ReconcileResult(
        val nextAudio: AudioState,
        val shouldStartAudio: Boolean,
        val shouldStopAudio: Boolean,
    )

    fun resolvePermission(hasMicPermission: Boolean, deniedPermanent: Boolean): Permission = when {
        hasMicPermission -> Permission.GRANTED
        deniedPermanent -> Permission.DENIED_PERMANENT
        else -> Permission.DENIED
    }

    private fun preferredExternal(devices: List<AudioDevice>): AudioDevice? =
        devices.firstOrNull { it.usb } ?: devices.firstOrNull { it.external }

    fun reconcile(
        current: AudioState,
        inputs: List<AudioDevice>,
        outputs: List<AudioDevice>,
        hasMicPermission: Boolean,
        deniedPermanent: Boolean,
        isInitialAttach: Boolean,
        forceRestart: Boolean = false,
    ): ReconcileResult {
        val perm = resolvePermission(hasMicPermission, deniedPermanent)
        val prevIn = current.inputs.firstOrNull { it.id == current.inputId }
        val prevOut = current.outputs.firstOrNull { it.id == current.outputId }
        val extIn = preferredExternal(inputs)
        val extOut = preferredExternal(outputs)
        val hadExternalBefore = current.inputs.any { it.external } || current.outputs.any { it.external }

        val currentInStillPresent = current.inputId != null && inputs.any { it.id == current.inputId }
        val currentOutStillPresent = current.outputId != null && outputs.any { it.id == current.outputId }

        val selectedExternalWasRemoved = !isInitialAttach &&
            ((prevIn?.external == true && !currentInStillPresent) || (prevOut?.external == true && !currentOutStillPresent))

        if (selectedExternalWasRemoved && extIn == null && extOut == null) {
            val next = current.copy(
                inputs = inputs,
                outputs = outputs,
                permission = perm,
                status = InterfaceStatus.UNPLUGGED,
            )
            return ReconcileResult(nextAudio = next, shouldStartAudio = false, shouldStopAudio = true)
        }

        // External interface (USB or wired headset/iRig) returned while UNPLUGGED, or newly connected
        // while previously on built-in audio: switch to it and resume.
        val externalJustConnected = !isInitialAttach &&
            ((current.status == InterfaceStatus.UNPLUGGED && (extIn != null || extOut != null)) ||
                (!hadExternalBefore && (extIn != null || extOut != null)))

        val nextInId = when {
            externalJustConnected && extIn != null -> extIn.id
            currentInStillPresent -> current.inputId
            extIn != null -> extIn.id
            else -> inputs.firstOrNull()?.id
        }
        val nextOutId = when {
            externalJustConnected && extOut != null -> extOut.id
            currentOutStillPresent -> current.outputId
            extOut != null -> extOut.id
            else -> outputs.firstOrNull()?.id
        }

        val nextInDev = inputs.firstOrNull { it.id == nextInId }
        val nextOutDev = outputs.firstOrNull { it.id == nextOutId }

        // Backstop: on non-initial reconcile without explicit user override, never auto-fallback
        // onto built-in mic + built-in speaker if an external interface was previously active.
        val unsafeBuiltinFallback = !isInitialAttach && !forceRestart &&
            (prevIn?.external == true || prevOut?.external == true) &&
            nextInDev?.external == false && nextOutDev?.external == false
        if (unsafeBuiltinFallback) {
            val next = current.copy(
                inputs = inputs,
                outputs = outputs,
                permission = perm,
                status = InterfaceStatus.UNPLUGGED,
            )
            return ReconcileResult(nextAudio = next, shouldStartAudio = false, shouldStopAudio = true)
        }

        val nextInputChannel = if (nextInDev != null && current.inputChannel in 0 until nextInDev.channels) {
            current.inputChannel
        } else {
            0
        }

        val nextStatus = when {
            current.status == InterfaceStatus.UNPLUGGED && extIn == null && extOut == null && !forceRestart &&
                (prevIn?.external == true || prevOut?.external == true) -> InterfaceStatus.UNPLUGGED
            else -> InterfaceStatus.OK
        }

        val next = current.copy(
            inputs = inputs,
            outputs = outputs,
            inputId = nextInId,
            outputId = nextOutId,
            inputChannel = nextInputChannel,
            permission = perm,
            status = nextStatus,
        )

        val routeChanged = next.inputId != current.inputId ||
            next.outputId != current.outputId ||
            next.inputChannel != current.inputChannel ||
            next.permission != current.permission ||
            next.status != current.status

        val shouldStop = next.status == InterfaceStatus.UNPLUGGED
        val shouldStart = !shouldStop && (isInitialAttach || forceRestart || externalJustConnected || routeChanged)
        return ReconcileResult(nextAudio = next, shouldStartAudio = shouldStart, shouldStopAudio = shouldStop)
    }
}
