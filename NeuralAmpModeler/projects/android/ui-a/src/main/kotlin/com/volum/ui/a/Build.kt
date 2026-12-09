package com.volum.ui.a

import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.isTraversalGroup
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.volum.core.Action
import com.volum.core.Param
import com.volum.core.PostBlock
import com.volum.core.PreBlock
import com.volum.core.Reducer
import com.volum.core.Section
import com.volum.design.art.AmpThumbnail
import com.volum.design.art.ArtRef
import com.volum.design.art.Motif
import com.volum.design.components.LockFace
import com.volum.design.components.MotifArt
import com.volum.design.components.VoLumBanner
import com.volum.design.components.VoLumGlyph
import com.volum.design.components.VoLumIcon
import com.volum.design.components.VoLumLed
import com.volum.design.components.VoLumBannerKind
import com.volum.design.components.VoLumPowerSwitch
import com.volum.design.components.VoLumSelectionStyle
import com.volum.design.components.VoLumSubModePill
import com.volum.design.components.ampCircuitBoard
import com.volum.design.components.cornerBrackets
import com.volum.design.components.diamondRule
import com.volum.design.components.hairlineFrame
import com.volum.design.components.panelDepth
import com.volum.design.components.preCrosshatch
import com.volum.design.components.volumSectionFrame
import com.volum.design.components.volumSelection
import com.volum.design.theme.VFitText
import com.volum.design.theme.VText
import com.volum.design.theme.VoLumColors
import com.volum.design.theme.VoLumMotion
import com.volum.design.theme.VoLumType
import com.volum.design.theme.withOpacity

