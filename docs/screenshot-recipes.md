# VoLum Screenshot Recipes

Reproducible recipe for regenerating every `docs/user-guide-*.png`. The standalone
app is the source of truth for state, so we ship a deterministic **seed** (a known
`volum-settings.json` + dual-amp sidecar + custom-content library) and drive the
UI with the small capture harness under `NeuralAmpModeler/scripts/`.

The screenshots are shared: both `user-guide.en.md` and `user-guide.de.md`
reference the same PNGs, so one capture pass covers both languages.

For a full CUSTOM page (scrollbar, many amps) that the seed library does
not reach, launch a **debug** build with `VOLUM_SEED_CUSTOM_AMPS=N`. That calls
`volum::custom::AddCustomAmp` in `VoLumCustomContentApi.h` into a temp sandbox
and never touches the real content store. The `+` builder overlay is not
scriptable with `win-click.ps1`; do not try to complete it from the harness.

To review the update badge, About pill, and footer reminder without a real
release, launch with `VOLUM_FAKE_UPDATE=1`. That injects an in-memory 2.0.0
manifest and does not write `volum-update-state.json`.

To capture the PLAY art "playing" look without a guitar, launch with
`VOLUM_PLAY_FAKE_PEAK=<level>` (set it before `.ui-sandbox-launch.ps1`; the
launched app inherits it). `-12` or `-12dB` is dBFS, a value from `0` to `1` is
the meter norm, and `0` is silence. It pins the IN level the PLAY surface sees
(IN meter and art glow); audio is untouched, and without the variable nothing
changes. Wait about 2 s after entering PLAY before capturing, so the lamp has
settled. Silence must match the static art (`VOLUM_ART_ANIM_DEBUG=<art>:off`); `-12` is the full look.

To capture a PLAY art at a fixed motion frame, launch with
`VOLUM_ART_ANIM_DEBUG=<art>[:<energy>|off[:<time>|run[:<pick>]]]` (Release too; see
section 3c). It replaces the art in every PLAY stage panel and ignores audio, the
Settings toggle and the per-art registry flag; nothing else changes, and without
the variable nothing changes at all.

Canvas clicks and captures go through `scripts/ui-drive.ps1` (client pixels, one
process per shot). Clicks always run before Keys in the same call: do not put
`{ESC}` in `-Keys` with a menu-opening `-Clicks`, or the menu closes before
capture. Do not chain `win-click.ps1` then `capture-volum-canvas.ps1`:
foreground is lost between processes and PrintWindow returns a blank canvas.
`win-click.ps1` stays window-relative for ad-hoc probes.

To run Pack export / import without the native Save / Open dialog (a locked
workstation cannot drive either), launch with `VOLUM_PACK_SAVE_PATH=<file>` and/or
`VOLUM_PACK_OPEN_PATH=<file>`. Export... then writes that file and Import Pack...
opens it, through the same code the dialog path runs; unset or empty, the
dialogs come back. Every export, open and import also logs a `[pack]` line in
`volum.log`. `e2e-standalone-win.ps1 -Scenario pack -ShotsDir <dir>` drives the
whole round trip this way and saves the overlays as `06-*.png`.

macOS standalone shots come from CI, not from a desktop: the `macOS standalone e2e`
job (`NeuralAmpModeler/scripts/e2e-standalone-mac.sh`, CI or `--throwaway-vm` only)
launches the installed app on an empty temp `HOME` and uploads artifact
`mac-e2e-shots`: `01-play` (with the "Tweak your sound" note), `02-build` (P key),
`03-settings-signal`, `04-settings-midi`, `05-settings-system`. They are
`screencapture -l` window captures (title bar included, non-Retina 1x); clicks use
the canvas points above, mapped onto the window's bottom 900x600 points.

