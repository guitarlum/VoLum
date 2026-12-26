# VoLum User Guide

**Languages:** English | [Deutsch](user-guide.de.md)

VoLum is a guitar amp collection for the stage, the studio and the practice desk. You shape a tone in **BUILD** and play your Sounds in **PLAY**. This guide covers VoLum 1.4 on Windows and macOS, and the Linux beta. For downloads and installation, see the [README](../README.md).

## Contents

- [Quick Start](#quick-start)
- [The BUILD Screen](#the-build-screen)
- [Amps And Cabs](#amps-and-cabs)
- [PRE Pedals](#pre-pedals)
- [POST Effects](#post-effects)
- [Dual Amp](#dual-amp)
- [Presets](#presets)
- [PLAY](#play)
- [MIDI Foot Controllers](#midi-foot-controllers)
- [Tuner And Metronome](#tuner-and-metronome)
- [Your Own Amps, IRs And Pedals](#your-own-amps-irs-and-pedals)
- [Back Up And Share With Packs](#back-up-and-share-with-packs)
- [Settings](#settings)
- [Using VoLum In A DAW](#using-volum-in-a-daw)
- [Linux](#linux)
- [Keyboard Shortcuts](#keyboard-shortcuts)
- [Troubleshooting](#troubleshooting)
- [Where VoLum Keeps Your Files](#where-volum-keeps-your-files)
- [Report A Bug Or Request A Feature](#report-a-bug-or-request-a-feature)

## Quick Start

1. **Connect your guitar.** In the standalone app, open Settings (the gear, top right), stay on **SIGNAL** and click **Audio & MIDI devices...**. Pick your audio interface, one mono input for the guitar, and your outputs. In a DAW, put VoLum on a track that records your guitar.
2. **Play.** VoLum opens on PLAY with five Sounds ready on programs 0 to 4. Click one, or step through them with the arrow keys or a MIDI foot controller.
3. **Tweak your sound.** Click the switch at the top right, or press **P**, to open BUILD. The first time, a **Tweak your sound** note points at it. Pick an amp on the scale at the top, then a channel and a cab.
4. **Add pedals and effects.** Click the round footswitch at the bottom left of a pedal. Drag a value to adjust the sound.
5. **Save the tone.** Press **Ctrl+S**, type a name and press Enter. Back in PLAY, **+ Add this sound** puts it on the next free program number.

## The BUILD Screen

![VoLum BUILD screen](user-guide-main.png)

BUILD is where you make a tone.

1. **Amp scale:** find a gain range above the amps and a hint about each amp's character below its name. **All amps** lists full names; **Custom** opens your own collection.
2. **Amp window:** the amp you are editing. With Dual Amp on, it splits into **MAIN** and **SUPPORT**.
3. **Channel and cab keys:** choose a channel on the left and a cab or IR on the right.
4. **Pedalboard:** read both rows from left to right. The top row feeds the amp; the bottom row follows it. A lit footswitch means the pedal is on.
5. **PRE → AMP → POST:** press `1`, `2`, `3` to move keyboard focus without hiding other controls.
6. **Master bay (bottom right):** global **MASTER** volume fader (+6 to −40 dB / OFF) over twin live stereo OUT meters, with a **MUTE** button that remembers the fader position (silences the guitar rig while keeping the metronome audible). Double-click snaps back to `0.0 dB` unity; drag with `Shift` or `Ctrl` for fine steps. It is global and never saved inside presets, so switching amps or presets keeps your listening level.
7. **Toolbar (top right):** PLAY/BUILD switch, tuner, metronome and Settings.

The preset name sits in the middle of the header, with `<` and `>` to step through presets. To save a copy, click **Save as** and type a new name.

**Gauges, sliders and pedal values:** drag up or down or use the mouse wheel. On a pedal value you can also drag right to increase or left to decrease. Hold `Shift` for fine control. Double-click to reset. To type an exact value, click and press `Enter` or right-click a pedal value. If your VST3 host shows a menu, choose **Enter exact value**. You can edit a pedal while it is off.

**Pedal modes:** click the arrows on either side of a mode name to step through the choices, or click the name for the full list. For example, click the right arrow next to **Hall** once for **Plate**.

### Each Amp Remembers Its Rig

VoLum remembers cab, channel, knobs, PRE pedals, POST effects and Dual Amp separately for every amp. Switch back to an amp and everything is where you left it.

Click **Keep FX** to carry both PRE and POST across amp changes, or use either section's **lock** separately. A **Store** arrow appears when the locked pedals differ from what this amp has saved; click it to save them to this amp. Unlock to return to the amp's own pedals. Switching to PLAY keeps what you hear: VoLum stores the locked section to the current amp and unlocks.

## Amps And Cabs

Hover over an amp on the scale to see its full name, artwork and character without changing the sound. Click to load it, or drag the brass needle, pause to listen and release on your choice. Use `Shift` + wheel over the scale or `Up` / `Down` to step through the amps. The wheel alone won't switch amps. **A/B** swaps the last two amps you tried on the focused side. A rough guide:

- **Clean, blues and boutique:** Sebago Texas Flood (a Dumble Steel String Singer-style pedal platform), THC Sunset, Bad Cat Mini Cat.
- **Vintage and classic-rock crunch:** Orange ORS100, Orange OD120, Marshall JMP 2203, Marshall 2204.
- **Modern and high gain:** Soldano SLO100, Diezel Herbert, Marshall JVM, H&K TriAmp, Fryette Deliverance, Lichtlaerm Prometheus, Brunetti XL 2.
- **Edge:** Ampete One pairs an American and a British voice in one amp.

**Channels:** every amp has two to six channels, one per captured gain setting.

**Cabs:** **No Cab** (the amp alone), **G12**, **G65**, **V30**, or **Custom IR** for your own cabinet (see [Custom IRs](#custom-irs)). `S` / `Shift+S` step through No Cab, G12, G65 and V30 (pick Custom IR with its own button).

**Amp controls:** the **INPUT** and **OUTPUT** needles show your gain settings, not live levels. Drag them to adjust gain. The sliders set the noise gate **Threshold** and **BASS**, **MID** and **TREBLE**. Use **Noise Gate** and **Tone EQ** to switch those sections on or off. **OUTPUT** fully down (`−∞`) mutes the amp.

All bundled amps, cabs and PRE pedals are NAM A2 captures. If your computer struggles, try **LITE** in [Settings](#signal-tab).

## PRE Pedals

![VoLum PRE section](user-guide-pre.png)

PRE pedals sit in front of the amp: **PITCH**, **COMP**, **NAM 1**, **NAM 2**. Use each pedal's switch and values directly. For keyboard control, click the artwork or press `1` and use `Tab` to select a pedal, then `Space` (`B` in a plug-in) to toggle it.

### Pitch

![VoLum Pitch pedal in Transpose mode](user-guide-pitch-transpose.png)

Pick **TRANSPOSE** or **OCTAVER** (the default).

- **TRANSPOSE** shifts your whole signal for drop tunings. **SEMI** goes from −12 to +7 semitones (starts at −2), **MIX** blends in your dry tone, **LEVEL** sets the output. **INSTANT** (default) is for single notes and leads, with the lowest latency; **POLY** is for chords, with a little more latency.
- **OCTAVER** adds octaves and follows chords. **OCT DN**, **OCT UP** and **DRY** set the levels of octave down, octave up and your own note; **LEVEL** sets the output. **VINTAGE** is gritty and darker, **MODERN** stays clean.

![VoLum Pitch pedal in Octaver mode](user-guide-pitch-octaver.png)

### Compressor

**COMP** evens out your picking. **INPUT** sets how hard it compresses, **ATTACK** and **RELEASE** how fast it reacts and lets go, **OUTPUT** the level.

### NAM Pedals

![VoLum PRE pedal capture menu](user-guide-pre-pedal.png)

**NAM 1** and **NAM 2** each hold a captured drive, boost or fuzz pedal. Hover over a capture to see its full name in the footer. Click **+ Capture** or the current name to pick a pedal. Your own pedals appear under **CUSTOM**.

Good starting points: Nuke, Bender, Myth or Mash for clean amps, Revival Drive at the edge of breakup, Klon, TS, TS+ or Fatbee for mid and high gain.

The knobs are **GAIN**, **BASS**, **MID**, **MID Hz**, **TREBLE** and **LEVEL**.

## POST Effects

![VoLum POST section](user-guide-post.png)

POST effects sit after the amp: **CHORUS**, **DELAY**, **REVERB**, **TREMOLO**. Choose a mode at the top of the pedal and drag the values beneath it. Each mode remembers its own settings. `3` moves keyboard focus to POST.

### Chorus

![VoLum Chorus card](user-guide-chorus.png)

Chorus runs right after the amp and cab, before Delay, Reverb and Tremolo.

- **CLASSIC:** a Juno-60 style stereo sweep.
- **WARPED:** tape wow and flutter; at **MIX** 100% it becomes a vibrato.
- **CLEAR:** a wide Dimension-style chorus that stays in tune in mono.
- **ENSEMBLE** (default): an 80s rack chorus spread across left, centre and right.

The knobs are **RATE**, **DEPTH**, **TONE**, **WIDTH** (0% is mono) and **MIX**.

### Delay

Pick **DIGITAL**, **ANALOG** or **REVERSE**. The knobs are **TIME**, **FEEDBACK**, **MIX**, **TONE**, plus **GRIT**, **WEAR** or **BLOOM** for the mode's character.

- **Ping Pong** (Digital and Analog only) bounces the repeats between left and right. They sound a little quieter than the plain delay.
- **Sync** turns **Time** into a note division (**Div**): 1/2, 1/4, 1/4., 1/4T, 1/8, 1/8., 1/8T, 1/16.

### Reverb

Pick **HALL**, **PLATE** or **OKTAVERB**. The knobs are **MIX**, **DECAY**, **TONE** and **PRE-DLY**. **OKTAVERB** adds a pitch-shifted shimmer (**HALO**, **SHIMMER** or **BLOOM**) and an **INTENSITY** knob.

### Tremolo

![VoLum Tremolo card](user-guide-tremolo.png)

Tremolo runs last, so it pulses everything, reverb included.

- **OPTICAL** (default): a choppy throb.
- **BIAS:** a smooth, even pulse.
- **HARMONIC:** lows and highs pulse in turn; **X-OVER** sets where they split.

The knobs are **RATE**, **DEPTH**, **SHAPE** (smooth to square) and **MIX**. **TEMPO SYNC** works like the delay's.

### Tempo

Delay and Tremolo share one tempo. In a DAW they follow the song; in the standalone app they follow the metronome BPM, even with the click off.

## Dual Amp

![VoLum Dual Amp](user-guide-dual-amp.png)

Dual Amp plays two amps at once: **MAIN** and **SUPPORT**.

1. For keyboard control, focus the amp with `2`.
2. Click the **Dual Amp** button ("Switch to Dual Amp"), or press `Space` (`B` in a plug-in).
3. Click the SUPPORT side (**Choose support amp**) and pick the second amp. **(none)** empties it again.
4. Click MAIN or SUPPORT (or press `Tab`) to choose which amp you edit. Check **TO MAIN** or **TO SUPPORT** on the scale. With SUPPORT selected, the scale, **All amps**, **Custom** and `Up` / `Down` change only the second amp.

Each side has its own channel, cab or IR, knobs and a small **PAN** knob. When you first switch Dual Amp on, MAIN goes left and SUPPORT right.

SUPPORT has a **Ø** (polarity) button, on by default. If a pair sounds thin or hollow, toggle it.

## Presets

![VoLum preset menu](user-guide-presets.png)

A preset stores the whole rig of one amp. Each amp has its own list.

### Factory Presets

Every bundled amp comes with one or two read-only Factory presets, 21 in all. You can put any of them on PLAY without saving first.

| Amp | Factory presets |
| --- | --- |
| Ampete One | Ampete Rhythm, Ampete Lead |
| Bad Cat Mini Cat | BadCat Crunch |
| Brunetti XL 2 | American Lead |
| Diezel Herbert Mk1 | Thicc Rhythm, Sanitarium |
| Fryette Deliv. 120 | Dry Rhythm |
| H&K TriAmp Mk2 | HiFi Heavy, HiFi Crunch |
| Lichtlaerm Prom. | Modern Rhythm, Modern Lead |
| Marshall 2204 | JCM800 Crunch |
| Marshall JMP 2203 | Crack the Skye |
| Marshall JVM | Modern British |
| Orange OD120 | Stoner |
| Orange ORS100 | An old Soul |
| Sebago Texas Fl. | The bestest Clean |
| Soldano SLO100 | SLO Lead, SLO Crunch |
| THC Sunset | Sunset Crunch, Sunset Clean |

### Save A Preset

Click **Save as** in BUILD or press **Ctrl+S**:

- On a Factory preset or an unnamed rig, the name box suggests **New Preset**, and **Save** creates a new User preset. Factory presets are never overwritten.
- On one of your User presets, the button reads **Update** and overwrites it. Type a different name and it becomes **Save**, which creates a new preset.
- A User preset may share a Factory preset's name; it is listed under **USER**. If a name is taken twice, VoLum adds a number, for example "SLO Lead 2".

`Enter` saves; `Esc` or **Cancel** closes the box without saving.

### The Preset Menu

Click the preset name in the header:

- **Default (factory settings)** resets the amp.
- **FACTORY** and **USER** list the presets.
- **Overwrite "name"** saves into the User preset you are on, after asking.
- **Save current as new...** opens the name box.
- **Manage presets...** lists your User presets with buttons to overwrite, rename and delete.

**(unsaved)** after the name means you changed something since loading the preset.

If you delete a preset that is on PLAY, its switches show **Invalid slot** until you give them another Sound.

## PLAY

PLAY is your stage view: your Sounds, eight stomp switches and the amp art. VoLum opens on it and then remembers the view you left. Switch with `P` or the PLAY/BUILD switch; switching never changes what you hear.

A **Sound** is an amp with one of its presets. Each Sound sits on a program number from 0 to 127, the numbers a MIDI foot controller sends.

### The Five Starting Sounds

![VoLum PLAY with its five starting Sounds](user-guide-play-start.png)

The first time VoLum opens your library, PLAY gets five Factory Sounds:

| Program | Sound | Amp |
| --- | --- | --- |
| 0 | The bestest Clean | Sebago Texas Fl. |
| 1 | SLO Crunch | Soldano SLO100 |
| 2 | Modern Rhythm | Lichtlaerm Prom. |
| 3 | Crack the Skye | Marshall JMP 2203 |
| 4 | Ampete Lead | Ampete One |

Many foot controllers count from 1, so on those they are presets 1 to 5. This happens only once; a board you have changed or cleared is never filled again.

### Play Your Sounds

![VoLum PLAY board](user-guide-play.png)

- **Recall a Sound:** click its row, use the arrow keys, or send MIDI.
- **LIVE** marks the Sound you recalled last.
- **Stomps:** turn Pitch, Comp, NAM 1, NAM 2, Chorus, Delay, Reverb and Tremolo on and off. Click them or press `1` to `8`. Right-click a stomp to edit that pedal in BUILD.
- **Master fader (bottom right):** adjust overall listening level or click **MUTE** right next to the stompboard without leaving PLAY. Double-click resets to `0.0 dB`.
- **Tweak and save:** change a Sound and press **Ctrl+S**. If the LIVE switch still holds the Sound you started from, your saved version takes its place, so a changed Factory Sound becomes your own copy.

### Add, Replace And Arrange Sounds

![VoLum PLAY Add Sound picker](user-guide-play-picker.png)

- **+ Add this sound** puts what you hear on the next free program number (when all 128 are taken, it opens the picker instead). If it has no name yet, the name box opens first.
- **+ Add Sound** opens the picker: choose a **PROGRAM** number, then a Factory or User preset.
- **Replace:** double-click a row. **Clear:** click its `×`. **Reorder:** drag a row onto another to swap, or between rows to move it.

### Moving Art

The amp art moves while you play, more the harder you play, and stands still when you stop. To keep it still and save a little CPU, turn off **Animate art in PLAY** in [Settings](#signal-tab).

## MIDI Foot Controllers

A foot controller recalls your PLAY Sounds:

- **Program Change N** recalls the Sound on program N.
- **CC 102 with value N** does the same. Use it if your DAW does not pass Program Change on to plug-ins.

A program number with no Sound is ignored; the current tone keeps playing.

### Connect The Controller

- **Standalone:** pick the controller's MIDI input in **Settings > SIGNAL > Audio & MIDI devices...**. On Linux those inputs are ALSA sequencer ports.
- **DAW:** route the controller's MIDI to the VoLum track. If your host does not pass Program Change on, send the Recall CC instead.

### The MIDI Tab

![VoLum Settings, MIDI tab](user-guide-settings-midi.png)

**What this VoLum listens to:**

- **All channels** (default) suits one guitarist with one board.
- **One channel** (`CH 1` to `CH 16`) lets two VoLums share one MIDI cable.
- **Recall CC** sets the CC number that recalls Sounds (`0` to `119`, default `102`). Any of these, CC 0 included, can be the Recall CC.
- **VST3:** the plugin receives MIDI on channel 1 only, so send recall messages on MIDI channel 1 (AU and standalone accept the channel set here).

**What each program number plays** shows your Sounds as 16 banks of 8 switches, the same list as PLAY. Change banks with the arrows, the mouse wheel or `PageUp` / `PageDown`. Click a switch to choose its Sound, drag it to move it, or hover and click `×` to clear it.

VoLum does not switch banks with Bank Select (CC 0/32) messages, and does not use MIDI notes, pitch bend, MIDI Learn or MIDI output.

## Tuner And Metronome

![VoLum tuner](user-guide-tuner.png)

Open the tuner with its toolbar button or `T`. Your guitar is muted while it is open. Close it with `Esc` or a click outside.

![VoLum metronome](user-guide-metronome.png)

Open the metronome with its toolbar button or `M`. Switch it on, set the tempo (30 to 300 BPM) and volume, and choose `1/4`, `2/4`, `3/4`, `4/4` or `6/8`.

## Your Own Amps, IRs And Pedals

VoLum loads your own NAM captures and impulse responses. Imports are copied into VoLum's library, so they keep working if you move the originals. The standalone app and every plug-in share this library.

### Custom Amps

![VoLum custom amp builder](user-guide-custom-amp.png)

1. Click **+** beside **Custom** on the right of the amp scale.
2. Name the amp, choose one of the thirteen animated fractal faces in the scrollable **ART** gallery, and click **+ Add .nam files**.
3. Give each file a cab slot and a channel. Files named like `V30-MyAmp-2.nam` fill this in for you: cab first (`AMP`, `DI` or `DIRECT` mean no cab), channel number last.
4. Click **Save amp**.

Open **Custom** to browse up to 32 amps at a time. Use the pen and bin icons to edit or delete an amp. Scroll with the wheel or drag the scrollbar. Pick an amp to load it, or use **Factory** or `Esc` to close the shelf without changing amps.

### Custom IRs

![VoLum custom IR menu](user-guide-custom-ir.png)

A custom IR replaces the cab, so the current channel needs a No Cab capture. Every bundled amp has one; on a custom amp, use a channel with a file that starts with `AMP`, `DI` or `DIRECT`. On other channels the Custom IR button is greyed out.

1. Click **Custom IR** in the cab row.
2. Click **Manage custom IRs...**, then **+ Import IR (.wav)**.
3. Pick the IR from the **Custom IR** menu.

VoLum checks that an import is a readable WAV before copying it into the library. You can pick several files at once. Long file names are shortened in the middle, so `Cab_..._1` and `Cab_..._2` stay apart; a name that is already taken gets a number, and only a file that is already in your library is skipped. Custom pedals work the same way.

To shape an IR, click the **gear** on its row in **Manage custom IRs**: **Level**, **Low cut** and **High cut**.

### Custom Pedals

![VoLum custom pedal menu](user-guide-custom-pedal.png)

In the NAM pedal menu, click **Manage custom pedals...**, then **+ Import pedal (.nam)**. Your pedals appear under **CUSTOM**.

### Deleting Content

If you delete something that is playing, VoLum moves on: a deleted amp falls back to a bundled one, a deleted pedal leaves its slot empty, and a deleted IR returns to a stock cab: cab 1 on a bundled amp, the current channel's stock cab on a custom amp, or one on another channel if the current channel has none (No Cab only if the amp has no stock cab). VoLum asks first.

## Back Up And Share With Packs

![VoLum Pack export](user-guide-pack-export.png)

A Pack is one `.volumpack` file with your custom amps, IRs, pedals and presets. Use it to back up your library, move it to another computer, or share part of it. Open **Settings > SYSTEM** and click **Export Pack...** or **Import Pack...**.

### Export

- **Everything:** your whole library and your PLAY program list. From the standalone app it also carries your machine settings.
- **Sounds:** the presets you tick.
- **A whole amp:** a custom amp with all its presets.

**ALSO INCLUDING** lists what your choice needs, like an IR or a pedal. It always goes along, so nothing arrives broken.

### Import

![VoLum Pack import preview](user-guide-pack-import.png)

The preview lists everything in the Pack. Untick what you do not want. Each row says what will happen: **Add**, **Replace**, **Keep mine**, **Reloads** (playing now) or **Skip**. An entry whose file the Pack does not carry is listed as **Skip** too and is not imported. Your library holds up to 64 custom pedals; a Pack that needs more slots than are left is refused before anything changes.

VoLum knows an item by its identity, not its name. If the Pack holds the very same item you already have (for example, your own amp from a backup), the merge mode decides which version wins. A different item that only shares a name with one of yours is added beside it, and you keep both.

An **Everything** Pack offers three merge modes:

- **Overwrite:** the Pack's version wins. Your other items stay.
- **Add:** your version wins. Only new items are added.
- **Reset:** the Pack replaces your library; anything not in it is deleted. Only available while every item is ticked.

A **Sounds** or **A whole amp** Pack always merges like Overwrite and never deletes anything.

**PLAY list and machine settings:** in the standalone app, an Everything Pack restores them (last amp, scenes, Lite, calibration, Output mode, MIDI slots) only if you tick **Also restore machine settings**, which starts unticked. A plug-in has no such box: there an Everything Pack always replaces your PLAY list. If you untick some items first, only the PLAY switches that hold the Sounds you kept are imported and your other switches stay (**Also restore machine settings** still restores the Pack's whole list).

Before importing, VoLum keeps your previous library as `volum-content.json.packbak`. A damaged Pack changes nothing.

## Settings

Open Settings with the gear or `H`; close it the same way, with `Esc`, or by clicking outside.

### SIGNAL Tab

![VoLum Settings, SIGNAL tab](user-guide-settings-signal.png)

- **Input calibration:** enter your interface's input level in dBu and switch on **Calibrate input**. This only works with captures that store their capture level; the bundled amps do not, so the card says "This model has no capture level".
- **Output mode:** **Raw**, **Normalized** (default, similar loudness for all amps) or **Calibrated**. Calibrated needs a capture that stores its output level, so it stays off for the bundled amps. The standalone app keeps your choice for the next launch; in a DAW the project stores it.
- **Performance:** **FULL** (default) or **LITE**, which uses less CPU at slightly lower quality. **Animate art in PLAY** switches the moving art on or off.
- **Audio & MIDI devices...** (standalone only) opens the device window.

### MIDI Tab

See [MIDI Foot Controllers](#the-midi-tab).

### SYSTEM Tab

![VoLum Settings, SYSTEM tab](user-guide-settings-system.png)

- **Keyboard shortcuts** and **Model information**.
- **Back up your library:** **Export Pack...** and **Import Pack...** (see [Packs](#back-up-and-share-with-packs)).
- **About:** version, **Read the manual**, and the update check.

### Update Checks And Privacy

VoLum checks for a new release at most once a day. A gold dot on the gear means one is available; Settings links to the release page. VoLum never downloads or installs anything itself, and the check sends no tracking data. Turn it off with **Check for updates automatically**. On Linux the check loads libcurl when that library is installed, and stays off when it is missing.

### Audio & MIDI Devices (Standalone)

Open the window with **Audio & MIDI devices...** on the SIGNAL tab (or `Ctrl+,` on Windows, **VoLum > Preferences...** on macOS). Choose the driver, the input and output devices, the sample rate, the buffer size and the MIDI input. Use one mono input for the guitar. A smaller buffer means less delay but more CPU load. On Linux the drivers are ALSA, JACK and PulseAudio; see [Linux](#linux).

## Using VoLum In A DAW

- VoLum runs as a VST3, and as an AU on macOS (Logic Pro and GarageBand need the AU). On Linux it is a VST3; see [Linux](#linux).
- A new plug-in starts with the amp settings from your standalone app. After that, the DAW project keeps its own settings.
- Your custom library and PLAY program list are shared by every VoLum on the computer.
- In a plug-in, `B` switches the selected pedal on and off, so `Space` stays free for play/stop.
- VoLum reports its delay to the DAW, which compensates for it.

## Linux

Linux support is a beta for 64-bit PCs (x86_64).

### Install

Download `VoLum-<version>-linux-x86_64.tar.gz`. Unlike the Windows and macOS assets, the name has no leading `v`. Extract it and run `install.sh` from that folder:

```bash
tar -xzf VoLum-<version>-linux-x86_64.tar.gz
cd VoLum-<version>-linux-x86_64
./install.sh
```

The archive holds `VoLum` (the standalone), `resources/`, `VoLum.vst3/`, `VoLumRigs/`, `install.sh`, a desktop file, an icon, `LICENSE` and `THIRD_PARTY_LICENSES.md`. `./VoLum` in that folder starts the app. `install.sh` is what a host and the application menu need.

`./install.sh` installs for the current user:

- the VST3 at `~/.vst3/VoLum.vst3`
- a launcher at `~/.local/bin/VoLum`
- the app, its resources and the bundled rigs in `$XDG_DATA_HOME/VoLum` (when that variable is unset or not an absolute path, `~/.local/share/VoLum`)
- a menu entry at `$XDG_DATA_HOME/applications/VoLum.desktop` (default `~/.local/share/applications/VoLum.desktop`)

`./install.sh --system` installs under `/usr/lib/vst3`, `/usr/local/bin`, `/usr/share/VoLum` and `/usr/share/applications`. Run it as root. The script does not elevate; without root, `--system` stops before it writes.

`./install.sh --uninstall` removes that user's VST3, launcher, app, bundled rigs and menu entry. The library, settings and log stay; a data folder left empty is removed. `./install.sh --system --uninstall` removes the system install.

GTK 3 is required for the standalone only. When it is missing, `install.sh` still installs the VST3 and prints the package name: `libgtk-3-0` on Ubuntu 22.04, `libgtk-3-0t64` on Ubuntu 24.04, `gtk3` on Fedora.

### Requirements

- **CPU:** x86_64. This beta has no ARM build.
- **glibc:** built on Ubuntu 22.04 (glibc 2.35), so the system needs glibc 2.35 or newer. The same archive was installed, the standalone was started, and the install was removed in Ubuntu 22.04, Ubuntu 24.04 and Fedora containers.
- **Display:** X11, or XWayland on a Wayland desktop. The standalone quits when there is no X display. Native Wayland is outside this beta.
- **Libraries:** the VST3 needs X11, OpenGL, fontconfig and FreeType. The standalone also needs ALSA, GTK 3 and libXi. JACK (`libjack.so.0`), PulseAudio (`libpulse-simple.so.0`) and libcurl (the update check) are loaded only when they are installed.

### Audio And MIDI

Open **Audio & MIDI devices...** on the SIGNAL tab. The list always includes **ALSA**. **JACK** appears when `libjack.so.0` loads, and **PulseAudio** when `libpulse-simple.so.0` loads. PipeWire has no row of its own: choose JACK or PulseAudio, and VoLum uses that system's JACK or Pulse layer. A saved driver whose library is missing falls back to ALSA.

`~/.local/bin/VoLum --list-audio-devices` prints the drivers, their devices and the ALSA MIDI inputs. The JACK client is named `VoLum`. The choice is saved in `settings.ini` in the [library folder](#your-library).

Standalone MIDI inputs are ALSA sequencer ports. A JACK MIDI port is not one of them. Program Change and the Recall CC recall Sounds from that port, and **One channel** applies as on the other standalone builds.

### The VST3 In A Host

A user install puts the plug-in at `~/.vst3/VoLum.vst3`. `--system` puts it at `/usr/lib/vst3/VoLum.vst3`. Inside the bundle the plug-in file is `Contents/x86_64-linux/VoLum.so`. Rescan plug-ins in the host. Open and Save use the desktop file portal, then zenity, then kdialog.

### Your Library

`$XDG_DATA_HOME/VoLum`, or `~/.local/share/VoLum` when that variable is unset, empty or relative. The same folder holds `volum-settings.json`, `settings.ini`, the custom library in `content`, `volum.log`, `volum-dual-amp-settings.json` and `volum-update-state.json`. See [Where VoLum Keeps Your Files](#where-volum-keeps-your-files).

### Known Limitations

- This is a beta.
- The editor and the standalone use X11. A Wayland desktop needs XWayland. Native Wayland is outside this beta.
- Latency on particular hardware is not certified.
- This beta ships a VST3 and a standalone app. AU, CLAP, LV2 and an ARM build are outside it.
- Standalone MIDI needs the ALSA sequencer. A kernel built without it lists no MIDI inputs. JACK MIDI does not reach the standalone.
- The device window is a plain system dialog, not the dark Settings skin.
- With no desktop file portal, zenity or kdialog, Open and Save have nothing to ask.
- With no libcurl, the update check stays off. VoLum still runs.

## Keyboard Shortcuts

Keys work when no text box is open.

**Everywhere**

| Key | Action |
| --- | --- |
| `P` | Switch between BUILD and PLAY |
| `T` / `M` / `H` | Tuner / metronome / Settings |
| `Ctrl+S` | Save a preset or Sound |
| `Esc` | Close the open panel or menu |

**BUILD**

| Key | Action |
| --- | --- |
| `1` / `2` / `3` | Focus PRE / AMP / POST |
| `Up` / `Down` | Previous / next amp |
| `Left` / `Right` | AMP: previous / next channel. PRE and POST: previous / next pedal |
| `Tab` / `Shift+Tab` | Next / previous pedal; in Dual Amp, MAIN / SUPPORT |
| `S` / `Shift+S` | Next / previous cab |
| `Enter` | Select a knob |
| `Space` (standalone), `B` (plug-in) | Switch the selected pedal on or off; in AMP, Dual Amp |

**Selected knob**

| Key | Action |
| --- | --- |
| `Up` / `Down` | Turn the knob (`Shift` for small steps) |
| `Left` / `Right` | Select the previous / next knob |
| `Enter` | Type an exact value |
| `Delete` / `Backspace` | Reset to default |
| `Esc` | Deselect the knob |

**PLAY**

| Key | Action |
| --- | --- |
| `Up` / `Down`, `Left` / `Right` | Previous / next Sound |
| `1` to `8` | Toggle the eight stomps |

## Troubleshooting

- **"Output safety active - lower output or wet mix" in the footer:** turn down the amp **OUTPUT**, Delay **MIX** or Reverb **MIX**.
- **No sound with the tuner open:** that is on purpose; close the tuner.
- **Dual Amp sounds thin:** toggle **Ø** on the SUPPORT side.
- **Foot controller ignored in a DAW:** send the Recall CC (102) instead of Program Change, and check the channel on the MIDI tab.
- **Interface unplugged at start:** VoLum opens without audio. Connect the interface and restart VoLum.
- **Windows: no 48 kHz on your interface:** some interfaces (for example the UA-2X2) offer no 48 kHz with DirectSound. Use ASIO instead, with the vendor's driver or ASIO4ALL.
- **Windows: VoLum says another copy is already running:** end that copy in Task Manager and start VoLum again.
- **macOS: an AU from an older VoLum misbehaves after updating:** remove it from the track and insert it again.
- **macOS: the plug-in does not show up after installing from a zip:** see the [README](../README.md#important-security-notice).
- **Linux: the standalone quits immediately:** it needs an X display (X11 or XWayland) and GTK 3. `install.sh` names the GTK package and still installs the VST3.
- **Linux: the MIDI list is empty:** the standalone uses the ALSA sequencer. A kernel without it has no ports to offer.

## Where VoLum Keeps Your Files

| What | Windows | macOS | Linux |
| --- | --- | --- | --- |
| Settings | `%LOCALAPPDATA%\VoLum\volum-settings.json` | `~/Library/Application Support/VoLum/volum-settings.json` | `$XDG_DATA_HOME/VoLum/volum-settings.json` (default `~/.local/share/VoLum/volum-settings.json`) |
| Custom library | `%LOCALAPPDATA%\VoLum\content` | `~/Library/Application Support/VoLum/content` | `$XDG_DATA_HOME/VoLum/content` |
| Diagnostic log | `%LOCALAPPDATA%\VoLum\volum.log` | `~/Library/Application Support/VoLum/volum.log` | `$XDG_DATA_HOME/VoLum/volum.log` |

## Report A Bug Or Request A Feature

Open an [issue on GitHub](https://github.com/guitarlum/VoLum/issues/new/choose). Use **Bug report** for crashes or wrong behaviour and **Feature request** for ideas. Attach `volum.log` (see [Where VoLum Keeps Your Files](#where-volum-keeps-your-files)) if you can.
