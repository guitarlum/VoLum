package com.volum.core

/**
 * Pure audio hardware hot-plug and permission reconciliation policy.
 *
 * Key safety invariants:
 * 1. Never report [Permission.GRANTED] when `RECORD_AUDIO` is actually missing.
 * 2. When a selected USB audio interface is unplugged, NEVER auto-switch to the phone
 *    microphone + speaker (which causes howling feedback through high-gain amps).
 *    Instead transition to [InterfaceStatus.UNPLUGGED] and stop/mute audio until the
 *    interface is plugged back in or the user explicitly chooses built-in mic.
 * 3. When a USB interface is plugged back in, automatically prefer it and resume.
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
        val usbIn = inputs.firstOrNull { it.usb }
        val usbOut = outputs.firstOrNull { it.usb }
        val hadUsbBefore = current.inputs.any { it.usb } || current.outputs.any { it.usb }

        val currentInStillPresent = current.inputId != null && inputs.any { it.id == current.inputId }
        val currentOutStillPresent = current.outputId != null && outputs.any { it.id == current.outputId }

        val selectedUsbWasRemoved = !isInitialAttach &&
            ((prevIn?.usb == true && !currentInStillPresent) || (prevOut?.usb == true && !currentOutStillPresent))

        if (selectedUsbWasRemoved && usbIn == null && usbOut == null) {
            val next = current.copy(
                inputs = inputs,
                outputs = outputs,
                permission = perm,
                status = InterfaceStatus.UNPLUGGED,
            )
            return ReconcileResult(nextAudio = next, shouldStartAudio = false, shouldStopAudio = true)
        }

        // USB returned while UNPLUGGED, or newly plugged in while using built-in audio: switch to USB.
        val usbJustConnected = !isInitialAttach &&
            ((current.status == InterfaceStatus.UNPLUGGED && (usbIn != null || usbOut != null)) ||
                (!hadUsbBefore && (usbIn != null || usbOut != null)))

        val nextInId = when {
            usbJustConnected && usbIn != null -> usbIn.id
            currentInStillPresent -> current.inputId
            usbIn != null -> usbIn.id
            else -> inputs.firstOrNull()?.id
        }
        val nextOutId = when {
            usbJustConnected && usbOut != null -> usbOut.id
            currentOutStillPresent -> current.outputId
            usbOut != null -> usbOut.id
            else -> outputs.firstOrNull()?.id
        }

        val nextInDev = inputs.firstOrNull { it.id == nextInId }
        val nextInputChannel = if (nextInDev != null && current.inputChannel in 0 until nextInDev.channels) {
            current.inputChannel
        } else {
            0
        }

        // Preserve UNPLUGGED status if still waiting for a USB interface (unless user explicitly rescans/switches).
        val nextStatus = when {
            current.status == InterfaceStatus.UNPLUGGED && usbIn == null && usbOut == null && !forceRestart -> InterfaceStatus.UNPLUGGED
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
        val shouldStart = !shouldStop && (isInitialAttach || forceRestart || usbJustConnected || routeChanged)
        return ReconcileResult(nextAudio = next, shouldStartAudio = shouldStart, shouldStopAudio = shouldStop)
    }
}