Pack Open/Save dialogs are separate `#32770` windows. Default `ui-drive.ps1`
ForceFront cancels iPlug `PromptForFile` and the import overlay shows **No Pack
opened.** Write the seed Pack first, then
`ui-drive.ps1 -Clicks "718,346" -PackOpen <seed.volumpack>`. That pastes via the
clipboard; do not SendKeys an 8.3 path (`~` is ALT).

## 0. Prerequisites

- Build the standalone (Release x64): `pwsh NeuralAmpModeler/scripts/run-app-win.ps1`
  (or build target `NeuralAmpModeler-app`). Exe lands at
  `NeuralAmpModeler/build-win/app/x64/Release/VoLum.exe`.
- Harness scripts (Windows PowerShell 5.x):
  - `scripts/ui-drive.ps1 -Clicks "cx,cy" -Out <png>` - canvas click + capture.
    `-PackOpen <file>` completes the native Open dialog without ForceFront.
  - `scripts/capture-volum-canvas.ps1 -OutPath <png>` - crops the client canvas
    to match the docs framing (~900x600 at the default window size).
  - `scripts/win-key.ps1 -Keys "<SendKeys>"` - sends keys (`1`/`2`/`3`, `{UP}`,
    `{DOWN}`, `{LEFT}`, `{RIGHT}`, `{TAB}`, `{ENTER}`, `{ESC}`, `t`, `m`).
  - `scripts/win-click.ps1 -X <x> -Y <y>` - clicks a window-relative pixel.
  - `scripts/win-screenshot.ps1` - full-window capture + a dark-pixel sanity check.

Docs recapture on this machine must drive the sandbox, not the real library.
`scripts/.ui-sandbox-launch.ps1 -Reseed` copies the seed into
`%TEMP%\volum-ui-sandbox\VoLum`, redirects `LOCALAPPDATA`, and writes `pid.txt`.
`ui-drive.ps1` refuses to click unless that pid is the running VoLum. Comp/Pitch
deltas are sandbox JSON edits between launches without `-Reseed` (do not write
them into the committed seed: the main shot stays Comp off, Pitch off).

If you install the seed over a live library instead, it OVERWRITES that library.
Back it up first:
```powershell
Copy-Item "$env:LOCALAPPDATA\VoLum" "$env:LOCALAPPDATA\VoLum-backup" -Recurse -Force
```
Restore it when done by copying the backup back over `$env:LOCALAPPDATA\VoLum`.

## 1. Install the seed

Copy the seed over the live library, then launch:

```powershell
$dst = "$env:LOCALAPPDATA\VoLum"        # macOS: ~/Library/Application Support/VoLum
Copy-Item docs/screenshot-seed/volum-settings.json          "$dst\" -Force
Copy-Item docs/screenshot-seed/volum-dual-amp-settings.json "$dst\" -Force
Copy-Item docs/screenshot-seed/content "$dst\" -Recurse -Force
```

To write the Pack the import shot opens, without the OS Save As dialog:

```powershell
$env:VOLUM_WRITE_SEED_PACK = "$env:TEMP\volum-docs\seed.volumpack"
pwsh NeuralAmpModeler/scripts/run-tests-win.ps1 -Filter "Screenshot-seed library WritePacks"
```

Do not commit the `.volumpack`.

The seed pre-dials the feature amps to sensible "some effects on, never all"
scenes (both NAM slots assigned — empty `+` is a fail) and seeds the
bring-your-own library:

- `THC Sunset` (lastAmpIdx 14, User preset **Sunset Crunch**): NAM1 Klon + NAM2
  Halcyon TS engaged, Hall reverb on, Pitch/Comp off. BUILD main shot, PRE, Pitch,
  Presets, Tuner, Metronome.
- `Soldano SLO100` (13): Compressor + Klon + Halcyon TS engaged, pitch off.
  PLAY start board / picker / board.
- `Orange ORS100 1972` (11): both NAM assigned but bypassed; Digital delay +
  Hall reverb on, tremolo off. POST / Chorus / Tremolo.
- `Marshall 2204 1982` (7): dual-amp on with `Marshall JMP 2203` as SUPPORT;
  both NAM assigned but bypassed.
