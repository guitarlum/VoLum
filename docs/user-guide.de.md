# VoLum Benutzerhandbuch

**Sprachen:** [English](user-guide.en.md) | Deutsch

VoLum ist eine Gitarren-Amp-Sammlung für Bühne, Studio und Übungsplatz. In **BUILD** baust du einen Sound, in **PLAY** spielst du deine Sounds. Dieses Handbuch beschreibt VoLum 1.4 unter Windows und macOS sowie die Linux-Beta. Downloads und Installation stehen in der [README](../README.de.md).

## Inhalt

- [Schnellstart](#schnellstart)
- [Die BUILD-Ansicht](#die-build-ansicht)
- [Amps und Cabs](#amps-und-cabs)
- [PRE-Pedale](#pre-pedale)
- [POST-Effekte](#post-effekte)
- [Dual Amp](#dual-amp)
- [Presets](#presets)
- [PLAY](#play)
- [MIDI-Fußcontroller](#midi-fußcontroller)
- [Tuner und Metronom](#tuner-und-metronom)
- [Eigene Amps, IRs und Pedale](#eigene-amps-irs-und-pedale)
- [Sichern und Teilen mit Packs](#sichern-und-teilen-mit-packs)
- [Einstellungen](#einstellungen)
- [VoLum in einer DAW](#volum-in-einer-daw)
- [Linux](#linux)
- [Tastenkürzel](#tastenkürzel)
- [Fehlerbehebung](#fehlerbehebung)
- [Wo VoLum deine Dateien ablegt](#wo-volum-deine-dateien-ablegt)
- [Fehler melden oder Feature vorschlagen](#fehler-melden-oder-feature-vorschlagen)

## Schnellstart

1. **Gitarre anschließen.** Öffne in der Standalone-App die Einstellungen (das Zahnrad oben rechts), bleib auf **SIGNAL** und klicke **Audio & MIDI devices...**. Wähle dein Audio-Interface, einen Mono-Eingang für die Gitarre und deine Ausgänge. In einer DAW legst du VoLum auf eine Spur, die deine Gitarre aufnimmt.
2. **Spielen.** VoLum öffnet in PLAY, fünf Sounds liegen schon auf den Programmen 0 bis 4. Klicke einen an oder schalte mit den Pfeiltasten oder einem MIDI-Fußcontroller durch.
3. **Sound anpassen.** Klicke den Schalter oben rechts oder drücke **P**, um BUILD zu öffnen. Beim ersten Mal zeigt ein Hinweis **Tweak your sound** darauf. Wähle einen Amp auf dem **Sonic Atlas**, dann Kanal und Cab in der **Sculpt Console** darunter.
4. **Pedale und Effekte hinzufügen.** Alle PRE-Pedale und POST-Effekte liegen ständig griffbereit auf dem **Signal Board** in der Mitte — klicke die LED einer Kachel zum Einschalten, ziehe ihren Mikro-Fader für schnelle Anpassungen oder klicke die Kachel an, um unten alle Regler einzustellen.
5. **Sound speichern.** Drücke **Strg+S** (oder klicke das Speichern-Symbol in der Preset-Leiste), gib einen Namen ein und drücke Enter. Zurück in PLAY legt **+ Add this sound** ihn auf die nächste freie Programmnummer.

## Die BUILD-Ansicht

![VoLum BUILD-Ansicht](user-guide-main.png)

In BUILD baust du deinen Sound in drei festen Ebenen, die beim Pedalwechsel nie springen:

1. **Kopfzeile:**
   - **Ansichts-Umschalter (`ATLAS | RIG SHEET | VAULT`):** wechselt die obere Bühne zwischen dem 2D-Sonic-Atlas, dem vollständigen 38-Parameter-Studio-Rig-Sheet und deinem Custom-Amp-Vault.
   - **Benannter `A/B`-Vergleich:** springt direkt zwischen deinen zuletzt besuchten Amps (oder deinen gepinnten **A**- und **B**-Amps). Bei Dual Amp mit fokussiertem **SUPPORT** vergleicht `A/B` die SUPPORT-Amps unabhängig, ohne MAIN zu verändern oder Dual Amp abzuschalten.
   - **Preset-Leiste:** `<` und `>` schalten Presets durch; das Speichern-Symbol sichert Änderungen; **(unsaved)** bleibt auch bei langen Preset-Namen sichtbar.
   - **Toolbar (oben rechts):** PLAY/BUILD-Umschalter, Tuner, Metronom und Einstellungen.
2. **Obere Bühne — 2D-Sonic-Atlas, Live-Hero & interaktives Dossier:**
   - **Sonic Atlas (links):** ordnet alle 15 mitgelieferten Amps auf zwei musikalischen Achsen an (**CLEAN ← GAIN → HIGH GAIN** waagerecht, **WARM & VINTAGE ↕ TIGHT & MODERN HI-GAIN** senkrecht). Fährst du mit der Maus über einen Stern, zeigt das Dossier sofort Charakter und Beschreibung, ohne deinen laufenden Sound zu unterbrechen; ein Klick lädt den Amp.
   - **Live-Hero & Dossier (rechts):** zeigt das Fraktal-Motiv des aktiven Amps (bei Dual Amp geteilt in **MAIN** und **SUPPORT**), eine 5-Punkte-Gain-Anzeige sowie Direkt-Tasten für **PIN A**, **PIN B**, **CUSTOM (N)** (öffnet den Vault) und **+ NEW**.
3. **Mittleres Band — Festes 9-Modul-Signal-Board:** zeigt den gesamten Signalweg von links nach rechts: **`PRE CHAIN [ PITCH | COMP | NAM 1 | NAM 2 ] → AMP CORE → POST CHAIN [ CHORUS | DELAY | REVERB | TREM ]`**. Jede Effektkachel trägt eine Power-LED, einen Modus- bzw. Capture-Chip (`FET` bei COMP, 1-Klick-Capture-Menü bei NAM 1/2) und einen direkt ziehbaren Mikro-Fader für den Hauptparameter (Ziehen, Mausrad, `Shift` für feine Schritte, Doppelklick zum Zurücksetzen).
4. **Unteres Band — Studio Sculpt Console:** bleibt fest unter dem Signal-Board stehen. Bei fokussiertem **AMP CORE** liegen dort Kanalwahl, Cab-/IR-Reihe, **NOISE GATE** / **EQ** und alle sechs Amp-Regler in einer waagerechten Reihe. Klicke eine Pedalkachel (oder drücke `1` / `3`), um Motiv, Power-Taste, Modi und alle Regler dieses Pedals zu öffnen, ohne das Board darüber zu verschieben.
5. **Rechte Signal- & Master-Leiste:** Live-**IN**-Meter, **PRE / AMP / POST**-Signalfluss-Anzeigen (zählen nur tatsächlich klingende Pedale), die zentrale **HOLD PEDALS**-Sperre und der globale **MASTER**-Fader (+6 bis −40 dB / OFF) über zwei Live-Stereo-OUT-Metern, mit einer **MUTE**-Taste, die sich die Fader-Position merkt (schaltet das Gitarren-Rig stumm, während das Metronom hörbar bleibt). Ein Doppelklick springt zurück auf `0.0 dB` (Unity); Ziehen mit `Shift` oder `Strg` stellt fein ein. Der Master ist global und wird nie in Presets gespeichert, sodass deine Abhörlautstärke beim Amp- oder Preset-Wechsel gleich bleibt.

**Regler & Fader:** ziehen oder Mausrad (`Shift` für feine Schritte). Ein Doppelklick setzt Regler, Kachel-Mikro-Fader oder Rig-Sheet-Zellen auf den Standardwert zurück. Pedal- und Effektregler bleiben auch bei ausgeschaltetem Pedal bedienbar.

### Studio Rig Sheet (Alle 8 Effekte gleichzeitig)

![VoLum Studio Rig Sheet](user-guide-rig-sheet.png)

Ein Klick auf **RIG SHEET** in der Kopfzeile zeigt alle acht PRE- und POST-Effekte mit sämtlichen 38+ Haupt- und Nebenparametern gleichzeitig auf der oberen Bühne. Jede Parameter-Zelle ist direkt bedienbar: waagerecht oder senkrecht ziehen (`Shift` für feine Schritte), mit dem Mausrad drehen, Umschalt-Zellen (**TRACK**, **VOICE**, **SYNC**, **ROUTING**) per Klick durchschalten, Bypass-LEDs und Modus-Tasten direkt bedienen und per Doppelklick auf den Standardwert zurücksetzen. **BACK TO ATLAS** (oder **ATLAS**) führt zurück zur Karte.

### Jeder Amp merkt sich sein Rig

VoLum merkt sich Cab, Kanal, Regler, PRE-Pedale, POST-Effekte und Dual Amp für jeden Amp getrennt. Wechselst du zu einem Amp zurück, ist alles so, wie du es verlassen hast.

Willst du beim Ausprobieren verschiedener Amps auf dem Sonic Atlas dieselben Pedale oder Effekte behalten, klicke **HOLD PEDALS** rechts in der Signal-Leiste (sperrt PRE und POST gemeinsam) oder **LOCK** in der **PRE CHAIN**- bzw. **POST CHAIN**-Leiste einzeln. Weichen die gesperrten Pedale von dem ab, was dieser Amp gespeichert hat, erscheint **STORE**; ein Klick speichert sie für diesen Amp. Entsperren bringt die eigenen Pedale des Amps zurück. Der Wechsel zu PLAY behält, was du hörst: VoLum speichert den gesperrten Bereich für den aktuellen Amp und entsperrt.

## Amps und Cabs

Wähle einen der 15 mitgelieferten Amps direkt auf dem **Sonic Atlas**, wechsle für eigene Amps in den **VAULT** oder drücke `Up` / `Down`. Mit **A/B** in der Kopfzeile wechselst du zwischen deinen letzten beiden Amps, und mit **PIN A** / **PIN B** im Dossier hältst du ein Vergleichspaar beim Stöbern fest (erneuter Klick löst den Pin). Die vier Quadranten des Atlas ordnen die Amps nach Gain und Charakter:

- **Clean & Chime:** Sebago Texas Flood (eine Pedal-Plattform im Stil des Dumble Steel String Singer), THC Sunset, Bad Cat Mini Cat, Ampete One (amerikanische und britische Stimme in einem Amp).
- **Warm & Vintage:** Orange ORS100, Orange OD120.
- **Crunch & Vintage Roar:** Marshall JMP 2203, Marshall 2204.
- **Tight & Modern Hi-Gain:** Soldano SLO100, Diezel Herbert, Marshall JVM, H&K TriAmp, Fryette Deliverance, Lichtlaerm Prometheus, Brunetti XL 2.

**Kanäle:** jeder Amp hat zwei bis sechs Kanäle, einen pro aufgenommener Gain-Einstellung.

**Cabs:** **No Cab** (nur der Amp), **G12**, **G65**, **V30** oder **Custom IR** für dein eigenes Cab (siehe [Eigene IRs](#eigene-irs)). `S` / `Shift+S` schalten durch No Cab, G12, G65 und V30 (Custom IR wählst du mit seiner eigenen Schaltfläche).

**Regler:** **INPUT**, **GATE** (Noise Gate), **BASS**, **MID**, **TREBLE** und **OUTPUT**. **OUTPUT** ganz zu (`−∞`) schaltet den Amp stumm.

Alle mitgelieferten Amps, Cabs und PRE-Pedale sind NAM-A2-Captures. Kommt dein Rechner nicht mit, probiere **LITE** in den [Einstellungen](#signal-tab).

## PRE-Pedale

![VoLum PRE-Bereich](user-guide-pre.png)

PRE-Pedale liegen vor dem Amp auf der linken Hälfte des Signal-Boards: **PITCH**, **COMP**, **NAM 1**, **NAM 2**. Schalte sie über ihre Kachel-LED ein (oder `1` und `Space`; `B` im Plug-in), bediene ihren Mikro-Fader direkt auf der Kachel oder klicke den Kachelnamen an, um unten in der **Sculpt Console** alle Regler einzustellen.

### Pitch

![VoLum Pitch-Pedal im Transpose-Modus](user-guide-pitch-transpose.png)

Wähle **TRANSPOSE** oder **OCTAVER** (Standard).

- **TRANSPOSE** verschiebt dein ganzes Signal für Drop-Tunings. **SEMI** geht von −12 bis +7 Halbtönen (Start bei −2), **MIX** mischt deinen trockenen Ton dazu, **LEVEL** stellt den Ausgang ein. **INSTANT** (Standard) ist für Einzeltöne und Leads, mit der geringsten Latenz; **POLY** ist für Akkorde, mit etwas mehr Latenz.
- **OCTAVER** fügt Oktaven hinzu und folgt Akkorden. **OCT DN**, **OCT UP** und **DRY** stellen die Lautstärke von unterer Oktave, oberer Oktave und deinem eigenen Ton ein; **LEVEL** stellt den Ausgang ein. **VINTAGE** klingt rauer und dunkler, **MODERN** bleibt sauber.

![VoLum Pitch-Pedal im Octaver-Modus](user-guide-pitch-octaver.png)

### Kompressor

**COMP** (`FET` — 1176 FET Studio Compressor) gleicht dein Anschlagen aus. **INPUT** stellt ein, wie stark er komprimiert, **ATTACK** und **RELEASE**, wie schnell er zupackt und loslässt, **OUTPUT** den Pegel.

### NAM-Pedale

![VoLum Menü für PRE-Pedal-Captures](user-guide-pre-pedal.png)

**NAM 1** und **NAM 2** nehmen je ein aufgenommenes Drive-, Boost- oder Fuzz-Pedal auf. Ein Klick auf den Capture-Chip der Signal-Board-Kachel (oder die Capture-Taste in der Sculpt Console / im Rig Sheet) öffnet direkt die Auswahl. Deine eigenen Pedale stehen unter **CUSTOM**.

Gute Startpunkte: Nuke, Bender, Myth oder Mash für Clean-Amps, Revival Drive an der Grenze zur Verzerrung, Klon, TS, TS+ oder Fatbee für Mid und High Gain.

Die Regler sind **GAIN**, **BASS**, **MID**, **MID Hz**, **TREBLE** und **LEVEL**.

## POST-Effekte

![VoLum POST-Bereich](user-guide-post.png)

POST-Effekte liegen hinter dem Amp auf der rechten Hälfte des Signal-Boards: **CHORUS**, **DELAY**, **REVERB**, **TREM**. Schalte jeden Effekt über seine Kachel-LED ein (oder `3` und `Space`; `B` im Plug-in), wechsle den Modus oder ziehe den Mikro-Fader direkt auf dem Board, oder klicke die Kachel für alle Parameter in der **Sculpt Console** darunter. Jeder Modus merkt sich seine eigenen Reglerstellungen.

### Chorus

![VoLum Chorus-Karte](user-guide-chorus.png)

Chorus läuft direkt nach Amp und Cab, vor Delay, Reverb und Tremolo.

- **CLASSIC:** ein Stereo-Sweep im Stil des Juno-60.
- **WARPED:** Band-Wow-und-Flutter; bei **MIX** 100 % wird daraus ein Vibrato.
- **CLEAR:** ein breiter Chorus im Dimension-Stil, der auch in Mono in Stimmung bleibt.
- **ENSEMBLE** (Standard): ein 80er-Rack-Chorus, verteilt auf links, Mitte und rechts.

Die Regler sind **RATE**, **DEPTH**, **TONE**, **WIDTH** (0 % ist mono) und **MIX**.

### Delay

Wähle **DIGITAL**, **ANALOG** oder **REVERSE**. Die Regler sind **TIME**, **FEEDBACK**, **MIX**, **TONE** und dazu **GRIT**, **WEAR** oder **BLOOM** für den Charakter des Modus.

- **PING-PONG** (Digital und Analog) lässt die Echos zwischen links und rechts springen. Sie klingen etwas leiser als das normale Delay.
- **TEMPO SYNC** macht aus **TIME** einen Notenwert (**DIVISION**): 1/2, 1/4, 1/4., 1/4T, 1/8, 1/8., 1/8T, 1/16.

### Reverb

Wähle **HALL**, **PLATE** oder **OKTAVERB**. Die Regler sind **MIX**, **DECAY**, **TONE** und **PRE-DLY**. **OKTAVERB** fügt einen tonhöhenverschobenen Shimmer hinzu (**HALO**, **SHIMMER** oder **BLOOM**) und einen **INTENSITY**-Regler.

### Tremolo

![VoLum Tremolo-Karte](user-guide-tremolo.png)

Tremolo läuft ganz zuletzt und pulsiert daher alles, auch den Hall.

- **OPTICAL** (Standard): ein abgehacktes Pulsieren.
- **BIAS:** ein weicher, gleichmäßiger Puls.
- **HARMONIC:** Bässe und Höhen pulsieren abwechselnd; **X-OVER** legt die Trennung fest.

Die Regler sind **RATE**, **DEPTH**, **SHAPE** (weich bis eckig) und **MIX**. **TEMPO SYNC** funktioniert wie beim Delay.

### Tempo

Delay und Tremolo teilen sich ein Tempo. In einer DAW folgen sie dem Song, in der Standalone-App dem BPM-Wert des Metronoms, auch wenn der Klick aus ist.

## Dual Amp

![VoLum Dual Amp](user-guide-dual-amp.png)

Dual Amp spielt zwei Amps gleichzeitig: **MAIN** und **SUPPORT**.

1. Klicke die **Dual-Amp**-Taste oben rechts auf der Hero-Karte (oder fokussiere **AMP CORE** / drücke `2` und dann `Space`; `B` im Plug-in).
2. Ist **SUPPORT** fokussiert (Konsole und Atlas-Banner leuchten türkis), klicke einen Stern auf dem **Sonic Atlas** (oder öffne die SUPPORT-Auswahl auf der Hero-Karte), um den zweiten Amp zu wählen. Eine leuchtende türkise **DUAL**-Verbindung verknüpft MAIN und SUPPORT auf der Karte. **(none)** im SUPPORT-Menü leert den Platz wieder.
3. Klicke die **MAIN**- oder **SUPPORT**-Hero-Karte, den **MAIN | SUP**-Schalter im Dossier oder drücke `Tab`, um die bearbeitete Spur zu wechseln.
4. Bei fokussiertem **SUPPORT** wechseln die **A/B**-Taste in der Kopfzeile und **PIN A / PIN B** im Dossier auf Türkis und vergleichen SUPPORT-Amps unabhängig, während MAIN und Dual Amp aktiv bleiben.

Jede Seite hat ihren eigenen Kanal, ihr Cab oder IR, ihre Regler und einen **PAN**-Regler. Beim ersten Einschalten geht MAIN nach links und SUPPORT nach rechts.

SUPPORT hat eine **Ø**-Taste (Polarität), standardmäßig an. Klingt ein Paar dünn oder hohl, schalte sie um.

## Presets

![VoLum Preset-Menü](user-guide-presets.png)

Ein Preset speichert das ganze Rig eines Amps. Jeder Amp hat seine eigene Liste.

### Werk-Presets

Jeder mitgelieferte Amp bringt ein oder zwei schreibgeschützte Werk-Presets mit, 21 insgesamt. Du kannst jedes davon ohne Speichern auf PLAY legen.

| Amp | Werk-Presets |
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

### Preset speichern

Drücke **Strg+S**:

- Auf einem Werk-Preset oder einem unbenannten Rig schlägt das Namensfeld **New Preset** vor, und **Save** legt ein neues User-Preset an. Werk-Presets werden nie überschrieben.
- Auf einem deiner User-Presets heißt die Taste **Update** und überschreibt es. Tippst du einen anderen Namen, wird daraus **Save**, das ein neues Preset anlegt.
- Ein User-Preset darf wie ein Werk-Preset heißen; es steht dann unter **USER**. Ist ein Name doppelt vergeben, hängt VoLum eine Zahl an, zum Beispiel "SLO Lead 2".

`Enter` speichert; `Esc` oder **Cancel** schließt das Feld ohne Speichern.

### Das Preset-Menü

Klicke den Preset-Namen in der Kopfzeile:

- **Default (factory settings)** setzt den Amp zurück.
- **FACTORY** und **USER** listen die Presets.
- **Overwrite "Name"** speichert nach einer Rückfrage in das User-Preset, auf dem du gerade bist.
- **Save current as new...** öffnet das Namensfeld.
- **Manage presets...** listet deine User-Presets mit Tasten zum Überschreiben, Umbenennen und Löschen.

**(unsaved)** hinter dem Namen heißt, dass du seit dem Laden etwas geändert hast.

Löschst du ein Preset, das auf PLAY liegt, zeigen seine Schalter **Invalid slot**, bis du ihnen einen anderen Sound gibst.

## PLAY

PLAY ist deine Bühnenansicht: deine Sounds, acht Stomp-Schalter und das Amp-Bild. VoLum öffnet darin und merkt sich danach die Ansicht, in der du aufgehört hast. Wechsle mit `P` oder dem PLAY/BUILD-Umschalter; der Wechsel ändert nie, was du hörst.

Ein **Sound** ist ein Amp mit einem seiner Presets. Jeder Sound liegt auf einer Programmnummer von 0 bis 127, den Nummern, die ein MIDI-Fußcontroller sendet.

### Die fünf Start-Sounds

![VoLum PLAY mit den fünf Start-Sounds](user-guide-play-start.png)

Beim ersten Öffnen deiner Bibliothek bekommt PLAY fünf Werk-Sounds:

| Programm | Sound | Amp |
| --- | --- | --- |
| 0 | The bestest Clean | Sebago Texas Fl. |
| 1 | SLO Crunch | Soldano SLO100 |
| 2 | Modern Rhythm | Lichtlaerm Prom. |
| 3 | Crack the Skye | Marshall JMP 2203 |
| 4 | Ampete Lead | Ampete One |

Viele Fußcontroller zählen ab 1; dort sind das die Presets 1 bis 5. Das passiert nur einmal; ein Board, das du geändert oder geleert hast, wird nie wieder befüllt.

### Sounds spielen

![VoLum PLAY-Board](user-guide-play.png)

- **Sound aufrufen:** Zeile anklicken, Pfeiltasten nutzen oder MIDI senden.
- **LIVE** markiert den zuletzt aufgerufenen Sound.
- **Stomps:** schalten Pitch, Comp, NAM 1, NAM 2, Chorus, Delay, Reverb und Tremolo ein und aus. Klicke sie oder drücke `1` bis `8`. Rechtsklick auf einen Stomp öffnet dieses Pedal in BUILD.
- **Master-Fader (unten rechts):** regelt die Gesamtlautstärke oder schaltet direkt neben dem Stompboard mit **MUTE** stumm, ohne PLAY zu verlassen. Ein Doppelklick setzt auf `0.0 dB` zurück.
- **Anpassen und speichern:** ändere einen Sound und drücke **Strg+S**. Hält der LIVE-Schalter noch den Sound, von dem du ausgegangen bist, nimmt deine gespeicherte Version seinen Platz ein; so wird ein geänderter Werk-Sound zu deiner eigenen Kopie.

### Sounds hinzufügen, ersetzen und anordnen

![VoLum PLAY-Auswahl Add Sound](user-guide-play-picker.png)

- **+ Add this sound** legt, was du hörst, auf die nächste freie Programmnummer (sind alle 128 belegt, öffnet es stattdessen die Auswahl). Hat es noch keinen Namen, öffnet sich zuerst das Namensfeld.
- **+ Add Sound** öffnet die Auswahl: wähle eine **PROGRAM**-Nummer, dann ein Werk- oder User-Preset.
- **Ersetzen:** Zeile doppelklicken. **Leeren:** ihr `×` klicken. **Umsortieren:** eine Zeile auf eine andere ziehen zum Tauschen, oder zwischen zwei Zeilen zum Verschieben.

### Bewegte Bilder

Das Amp-Bild bewegt sich, während du spielst, umso mehr, je härter du spielst, und steht still, wenn du aufhörst. Für ein ruhiges Bild und etwas weniger CPU schalte **Animate art in PLAY** in den [Einstellungen](#signal-tab) aus.

## MIDI-Fußcontroller

Ein Fußcontroller ruft deine PLAY-Sounds auf:

- **Program Change N** ruft den Sound auf Programm N auf.
- **CC 102 mit Wert N** tut dasselbe. Nimm das, wenn deine DAW Program Change nicht an Plug-ins weitergibt.

Eine Programmnummer ohne Sound wird ignoriert; der aktuelle Sound spielt weiter.

### Controller anschließen

- **Standalone:** wähle den MIDI-Eingang des Controllers unter **Einstellungen > SIGNAL > Audio & MIDI devices...**. Unter Linux sind das ALSA-Sequencer-Ports.
- **DAW:** leite das MIDI des Controllers auf die VoLum-Spur. Gibt dein Host Program Change nicht weiter, sende stattdessen den Recall CC.

### Der MIDI-Tab

![VoLum Einstellungen, MIDI-Tab](user-guide-settings-midi.png)

**What this VoLum listens to:**

- **All channels** (Standard) passt für einen Gitarristen mit einem Board.
- **One channel** (`CH 1` bis `CH 16`) lässt zwei VoLums ein MIDI-Kabel teilen.
- **Recall CC** legt die CC-Nummer fest, die Sounds aufruft (`0` bis `119`, Standard `102`). Jede davon, auch CC 0, kann der Recall CC sein.
- **VST3:** das Plugin empfängt MIDI nur auf Kanal 1, sende Recall-Nachrichten also auf MIDI-Kanal 1 (AU und Standalone akzeptieren den hier eingestellten Kanal).

**What each program number plays** zeigt deine Sounds als 16 Bänke mit je 8 Schaltern, dieselbe Liste wie in PLAY. Wechsle die Bank mit den Pfeilen, dem Mausrad oder `PageUp` / `PageDown`. Klicke einen Schalter, um seinen Sound zu wählen, zieh ihn zum Verschieben, oder fahr darüber und klicke `×` zum Leeren.

VoLum wechselt keine Bänke per Bank Select (CC 0/32) und nutzt keine MIDI-Noten, kein Pitch Bend, kein MIDI Learn und keine MIDI-Ausgabe.

## Tuner und Metronom

![VoLum Tuner](user-guide-tuner.png)

Öffne den Tuner mit seiner Toolbar-Taste oder `T`. Solange er offen ist, ist deine Gitarre stumm. Schließe ihn mit `Esc` oder einem Klick daneben.

![VoLum Metronom](user-guide-metronome.png)

Öffne das Metronom mit seiner Toolbar-Taste oder `M`. Schalte es ein, stell Tempo (30 bis 300 BPM) und Lautstärke ein und wähle `1/4`, `2/4`, `3/4`, `4/4` oder `6/8`.

## Eigene Amps, IRs und Pedale

VoLum lädt deine eigenen NAM-Captures und Impulsantworten. Importe werden in VoLums Bibliothek kopiert und funktionieren daher weiter, wenn du die Originale verschiebst. Die Standalone-App und alle Plug-ins teilen sich diese Bibliothek.

### Eigene Amps

![VoLum Builder für eigene Amps](user-guide-custom-amp.png)

1. Klicke **+ NEW** im Dossier (oder öffne **VAULT** in der Kopfzeile und klicke **+ NEW CUSTOM**).
2. Gib dem Amp einen Namen, wähle in der scrollbaren **ART**-Galerie eines der dreizehn animierten Fraktal-Motive und klicke **+ Add .nam files**.
3. Gib jeder Datei einen Cab-Slot und einen Kanal. Dateien mit Namen wie `V30-MeinAmp-2.nam` füllen das selbst aus: vorne das Cab (`AMP`, `DI` oder `DIRECT` heißt kein Cab), hinten die Kanalnummer.
4. Klicke **Save amp**.

Deine eigenen Amps stehen in der 2-spaltigen **VAULT**-Galerie (**VAULT** in der Kopfzeile oder **CUSTOM (N)** im Dossier). Fährst du über eine Karte, kannst du den Amp mit dem Stift- oder Papierkorb-Symbol bearbeiten oder löschen.

### Eigene IRs

![VoLum Menü für eigene IRs](user-guide-custom-ir.png)

Ein eigenes IR ersetzt das Cab, deshalb braucht der aktuelle Kanal ein No-Cab-Capture. Jeder mitgelieferte Amp hat eines; nutze bei einem eigenen Amp einen Kanal mit einer Datei, die mit `AMP`, `DI` oder `DIRECT` beginnt. Auf anderen Kanälen ist die Schaltfläche Custom IR ausgegraut.

1. Klicke **Custom IR** in der Cab-Reihe.
2. Klicke **Manage custom IRs...**, dann **+ Import IR (.wav)**.
3. Wähle das IR im **Custom IR**-Menü.

VoLum prüft vor dem Kopieren in die Bibliothek, ob der Import eine lesbare WAV-Datei ist. Du kannst mehrere Dateien auf einmal wählen. Lange Dateinamen werden in der Mitte gekürzt, damit `Cab_..._1` und `Cab_..._2` unterscheidbar bleiben; ein schon vergebener Name bekommt eine Nummer, und übersprungen wird nur eine Datei, die schon in deiner Bibliothek ist. Eigene Pedale funktionieren genauso.

Zum Anpassen eines IRs klickst du das **Zahnrad** in seiner Zeile unter **Manage custom IRs**: **Level**, **Low cut** und **High cut**.

### Eigene Pedale

![VoLum Menü für eigene Pedale](user-guide-custom-pedal.png)

Klicke im NAM-Pedal-Menü **Manage custom pedals...**, dann **+ Import pedal (.nam)**. Deine Pedale stehen unter **CUSTOM**.

### Inhalte löschen

Löschst du etwas, das gerade spielt, macht VoLum weiter: ein gelöschter Amp fällt auf einen mitgelieferten zurück, ein gelöschtes Pedal lässt seinen Slot leer und ein gelöschtes IR kehrt zu einem eingebauten Cab zurück: Cab 1 bei einem mitgelieferten Amp, bei einem eigenen Amp das eingebaute Cab des aktuellen Kanals oder eins auf einem anderen Kanal, falls dieser Kanal keins hat (No Cab nur, wenn der Amp kein eingebautes Cab hat). VoLum fragt vorher nach.

## Sichern und Teilen mit Packs

![VoLum Pack-Export](user-guide-pack-export.png)

Ein Pack ist eine `.volumpack`-Datei mit deinen eigenen Amps, IRs, Pedalen und Presets. Damit sicherst du deine Bibliothek, ziehst sie auf einen anderen Rechner um oder teilst einen Teil davon. Öffne **Einstellungen > SYSTEM** und klicke **Export Pack...** oder **Import Pack...**.

### Export

- **Everything:** deine ganze Bibliothek und deine PLAY-Programmliste. Aus der Standalone-App kommen auch deine Rechner-Einstellungen mit.
- **Sounds:** die Presets, die du anhakst.
- **A whole amp:** ein eigener Amp mit allen seinen Presets.

**ALSO INCLUDING** listet, was deine Auswahl braucht, etwa ein IR oder ein Pedal. Es kommt immer mit, damit nichts kaputt ankommt.

### Import

![VoLum Pack-Import-Vorschau](user-guide-pack-import.png)

Die Vorschau listet alles im Pack. Entferne den Haken bei dem, was du nicht willst. Jede Zeile sagt, was passiert: **Add**, **Replace**, **Keep mine**, **Reloads** (spielt gerade) oder **Skip**. Ein Eintrag, dessen Datei das Pack nicht mitbringt, steht ebenfalls als **Skip** da und wird nicht importiert. Deine Bibliothek fasst bis zu 64 eigene Pedale; ein Pack, das mehr Plätze braucht, als noch frei sind, wird abgelehnt, bevor sich etwas ändert.

VoLum erkennt ein Teil an seiner Identität, nicht an seinem Namen. Enthält das Pack genau das Teil, das du schon hast (zum Beispiel deinen eigenen Amp aus einer Sicherung), entscheidet der Mischmodus, welche Version gewinnt. Ein anderes Teil, das nur denselben Namen wie eines von dir trägt, kommt daneben dazu, und du behältst beide.

Ein **Everything**-Pack bietet drei Mischmodi:

- **Overwrite:** die Version aus dem Pack gewinnt. Deine anderen Teile bleiben.
- **Add:** deine Version gewinnt. Nur neue Teile kommen dazu.
- **Reset:** das Pack ersetzt deine Bibliothek; alles, was nicht darin ist, wird gelöscht. Nur möglich, solange alles angehakt ist.

Ein **Sounds**- oder **A whole amp**-Pack mischt immer wie Overwrite und löscht nie etwas.

**PLAY-Liste und Rechner-Einstellungen:** in der Standalone-App stellt ein Everything-Pack sie (letzter Amp, Szenen, Lite, Kalibrierung, Output mode, MIDI-Slots) nur wieder her, wenn du **Also restore machine settings** anhakst; der Haken ist anfangs aus. Ein Plug-in hat dieses Feld nicht: dort ersetzt ein Everything-Pack deine PLAY-Liste immer. Nimmst du vorher einzelne Haken weg, kommen nur die PLAY-Schalter der Sounds hinein, die du behältst; deine übrigen Schalter bleiben (**Also restore machine settings** stellt weiterhin die ganze Liste des Packs wieder her).

Vor dem Import bewahrt VoLum deine bisherige Bibliothek als `volum-content.json.packbak` auf. Ein beschädigtes Pack ändert nichts.

## Einstellungen

Öffne die Einstellungen mit dem Zahnrad oder `H`; schließe sie genauso, mit `Esc` oder einem Klick daneben.

### SIGNAL-Tab

![VoLum Einstellungen, SIGNAL-Tab](user-guide-settings-signal.png)

- **Input calibration:** gib den Eingangspegel deines Interfaces in dBu ein und schalte **Calibrate input** ein. Das geht nur mit Captures, die ihren Aufnahmepegel mitspeichern; die mitgelieferten Amps tun das nicht, deshalb zeigt die Karte "This model has no capture level".
- **Output mode:** **Raw**, **Normalized** (Standard, ähnliche Lautstärke für alle Amps) oder **Calibrated**. Calibrated braucht ein Capture, das seinen Ausgangspegel mitspeichert, und bleibt daher bei den mitgelieferten Amps aus. Die Standalone-App behält deine Wahl für den nächsten Start; in einer DAW speichert sie das Projekt.
- **Performance:** **FULL** (Standard) oder **LITE**, das weniger CPU braucht, bei etwas geringerer Qualität. **Animate art in PLAY** schaltet die bewegten Bilder ein oder aus.
- **Audio & MIDI devices...** (nur Standalone) öffnet das Gerätefenster.

### MIDI-Tab

Siehe [MIDI-Fußcontroller](#der-midi-tab).

### SYSTEM-Tab

![VoLum Einstellungen, SYSTEM-Tab](user-guide-settings-system.png)

- **Keyboard shortcuts** und **Model information**.
- **Back up your library:** **Export Pack...** und **Import Pack...** (siehe [Packs](#sichern-und-teilen-mit-packs)).
- **About:** Version, **Read the manual** (englisches Handbuch) und die Update-Prüfung.

### Update-Prüfung und Datenschutz

VoLum sucht höchstens einmal am Tag nach einer neuen Version. Ein goldener Punkt am Zahnrad heißt, dass eine verfügbar ist; die Einstellungen verlinken zur Release-Seite. VoLum lädt oder installiert nie selbst etwas, und die Prüfung sendet keine Tracking-Daten. Abschalten kannst du sie mit **Check for updates automatically**. Unter Linux lädt die Prüfung libcurl, wenn die Bibliothek installiert ist, und bleibt sonst aus.

### Audio- und MIDI-Geräte (Standalone)

Öffne das Fenster mit **Audio & MIDI devices...** auf dem SIGNAL-Tab (oder `Strg+,` unter Windows, **VoLum > Preferences...** unter macOS). Wähle Treiber, Ein- und Ausgabegerät, Samplerate, Puffergröße und MIDI-Eingang. Nimm einen Mono-Eingang für die Gitarre. Ein kleinerer Puffer bedeutet weniger Verzögerung, aber mehr CPU-Last. Unter Linux heißen die Treiber ALSA, JACK und PulseAudio; siehe [Linux](#linux).

## VoLum in einer DAW

- VoLum läuft als VST3 und unter macOS als AU (Logic Pro und GarageBand brauchen das AU). Unter Linux ist es ein VST3; siehe [Linux](#linux).
- Ein neues Plug-in startet mit den Amp-Einstellungen aus deiner Standalone-App. Danach behält das DAW-Projekt seine eigenen Einstellungen.
- Deine eigene Bibliothek und die PLAY-Programmliste teilen sich alle VoLums auf dem Rechner.
- Im Plug-in schaltet `B` das gewählte Pedal ein und aus, damit `Space` für Play/Stop frei bleibt.
- VoLum meldet seine Verzögerung an die DAW, die sie ausgleicht.

## Linux

Die Linux-Fassung ist eine Beta für 64-Bit-PCs (x86_64).

### Installieren

Lade `VoLum-<version>-linux-x86_64.tar.gz` herunter. Anders als die Windows- und macOS-Pakete hat der Name kein führendes `v`. Entpacke das Archiv und starte `install.sh` in diesem Ordner:

```bash
tar -xzf VoLum-<version>-linux-x86_64.tar.gz
cd VoLum-<version>-linux-x86_64
./install.sh
```

Im Archiv liegen `VoLum` (die Standalone), `resources/`, `VoLum.vst3/`, `VoLumRigs/`, `install.sh`, eine Desktop-Datei, ein Symbol, `LICENSE` und `THIRD_PARTY_LICENSES.md`. `./VoLum` in diesem Ordner startet die App. `install.sh` trägt das VST3 und den Menüeintrag ein.

`./install.sh` installiert für den aktuellen Benutzer:

- das VST3 nach `~/.vst3/VoLum.vst3`
- einen Starter nach `~/.local/bin/VoLum`
- App, Ressourcen und die mitgelieferten Rigs nach `$XDG_DATA_HOME/VoLum` (ist die Variable nicht gesetzt, leer oder kein absoluter Pfad, nach `~/.local/share/VoLum`)
- einen Menüeintrag nach `$XDG_DATA_HOME/applications/VoLum.desktop` (Standard `~/.local/share/applications/VoLum.desktop`)

`./install.sh --system` installiert nach `/usr/lib/vst3`, `/usr/local/bin`, `/usr/share/VoLum` und `/usr/share/applications`. Dafür brauchst du Root. Das Skript hebt die Rechte nicht selbst an; ohne Root bricht `--system` ab, bevor es schreibt.

`./install.sh --uninstall` entfernt VST3, Starter, App, mitgelieferte Rigs und Menüeintrag dieser Installation. Bibliothek, Einstellungen und Log bleiben; ist der Datenordner danach leer, wird er entfernt. `./install.sh --system --uninstall` entfernt die Systeminstallation.

GTK 3 braucht nur die Standalone. Fehlt es, installiert `install.sh` das VST3 trotzdem und nennt das Paket: `libgtk-3-0` unter Ubuntu 22.04, `libgtk-3-0t64` unter Ubuntu 24.04, `gtk3` unter Fedora.

### Voraussetzungen

- **CPU:** x86_64. Eine ARM-Fassung liegt in dieser Beta nicht bei.
- **glibc:** gebaut auf Ubuntu 22.04 (glibc 2.35), das System braucht also glibc 2.35 oder neuer. Dasselbe Archiv wurde in Containern mit Ubuntu 22.04, Ubuntu 24.04 und Fedora installiert, die Standalone gestartet und die Installation wieder entfernt.
- **Anzeige:** X11, auf einem Wayland-Desktop XWayland. Ohne X-Anzeige beendet sich die Standalone. Natives Wayland liegt außerhalb dieser Beta.
- **Bibliotheken:** das VST3 braucht X11, OpenGL, fontconfig und FreeType. Die Standalone braucht zusätzlich ALSA, GTK 3 und libXi. JACK (`libjack.so.0`), PulseAudio (`libpulse-simple.so.0`) und libcurl (die Update-Prüfung) werden nur geladen, wenn sie installiert sind.

### Audio und MIDI

Öffne **Audio & MIDI devices...** auf dem SIGNAL-Tab. **ALSA** steht immer in der Liste. **JACK** erscheint, wenn `libjack.so.0` sich laden lässt, **PulseAudio**, wenn `libpulse-simple.so.0` sich laden lässt. PipeWire hat keine eigene Zeile: wähle JACK oder PulseAudio, dann nutzt VoLum die JACK- oder Pulse-Schicht dieses Systems. Fehlt die Bibliothek eines gespeicherten Treibers, startet VoLum mit ALSA.

`~/.local/bin/VoLum --list-audio-devices` listet Treiber, Geräte und die ALSA-MIDI-Eingänge. Der JACK-Client heißt `VoLum`. Die Wahl landet in `settings.ini` im [Bibliotheksordner](#deine-bibliothek).

MIDI-Eingänge der Standalone sind ALSA-Sequencer-Ports. Ein JACK-MIDI-Port gehört nicht dazu. Program Change und der Recall CC rufen Sounds über diesen Port auf, und **One channel** gilt wie in den anderen Standalone-Fassungen.

### Das VST3 im Host

Die Benutzer-Installation legt das Plug-in nach `~/.vst3/VoLum.vst3`. `--system` legt es nach `/usr/lib/vst3/VoLum.vst3`. Im Bundle heißt die Datei `Contents/x86_64-linux/VoLum.so`. Scanne die Plug-ins im Host neu. Öffnen und Speichern fragen zuerst das Datei-Portal des Desktops, dann zenity, dann kdialog.

### Deine Bibliothek

`$XDG_DATA_HOME/VoLum`, oder `~/.local/share/VoLum`, wenn die Variable nicht gesetzt, leer oder relativ ist. In dem Ordner liegen `volum-settings.json`, `settings.ini`, die eigene Bibliothek unter `content`, `volum.log`, `volum-dual-amp-settings.json` und `volum-update-state.json`. Siehe [Wo VoLum deine Dateien ablegt](#wo-volum-deine-dateien-ablegt).

### Bekannte Grenzen

- Das ist eine Beta.
- Editor und Standalone laufen über X11. Ein Wayland-Desktop braucht XWayland. Natives Wayland liegt außerhalb dieser Beta.
- Die Latenz auf bestimmter Hardware ist nicht zertifiziert.
- Diese Beta bringt ein VST3 und eine Standalone-App. AU, CLAP, LV2 und eine ARM-Fassung liegen außerhalb.
- MIDI der Standalone braucht den ALSA-Sequencer. Ein Kernel ohne ihn zeigt keine MIDI-Eingänge. JACK-MIDI erreicht die Standalone nicht.
- Das Gerätefenster ist der schlichte Systemdialog, nicht die dunkle Einstellungsansicht.
- Ohne Datei-Portal, zenity oder kdialog haben Öffnen und Speichern nichts, das sie fragen können.
- Ohne libcurl bleibt die Update-Prüfung aus. VoLum läuft trotzdem.

## Tastenkürzel

Tasten wirken, solange kein Textfeld offen ist.

**Überall**

| Taste | Aktion |
| --- | --- |
| `P` | Zwischen BUILD und PLAY wechseln |
| `T` / `M` / `H` | Tuner / Metronom / Einstellungen |
| `Strg+S` | Preset oder Sound speichern |
| `Esc` | Offenes Panel oder Menü schließen |

**BUILD**

| Taste | Aktion |
| --- | --- |
| `1` / `2` / `3` | PRE / AMP / POST öffnen |
| `Up` / `Down` | Vorheriger / nächster Amp |
| `Left` / `Right` | AMP: vorheriger / nächster Kanal. PRE und POST: vorheriges / nächstes Pedal |
| `Tab` / `Shift+Tab` | Nächstes / vorheriges Pedal; mit Dual Amp MAIN / SUPPORT |
| `S` / `Shift+S` | Nächstes / vorheriges Cab |
| `Enter` | Einen Regler auswählen |
| `Space` (Standalone), `B` (Plug-in) | Gewähltes Pedal ein- oder ausschalten; in AMP Dual Amp |

**Ausgewählter Regler**

| Taste | Aktion |
| --- | --- |
| `Up` / `Down` | Regler drehen (`Shift` für feine Schritte) |
| `Left` / `Right` | Vorherigen / nächsten Regler auswählen |
| `Enter` | Genauen Wert eintippen |
| `Delete` / `Backspace` | Auf Standard zurücksetzen |
| `Esc` | Regler abwählen |

**PLAY**

| Taste | Aktion |
| --- | --- |
| `Up` / `Down`, `Left` / `Right` | Vorheriger / nächster Sound |
| `1` bis `8` | Die acht Stomps schalten |

## Fehlerbehebung

- **"Output safety active - lower output or wet mix" in der Fußzeile:** nimm den Amp-**OUTPUT**, Delay-**MIX** oder Reverb-**MIX** zurück.
- **Kein Ton bei offenem Tuner:** das ist Absicht; schließe den Tuner.
- **Dual Amp klingt dünn:** schalte **Ø** auf der SUPPORT-Seite um.
- **Fußcontroller in der DAW ignoriert:** sende den Recall CC (102) statt Program Change und prüfe den Kanal im MIDI-Tab.
- **Interface beim Start nicht angeschlossen:** VoLum öffnet ohne Audio. Schließ das Interface an und starte VoLum neu.
- **Windows: kein 48 kHz am Interface:** manche Interfaces (zum Beispiel das UA-2X2) bieten mit DirectSound kein 48 kHz an. Nimm stattdessen ASIO, mit dem Treiber des Herstellers oder ASIO4ALL.
- **Windows: VoLum meldet, dass schon eine Kopie läuft:** beende diese Kopie im Task-Manager und starte VoLum neu.
- **macOS: ein AU aus einer älteren VoLum-Version verhält sich nach dem Update seltsam:** entferne es von der Spur und füge es neu ein.
- **macOS: das Plug-in erscheint nach der Installation aus einem Zip nicht:** siehe [README](../README.de.md#wichtiger-sicherheitshinweis).
- **Linux: die Standalone beendet sich sofort:** sie braucht eine X-Anzeige (X11 oder XWayland) und GTK 3. `install.sh` nennt das GTK-Paket und installiert das VST3 trotzdem.
- **Linux: die MIDI-Liste ist leer:** die Standalone nutzt den ALSA-Sequencer. Ein Kernel ohne ihn hat keine Ports.

## Wo VoLum deine Dateien ablegt

| Was | Windows | macOS | Linux |
| --- | --- | --- | --- |
| Einstellungen | `%LOCALAPPDATA%\VoLum\volum-settings.json` | `~/Library/Application Support/VoLum/volum-settings.json` | `$XDG_DATA_HOME/VoLum/volum-settings.json` (Standard `~/.local/share/VoLum/volum-settings.json`) |
| Eigene Bibliothek | `%LOCALAPPDATA%\VoLum\content` | `~/Library/Application Support/VoLum/content` | `$XDG_DATA_HOME/VoLum/content` |
| Diagnose-Log | `%LOCALAPPDATA%\VoLum\volum.log` | `~/Library/Application Support/VoLum/volum.log` | `$XDG_DATA_HOME/VoLum/volum.log` |

## Fehler melden oder Feature vorschlagen

Öffne ein [Issue auf GitHub](https://github.com/guitarlum/VoLum/issues/new/choose). Nimm **Bug report** für Abstürze oder falsches Verhalten und **Feature request** für Ideen. Häng nach Möglichkeit `volum.log` an (siehe [Wo VoLum deine Dateien ablegt](#wo-volum-deine-dateien-ablegt)).