@Composable
internal fun BuildSurface(c: Ctx) {
    val s = c.s
    Row(Modifier.fillMaxSize().padding(start = 4.dp, end = 4.dp, top = 6.dp, bottom = 4.dp)) {
        MeterColumn(c, out = false, Modifier.fillMaxHeight().ids("meters.in"))
        Column(Modifier.weight(1f).fillMaxHeight().padding(horizontal = 6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            ChainStrip(c)
            Notices(c)
            val focus: Any = when (s.ui.section) {
                Section.PRE -> s.ui.preFocus
                Section.AMP -> Section.AMP
                Section.POST -> s.ui.postFocus
            }
            AnimatedContent(
                focus,
                Modifier.weight(1f).fillMaxWidth(),
                transitionSpec = { fadeIn(tween(VoLumMotion.PanelMs)) togetherWith fadeOut(tween(VoLumMotion.PanelMs / 2)) },
                label = "focus",
            ) { f ->
                when (f) {
                    is PreBlock -> PreEditor(c, f)
                    is PostBlock -> PostEditor(c, f)
                    else -> AmpEditor(c)
                }
            }
        }
        MeterColumn(c, out = true, Modifier.fillMaxHeight().ids(listOfNotNull("meters.out", "status.output_safety".takeIf { s.outputSafety })), limited = s.outputSafety)
    }
}

/** The slot between the chain and the editor: the output limiter's explanation and any toast. Present only when needed; it pushes the editor down. */
@Composable
private fun Notices(c: Ctx) {
    if (c.s.outputSafety) {
        VoLumBanner(
            "Output limited: the safety limiter is holding the level down. Lower OUTPUT or INPUT.",
            VoLumBannerKind.INFO, null, Modifier.fillMaxWidth().ids("status.output_safety"),
        )
    }
    BannerSlot(c)
}

/** PRE / AMP / POST in signal order, always on screen; a card focuses its block in the editor below, its lamp turns it on and off. */
@Composable
private fun ChainStrip(c: Ctx) {
    val s = c.s
    val inPre = s.ui.section == Section.PRE
    val inPost = s.ui.section == Section.POST
    Row(Modifier.fillMaxWidth().height(102.dp), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        Row(
            Modifier.weight(4.4f).fillMaxHeight().volumSectionFrame(s.locks.pre != null, expanded = inPre).preCrosshatch().padding(3.dp),
            horizontalArrangement = Arrangement.spacedBy(3.dp),
        ) {
            SectionCap(c, Section.PRE)
            PreBlock.entries.forEach { b ->
                ChainCard(c, b.motif, preCardLabel(b, s), b.onParam, inPre && s.ui.preFocus == b, "pre.card.${b.key}", pitchVariant(b, s)) { c.d(Action.FocusPre(b)) }
            }
        }
        AmpTile(c, Modifier.weight(1.75f).fillMaxHeight())
        Row(
            Modifier.weight(4.4f).fillMaxHeight().volumSectionFrame(s.locks.post != null, expanded = inPost).padding(3.dp),
            horizontalArrangement = Arrangement.spacedBy(3.dp),
        ) {
            PostBlock.entries.forEach { b ->
                ChainCard(c, b.motif, postCard(b), b.onParam, inPost && s.ui.postFocus == b, "post.card.${b.key}", 0) { c.d(Action.FocusPost(b)) }
            }
            SectionCap(c, Section.POST)
        }
    }
}

/**
 * A block in the chain: its motif, lit or ghosted, and its lamp, framed teal when on and
 * amber when focused. The whole card is one target that focuses the block; on and off
 * live on the editor's power switch. `PedalCard` is not used here: its 48 dp lamp target
 * covers the centre of a card this small, so a tap in the middle would toggle instead.
 */
@Composable
private fun RowScope.ChainCard(c: Ctx, motif: Motif, label: String, p: Param, focused: Boolean, id: String, variant: Int, onFocus: () -> Unit) {
    val on = c.s.on(p)
    val source = remember { MutableInteractionSource() }
    val pressed by source.collectIsPressedAsState()
    val edge = when {
        focused -> VoLumColors.Amber
        pressed -> if (on) VoLumColors.Teal else VoLumColors.GoldDim
        on -> VoLumColors.TealDim
        else -> VoLumColors.Frame
    }
    Box(
        Modifier.weight(1f).fillMaxHeight().ids(id)
            .clickable(source, indication = null, role = Role.Tab, onClickLabel = "Edit $label", onClick = onFocus)
            .panelDepth(4.dp)
            .volumSelection(focused, pressed, VoLumSelectionStyle.Brass, radius = 4.dp, inset = 0.dp)
            .hairlineFrame(edge, radius = 4.dp)
            .cornerBrackets(edge, 8.dp, 4.dp),
    ) {
        MotifArt(motif, on, Modifier.fillMaxSize().padding(start = 3.dp, end = 3.dp, top = 3.dp, bottom = 22.dp), variant)
        Row(Modifier.align(Alignment.BottomStart).fillMaxWidth().height(22.dp).padding(start = 7.dp, end = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            VFitText(label, Modifier.weight(1f), style = VoLumType.label(10.sp, if (on) VoLumColors.Cream else VoLumColors.CreamDim), minSize = 6.5.sp)
            VoLumLed(on)
        }
    }
}

/**
 * The PRE / POST end of the chain, matching the desktop triptych section header:
 * top 48 dp opens the section; bottom 48 dp holds the section's single interactive
 * padlock (plus the store-to-amp arrow when locked and dirty), accessible from PRE,
 * AMP, and POST alike rather than duplicated inside individual block editors.
 */
@Composable
private fun SectionCap(c: Ctx, section: Section) {
    val isPre = section == Section.PRE
    val key = if (isPre) "pre" else "post"
    val label = key.uppercase()
    val selected = c.s.ui.section == section
    val locked = (if (isPre) c.s.locks.pre else c.s.locks.post) != null
    val dirty = locked && Reducer.lockDiffers(c.s, section)
    val source = remember { MutableInteractionSource() }
    val pressed by source.collectIsPressedAsState()
    Column(Modifier.width(if (dirty) 96.dp else 48.dp).fillMaxHeight()) {
        Box(
            Modifier.ids("nav.section.$key").fillMaxWidth().height(48.dp)
                .clickable(source, indication = null, role = Role.Tab, onClickLabel = "Open $label") { c.d(Action.SetSection(section)) }
                .volumSelection(selected, pressed, VoLumSelectionStyle.Brass, radius = 3.dp, inset = 0.dp),
            contentAlignment = Alignment.Center,
        ) {
            VFitText(label, style = VoLumType.label(11.sp, if (selected || locked) VoLumColors.Gold else VoLumColors.GoldDim), minSize = 8.sp)
        }
        Row(Modifier.fillMaxWidth().height(48.dp), verticalAlignment = Alignment.CenterVertically) {
            if (dirty && !isPre) SectionStoreButton(label, key) { c.d(Action.StoreLock(section)) }
            SectionLockButton(label, key, locked) { c.d(Action.SetLock(section, !locked)) }
            if (dirty && isPre) SectionStoreButton(label, key) { c.d(Action.StoreLock(section)) }
        }
    }
}

@Composable
private fun SectionLockButton(label: String, key: String, locked: Boolean, onToggle: () -> Unit) {
    val source = remember { MutableInteractionSource() }
    val pressed by source.collectIsPressedAsState()
    LockFace(
        locked,
        pressed,
        Modifier.ids("$key.lock").size(48.dp)
            .toggleable(value = locked, interactionSource = source, indication = null, role = Role.Switch) { onToggle() }
            .semantics {
                contentDescription = if (locked) "Unlock $label" else "Lock $label"
                stateDescription = if (locked) "Locked" else "Unlocked"
            },
    )
}

@Composable
private fun SectionStoreButton(label: String, key: String, onStore: () -> Unit) {
    val source = remember { MutableInteractionSource() }
    val pressed by source.collectIsPressedAsState()
    Box(
        Modifier.ids("$key.store").size(48.dp)
            .clickable(source, indication = null, role = Role.Button, onClick = onStore)
            .semantics { contentDescription = "Store $label to amp" }
            .drawBehind { if (pressed) drawCircle(VoLumColors.Teal.withOpacity(0.18f), 16.dp.toPx() * 0.46f * 1.6f) },
        contentAlignment = Alignment.Center,
    ) {
        VoLumIcon(VoLumGlyph.Store, color = if (pressed) VoLumColors.Teal else VoLumColors.TealDim.withOpacity(0.65f))
    }
}

/** AMP in the chain: the circuit board, the amp's thumbnail, its name (never ellipsised), channel and cab, and the SUPPORT amp in teal. */
@Composable
private fun AmpTile(c: Ctx, modifier: Modifier) {
    val s = c.s
    val selected = s.ui.section == Section.AMP
    val source = remember { MutableInteractionSource() }
    val pressed by source.collectIsPressedAsState()
    Row(
        modifier.ids("nav.section.amp")
            .clickable(source, indication = null, role = Role.Tab) { c.d(Action.SetSection(Section.AMP)) }
            .ampCircuitBoard()
            .volumSelection(selected, pressed, VoLumSelectionStyle.Brass, radius = 3.dp, inset = 0.dp)
            .hairlineFrame(if (selected) VoLumColors.SelBorder else VoLumColors.Frame)
            .cornerBrackets(if (selected) VoLumColors.Gold else VoLumColors.TealDim, 6.dp, 3.dp)
            .padding(horizontal = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                s.amp?.let { AmpThumbnail(ArtRef.of(it), Modifier.size(18.dp), selected) }
                VText("AMP", style = VoLumType.label(9.sp, VoLumColors.GoldDim))
            }
            nameLines(s.amp?.name ?: "No amp").forEach { line ->
                VFitText(line, style = VoLumType.label(13.sp, VoLumColors.Gold), minSize = 7.sp)
            }
            VFitText("CH ${s.rig.channel + 1}  ·  ${cabLabel(s.amp, s.rig.cab, s.library.ir(s.rig.irId)?.name)}", style = VoLumType.label(9.5.sp, VoLumColors.Cream), minSize = 7.sp)
            s.library.amp(s.rig.support.ampId)?.takeIf { s.dual }?.let { VFitText("+ ${it.name}", style = VoLumType.label(9.5.sp, VoLumColors.Teal), minSize = 7.sp) }
        }
    }
}

/** A long amp name broken at the word boundary nearest its middle, so each half can shrink to the tile's width without losing a word. */
internal fun nameLines(name: String): List<String> {
    if (name.length <= 12 || !name.contains(' ')) return listOf(name)
    val mid = name.length / 2
    val cut = name.indices.filter { name[it] == ' ' }.minBy { kotlin.math.abs(it - mid) }
    return listOf(name.substring(0, cut), name.substring(cut + 1))
}

/**
 * Shared editor shape: the focused block's art on the left, its controls on the right.
 * Natural left-to-right composition order keeps TalkBack traversal aligned with the visual layout.
 */
@Composable
internal fun Editor(left: @Composable ColumnScope.() -> Unit, right: @Composable ColumnScope.() -> Unit, leftWidth: androidx.compose.ui.unit.Dp = 262.dp) {
    Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
        Column(
            Modifier.width(leftWidth).fillMaxHeight().semantics { isTraversalGroup = true },
            verticalArrangement = Arrangement.spacedBy(4.dp),
            content = left,
        )
        Column(
            Modifier.weight(1f).fillMaxHeight().semantics { isTraversalGroup = true },
            verticalArrangement = Arrangement.spacedBy(4.dp),
            content = right,
        )
    }
}