- Custom library: amp "Monomyth Skeleton Key" (DIRECT + V30 on ch1, G12 on ch2),
  pedal "5000$ Klon", IR "Marshall 4x12 _ Royer", SLO100 User bank plus THC
  **Sunset Crunch**.

## 2. Geometry

At the default launch size the window is ~916x659 and the captured canvas is
900x600. `win-click.ps1` wants window-relative pixels; canvas point (cx,cy) maps
to roughly window (cx+8, cy+51). The 1.3.0 capture loop clicks **canvas**
coordinates: header toggle `(743, 22)`, gear `(869, 22)`, preset bar `(539, 23)`
(ink band, not the cab row -- F5 is the control's feature name, not a capture
key; F5 opens the tuner). Settings tabs SIGNAL / MIDI / SYSTEM `(300, 113)` /
`(450, 113)` / `(600, 113)`. In BUILD the star map sits above y 322 and the signal line below it.
Map buttons: **FACTORY** `(43, 64)`, **CUSTOM** `(111, 64)`, **KEEP PEDALS** `(208, 64)`, **A/B** `(293, 64)`.
Below the map every setting is on screen all the time. The amp strip lies at y 326-377,
the eight pedal columns below it: PITCH, COMP, NAM 1, NAM 2 from x 36, CHORUS, DELAY,
REVERB, TREM from x 411. A click on a pedal's name (y 399) or picture (y 428) switches it;
a mode is a word at y 450-475; the NAM pedal names at y 462 open their menu. `1` PRE /
`2` AMP / `3` POST move the keyboard focus; amps
switch with `{ESC}` then `{UP}`/`{DOWN}` (clean to high gain, then your own amps).

`win-key.ps1` only lands while VoLum is the foreground window, and merely
launching it is not enough: click into the window once (`win-click.ps1`) before
the first key, or the whole key sequence goes nowhere and the capture silently
shows the wrong state. A capture that comes back uniformly light grey is the same
symptom - the GL surface was never composited because the window was not in
front. A **locked workstation** produces exactly that, for every shot, with no
other symptom: `PrintWindow` hands back DWM's last composited surface, and while
LogonUI owns the desktop there is none. Check `Get-Process LogonUI` before
blaming the recipe, then either unlock or use the `-Locked` mode below.

### 2b. Locked-screen capture (`ui-drive.ps1 -Locked`)

`-Locked` drives VoLum through window messages and captures from inside the app,
so it works the same with the workstation locked or unlocked. It needs VoLum
started with `VOLUM_SELF_CAPTURE_DIR` (`.ui-sandbox-launch.ps1` sets it to
`%TEMP%\volum-ui-sandbox\capture`); without that variable the capture control is
never attached.

```powershell
pwsh NeuralAmpModeler/scripts/.ui-sandbox-launch.ps1 -Reseed
pwsh NeuralAmpModeler/scripts/ui-drive.ps1 -Locked -Clicks "869,22;300,113" -Out shots\signal.png
pwsh NeuralAmpModeler/scripts/ui-drive.ps1 -Locked -Keys "{ESC};^s" -Out shots\save-dialog.png
pwsh NeuralAmpModeler/scripts/ui-drive.ps1 -Locked -Keys "{END} 2" -Out shots\save-dialog-typed.png
```

- Clicks are canvas pixels, scaled to the plug window's client width / 900.
- `-Keys` takes the SendKeys subset: `^` Ctrl, `+` Shift, `%` Alt, `{ESC}`
  `{ENTER}` `{TAB}` arrows `{HOME}` `{END}` `{BS}` `{DEL}` `{F1}`..`{F12}`,
  `{X n}` repeats, other characters are typed. Modifiers reach VoLum by sharing
  its key state for each stroke (`AttachThreadInput`).
- The PNG is the GL framebuffer at client resolution (900x600 at 100% scale),
  read after every control drew. Anything iPlug draws outside the control list
  (corner resizer, tooltips, native Open/Save dialogs) is missing, and
  `-PackOpen` is refused: launch with `VOLUM_PACK_OPEN_PATH` instead (see above).
- Each call is one shot; state carries over between calls because the app keeps
  running.
- `-Drags "x1,y1>x2,y2[>x3,y3]"` presses, drags through the points with the
  button held and releases (after `-Clicks`, before `-Keys`). `-HoldLastDrag`
  keeps the last one held until after the capture, for a drag-in-flight shot.
  Settings MIDI footswitch: switch centres are x 162 / 354 / 546 / 738 at
  y 412 (row 1) / 497 (row 2); the bank arrows are `(84, 353)` and `(202, 353)`.
- Hover states cannot be captured locked: the real cursor is not over the
  window, so `TrackMouseEvent` posts `WM_MOUSELEAVE` straight after the move.

The Settings tab strip is sized to content and centred, so tab x positions move
when the number of tabs changes. It is three tabs wide since 1.3.0: window x
308 / 458 / 608 for SIGNAL / MIDI / SYSTEM at y 164.

## 3. Per-shot recipe

Launch fresh (`.ui-sandbox-launch.ps1`; wait ~6s) before each group. Pass `-Reseed` as a switch (`& script -Reseed`); a quoted `"-Reseed"` string is bound positionally and silently skips the reseed. All
capture with `capture-volum-canvas.ps1 -OutPath docs/user-guide-<name>.png`.