/** A PRE / POST block's art with its power switch, which states the true state under it. */
@Composable
internal fun ColumnScope.EffectArt(motif: Motif, on: Boolean, variant: Int, onToggle: () -> Unit, onId: String) {
    Row(Modifier.weight(1f).fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        val edge = if (on) VoLumColors.TealDim else VoLumColors.Frame
        Box(Modifier.weight(1f).fillMaxHeight().panelDepth(4.dp).hairlineFrame(edge, radius = 4.dp).cornerBrackets(edge, 8.dp, 4.dp)) {
            MotifArt(motif, on, Modifier.fillMaxSize().padding(8.dp), variant)
        }
        Column(Modifier.width(56.dp).fillMaxHeight(), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(6.dp, Alignment.CenterVertically)) {
            VoLumPowerSwitch(on, { onToggle() }, Modifier.ids(onId))
            VFitText(if (on) "ON" else "BYPASSED", style = VoLumType.label(10.sp, if (on) VoLumColors.Gold else VoLumColors.CreamDim), minSize = 7.sp, textAlign = TextAlign.Center)
        }
    }
}

/** The block's title as the desktop sets it under the hero: Josefin Bold gold over the diamond rule. Shrinks, never ellipsises. */
@Composable
internal fun BlockTitle(text: String, modifier: Modifier = Modifier) {
    Column(modifier, horizontalAlignment = Alignment.CenterHorizontally) {
        VFitText(text, style = VoLumType.AmpTitle, minSize = 12.sp, textAlign = TextAlign.Center)
        androidx.compose.foundation.layout.Spacer(Modifier.width(110.dp).height(10.dp).diamondRule())
    }
}