| PNG | Amp / how to reach | State delta from seed | Transient step |
| --- | --- | --- | --- |
| `user-guide-play-start.png` | Soldano SLO100 (`lastAmpIdx` 13), library with no `midiSoundMap` key | the PLAY pre-fill: `.ui-sandbox-launch.ps1 -Reseed` always writes a map, so close VoLum, delete the `midiSoundMap` key from `%TEMP%\volum-ui-sandbox\VoLum\content\volum-content.json`, and relaunch `.ui-sandbox-launch.ps1` without `-Reseed` | canvas: empty click `(10,10)` then toggle `(743, 22)` into PLAY. Fail the shot unless the rail holds exactly 00 The bestest Clean, 01 SLO Crunch, 02 Modern Rhythm, 03 Crack the Skye, 04 Ampete Lead, **+** reads **+ Add this sound**, and no PLAY\|BUILD words are in the header |
| `user-guide-play-picker.png` | Soldano, after one User Sound is LIVE | map slot 0 to a saved User Sound | from the empty board (`.ui-sandbox-launch.ps1 -Reseed -EmptyMap`, then set `lastAmpIdx` 13 in the sandbox `volum-settings.json` while VoLum is closed and relaunch; a stored midiSoundMap key, even an empty one, is never pre-filled; a missing key is): `-Clicks "10,10;743,22"`, **+ Add this sound** `(450, 324)` opens the Save preset dialog (type a name and `{ENTER}` via `-Keys`; the Sound then goes LIVE on the rail), then rail **+ Add Sound** `(803, 160)`. Picker: PROGRAM next-free, User heading `(450, 264)` expanded |
| `user-guide-play.png` | Soldano SLO100 | slots 0–2 = Crunch Rhythm / Lead Boost / Clean Verb, slot 0 LIVE | canvas toggle `(743, 22)` if you are in BUILD. Fail if **+** is not **+ Add Sound** or if a safety banner is visible. PLAY IN/OUT should read in the same ballpark as BUILD. Drag a rail row onto another to swap; drop in the gap to slide Sounds along existing program numbers |
| `user-guide-main.png` | THC Sunset (seed lastAmpIdx 14, AMP view, **Sunset Crunch**) | none | none; if a custom amp is focused, open **FACTORY** `(43, 64)` and click the THC Sunset star. Compact pill left of tuner. Fail if NAM 2 is an empty `+` or the preset bar is not Sunset Crunch |
| `user-guide-settings-signal.png` | any | none | canvas gear `(869, 22)`; Settings opens on the tab it was left on, so click **SIGNAL** `(300, 113)` |
| `user-guide-settings-midi.png` | any | `.ui-sandbox-launch.ps1 -Reseed`: programs 0, 1, 2, 4 assigned and 6 pointing at a preset id that does not exist (`preset_gone_forever`), so footswitch bank 1 shows assigned, empty **+** and a red **Invalid slot** switch; switch 002 is Ampete One's first Factory preset, **Ampete Rhythm** | toggle PLAY `(743, 22)`, click rail row 00 `(800, 105)` so switch 000 lights **LIVE**, toggle back `(743, 22)`, gear `(869, 22)`, **MIDI** `(450, 113)`. Fail if a switch name is cut mid-word without an ellipsis or LIVE is missing |
| `user-guide-settings-system.png` | any | none | from Settings, click **SYSTEM** `(600, 113)`. Both **Back up your library** help lines stay inside the card |
| `user-guide-pre.png` | THC Sunset | `preCompActive=true` (hero keeps Comp off) | `1` (keyboard on COMP). Fail if either NAM slot is empty |
| `user-guide-pre-pedal.png` | THC Sunset | none | `-Clicks "262,462"` (the pedal name in the NAM 1 column opens the chooser) |
| `user-guide-pitch-transpose.png` | THC Sunset | `prePitchActive=true, prePitchMode=0, prePitchSemitones=-2, prePitchTransChar=2`; Comp off; both NAM still assigned | none |
| `user-guide-pitch-octaver.png` | THC Sunset | `prePitchActive=true, prePitchMode=1, prePitchOctDown=0.8, prePitchVoicing=1`; Comp off; both NAM still assigned | none |
| `user-guide-presets.png` | THC Sunset | none (Sunset Crunch bank) | `-Clicks "539,23;450,77;450,143"`: preset bar, expand FACTORY, expand USER (it moves down two rows once FACTORY is open). Menu must show Default, FACTORY Sunset Crunch and Sunset Clean, USER Sunset Crunch, Manage |
| `user-guide-post.png` | ORS100 (lastAmpIdx 11) | none | `3` (keyboard on DELAY). Fail if either NAM slot is an empty `+` |
| `user-guide-chorus.png` | ORS100 | `postChorusActive=true` | none. The seed stores no Chorus voice, so it opens on the default: fail if it is not ENSEMBLE |
| `user-guide-tremolo.png` | ORS100 | `postDelayActive=false, postTremoloActive=true, postTremoloMode=1` | none |
| `user-guide-dual-amp.png` | Marshall 2204 (lastAmpIdx 7) | none (dual on in sidecar) | `2` (AMP). Fail if either NAM slot is empty |
| `user-guide-custom-amp.png` | Monomyth (**CUSTOM** `(111, 64)`, then its star `(501, 175)`) | none | click pen icon `(487, 253)` to open builder |
| `user-guide-custom-ir.png` | Monomyth (ch1) | none | click **Custom IR** in the amp strip `(588, 340)` |
| `user-guide-custom-pedal.png` | Monomyth | none | click **Choose a pedal** in the empty NAM 1 column `(262, 520)`. The chooser (CUSTOM **5000$ Klon** + **Manage custom pedals...**) is the shot |
| `user-guide-tuner.png` | THC Sunset | none | key `t`. Background is the filled BUILD view |
| `user-guide-metronome.png` | THC Sunset | none | key `m`. Background is the filled BUILD view |
| `user-guide-pack-export.png` | any (Soldano map as in PLAY board) | none | canvas gear `(869, 22)`, **SYSTEM** `(600, 113)`, **Export Pack...** `(525, 346)`, scope **Sounds** `(250, 173)`, tick first Sound `(198, 228)`. Fail if the companion band is missing or still says `Also including:` |
| `user-guide-pack-import.png` | any | `$env:VOLUM_WRITE_SEED_PACK="$env:TEMP\volum-docs\seed.volumpack"` then `run-tests-win.ps1 -Filter "Screenshot-seed library WritePacks"`; do not commit the Pack | canvas gear / SYSTEM, then `ui-drive.ps1 -Clicks "718,346" -PackOpen $env:TEMP\volum-docs\seed.volumpack`. Fail on **No Pack opened.** |

State deltas are edits to the focused amp's block in `volum-settings.json` between
launches (close the app, edit the JSON with the same key names shown above, then
relaunch). Everything else is reachable from the seed with the transient step.

## 3b. PLAY/MIDI drag UAT (1.3.0-round)

Does not recapture a docs PNG. Proves meters plus swap/insert on the live exe
without writing the real library.

1. `pwsh NeuralAmpModeler/scripts/run-app-win.ps1` (builds and opens the standalone).
2. Stop that instance, then
   `pwsh NeuralAmpModeler/scripts/.ui-sandbox-launch.ps1 -Reseed -DocMap`
   so the three-Sound Soldano map is in `%TEMP%\volum-ui-sandbox`.
3. Canvas toggle `(743, 22)` into PLAY if the header still shows the PLAY glyph.
4. Fail if PLAY IN/OUT do not share BUILD's dB ballpark (a −12 dBFS peak should
   fill most of the ladder, not ~25%).
5. `pwsh NeuralAmpModeler/scripts/win-drag.ps1` a rail row onto another assigned
   row: program numbers stay, Sounds swap.
6. Drag into the gap between two rows: Sounds slide along the existing PCs;
   holes stay absent.
7. Settings -> MIDI `(869, 22)` then `(450, 113)` shows the same Sounds on the
   same program numbers (footswitch bank 1) after the drag.

## 3c. PLAY art motion frames (energy 0 / 0.5 / 1)

Does not recapture a docs PNG. Shoots one art at a chosen energy, motion time
and pick, for review of an art's animation (`NeuralAmpModeler/art/`) or its
silence identity.

`VOLUM_ART_ANIM_DEBUG=<art>[:<energy>|off[:<time>|run[:<pick>]]]`:

| Field | Values |
| --- | --- |
| `art` | `0`-`14` = factory amp index in catalog order (`5` H&K TriAmp, `13` Soldano), `c0`-`c12` = custom-art style, or `r0`-`r1` = reserved Maple pair (Apollonian Orbit, Penrose Prism) |
| `energy` | `0`-`1` (glow, bloom and motion as if playing at that level); `off` = the static art, exactly what the toggle-off path draws |
| `time` | motion seconds (default `0`); `run` = let the motion clock run live |
| `pick` | `0`-`1` (default `0`); above 0 also stamps one pick 0.05 s ago |

```powershell
$env:VOLUM_ART_ANIM_DEBUG = "13:0.5:2.5"     # Soldano, half level, 2.5 s into its motion
pwsh NeuralAmpModeler/scripts/.ui-sandbox-launch.ps1 -Reseed
pwsh NeuralAmpModeler/scripts/ui-drive.ps1 -Locked -Clicks "10,10;743,22" -SettleMs 2500 -Out shots\soldano-0.5.png
```

- Energy 0 / 0.5 / 1: `<art>:0:<t>`, `<art>:0.5:<t>`, `<art>:1:<t>`; add `:1` for a pick.
  A few time steps (`:1:2.5`, `:1:4`, `:1:6`) show the motion itself.
- Silence identity: `<art>:0:7.3` must match `<art>:off` within 2/255 per channel
  inside the art (for any time). Compare the paint rect, not the whole canvas:
  the PLAY corona pulses on its own.
- Dual lanes: set `lastAmpIdx` 7 (Marshall 2204) in the sandbox settings first;
  both lanes then show the debug art at the lane width.