/** The title row of a PRE / POST editor: title plus any block-specific controls (e.g. NAM capture chooser). */
@Composable
internal fun EffectHeader(title: String, extra: @Composable RowScope.() -> Unit = {}) {
    Row(Modifier.fillMaxWidth().heightIn(min = 48.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        BlockTitle(title, Modifier.weight(1f))
        extra()
    }
}

/** A labelled pill of mutually exclusive options (AmpPicker style); every group carries its name. */
@Composable
internal fun ModeGroup(c: Ctx, label: String, p: Param, ids: List<String?>, width: androidx.compose.ui.unit.Dp) {
    Column(verticalArrangement = Arrangement.spacedBy(1.dp)) {
        Caption(label)
        VoLumSubModePill(
            p.options, c.s.param(p).toInt(), { i -> c.d(Action.SetParam(p, i.toDouble())) }, Modifier.width(width),
            itemModifier = { i -> Modifier.ids(listOfNotNull(ids.getOrNull(i))) },
        )
    }
}

/** The knob row of a block in its current mode, centred in the space left; [slot] swaps one knob for another control in place. */
@Composable
internal fun ColumnScope.KnobRow(c: Ctx, params: List<Param>, support: Boolean = false, slot: (@Composable () -> Unit)? = null) {
    Row(
        Modifier.fillMaxWidth().weight(1f),
        horizontalArrangement = Arrangement.spacedBy(10.dp, Alignment.CenterHorizontally),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        slot?.invoke()
        params.forEach { p ->
            val label = if (p == Param.DELAY_AGE) com.volum.core.KnobRows.delayCharacterLabel(c.s) else p.label
            ParamKnob(c, p, label, support = support || p.name.startsWith("SUPPORT_"))
        }
    }
}