- Cost: add `VOLUM_ART_ANIM_PERF=1`. Each panel then shows `art <avg> ms (peak <max>)
  prep <ms>` for its animator's `Draw`, and every 120 frames writes an `[art]` line
  with the same numbers to `volum.log` (the sandbox log is
  `%TEMP%\volum-ui-sandbox\VoLum\volum.log`). Use `<art>:1:run` and `<art>:1:run:1`
  and wait ~5 s so a full window is in. Budget: average 1.5 ms, peak 2.5 ms at
  900x600 mono; a resting art stays under 0.15 ms.
- Whole-frame cost: `VOLUM_FRAME_PERF=<ms>` (Windows and Linux standalone) writes a
  `[frame] draw <total> ms  regions <n>  [<per region>]` line to `volum.log` for
  every painted frame that took at least `<ms>` (`0` logs all). Each region pays
  one GPU sync, so compare region times rather than totals of frames with a
  different region count. Drive input without `ui-drive.ps1` while measuring: a
  self-capture repaints the whole window.

## 4. Verify + restore

- Eyeball each PNG: input/output should read `0.0 dB` (never `-20`/`-inf`), and a
  reasonable subset of effects should be lit (never all off, never all on).
- Layout audit (second pass, not the shooter): fail the shot if any label crosses
  a card or pill edge, sits on a hairline, or wraps out of its frame. About:
  checkbox + **Check now** stay inside the About card. Pack: scope subtitle and
  also-including text stay inside their pills. PLAY: art sits above the name
  banner; the destination toggle is a compact pill immediately left of tuner /
  metronome / gear.
- Restore your real library from the backup created in step 0.

## 5. Linux scenes

`NeuralAmpModeler/scripts/linux/ui-scenes.sh` captures the same framebuffer the
Windows `-Locked` harness writes (`VOLUM_SELF_CAPTURE_DIR`), under Xvfb, and
compares it with ImageMagick `compare -metric SSIM`. Audio is a private
`jackd -d dummy`. Nothing in the script opens a hardware device.

Scenes, at scale 1 and scale 2 (`GDK_SCALE=2` on Linux, `VOLUM_SCREEN_SCALE`
on Windows, unset on both otherwise):

| PNG | How the script gets there |
| --- | --- |
| `main-sN.png` | Screenshot seed, `lastAmpIdx` 14 (THC Sunset), no clicks |
| `signal-sN.png` | key `h` (Settings opens on SIGNAL) |
| `system-sN.png` | key `h`, then SYSTEM at canvas `(600, 113)` |
| `tuner-sN.png` | key `t` |
| `custom-sN.png` | **CUSTOM** tab `(111, 64)`, the seed's amp `(501, 175)`, its pen `(487, 253)` |
| `pack-sN.png` | key `h`, SYSTEM `(600, 113)`, Export Pack `(525, 346)` |

Windows references use the same canvas points through `ui-drive.ps1 -Locked`
after `.ui-sandbox-launch.ps1 -Reseed`, with `VOLUM_SCREEN_SCALE` set to `1`
or `2` before launch. The PNGs are the GL framebuffer (900x600 at scale 1,
1800x1200 at scale 2), not the window frame.

Once `NeuralAmpModeler/tests/linux-ui-refs/` holds those Linux PNGs and
`manifest.txt` (threshold 0.99, one line per scene and scale, and the mask
rectangles), running the script with no arguments captures again, checks that
a 440 Hz tone lights the OUT meter, and fails if a scene drops below 0.99.
Masked rectangles are the Sebago star and, when the latency line
cannot match, that line. `verify-linux.sh` and the Linux standalone CI job
call this script.

`--host` checks that an unhandled `q` arrives at the standalone window, that
REAPER's saved project chunk records a preset-menu Default reset, and that a
name typed into the custom-amp field is in the content store. `--red` proves
each of those fails when the source is broken: it edits the left end of the signal line, the
meter update, the Default handler, `StartTextEntry`, or the `XSendEvent` key
forward in place, rebuilds, expects the gate to fail, and restores every file
on exit. The shift is scored against `tests/linux-ui-refs/main-s1.png`.
