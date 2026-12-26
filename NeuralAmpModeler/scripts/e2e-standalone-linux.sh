#!/usr/bin/env bash
# End-to-end scenarios for the Linux standalone, the Linux counterpart of
# e2e-standalone-win.ps1 and e2e-standalone-mac.sh.
#
# Its own Xvfb (no window manager), jackd's dummy driver, a null ALSA PCM and a
# dead Pulse socket, and a sandbox XDG_DATA_HOME per scenario. Nothing here
# opens the machine's speakers. On the box, each scenario holds
# ~/volum-linux/locks/gui.lock and drops it before the next one.
#
#   bash NeuralAmpModeler/scripts/e2e-standalone-linux.sh [--app PATH] [--out DIR] [--scenario NAME]
#
# Scenario names match the Windows harness where that scenario exists:
#   fresh        first launch, PLAY, Factory Sound, program 0, cleared board
#   presets      per-amp preset memory, then a PLAY Sound switch and an amp switch on the star map
#   pack         Everything export/open through VOLUM_PACK_SAVE_PATH / VOLUM_PACK_OPEN_PATH
#   import       Manage > Add for IRs and pedals through VOLUM_IMPORT_OPEN_PATHS
#   midi         Program Change and CC 102 on an ALSA virtual port (RtMidi)
#   preferences  --preferences lists the dummy JACK device ("system")
#   shutdown     SIGTERM quits like the close button; a second signal exits at once
# Carried from ticket 09 (fake zenity / kdialog; the VOLUM_* hooks do not run these):
#   dialog-export   fake zenity save path with a space; cancel writes nothing
#   dialog-open     fake zenity open; cancel leaves the library
#   dialog-import   no zenity, fake kdialog returns two IRs; cancel imports nothing
#   dialog-builder  fake zenity returns one .nam; the draft lists it; cancel does not
#   custom-art      Custom art picker (13 faces) + reserved Maple pair (r0/r1) PLAY proofs
#   mastervolume    Master Volume fader & MUTE in PLAY and BUILD: real-note stereo audio levels, persistence, clean quit
#
# MIDI needs /dev/snd/seq (snd-seq, or snd-virmidi which pulls it in). The script
# tries `sudo -n modprobe`. A missing sequencer fails the midi scenario.
set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
APP="$ROOT/build-linux/standalone/VoLum"
OUT=""
SCENARIO="all"
REQUIRE_MIDI=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    --app) APP="$2"; shift 2 ;;
    --out) OUT="$2"; shift 2 ;;
    --scenario) SCENARIO="$2"; shift 2 ;;
    --require-midi) REQUIRE_MIDI=1; shift ;;
    *) echo "usage: $0 [--app PATH] [--out DIR] [--scenario NAME] [--require-midi]" >&2; exit 2 ;;
  esac
done

[[ -x "$APP" ]] || { echo "e2e: no app at $APP (build it with NeuralAmpModeler/scripts/build-linux.sh)" >&2; exit 2; }
APP="$(cd "$(dirname "$APP")" && pwd)/$(basename "$APP")"
OUT="${OUT:-$(mktemp -d /tmp/volum-e2e-linux.XXXXXX)}"
mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"

for tool in Xvfb jackd xdotool xwd convert python3 tesseract gcc; do
  command -v "$tool" >/dev/null || { echo "e2e: $tool is missing (provision-linux.sh installs it)" >&2; exit 2; }
done

CHECKS=0
FAILED=0
FAILURES=""
SKIPS=""
PREFILL="0:factory:12:factory:12:v1|1:factory:13:factory:13:v2|2:factory:6:factory:6:v1|3:factory:8:factory:8:v1|4:factory:0:factory:0:v2"

check() {
  local what="$1" ok="$2" detail="${3:-}"
  CHECKS=$((CHECKS + 1))
  if [[ "$ok" == 1 ]]; then
    echo "  PASS  [$LEG] $what"
  else
    FAILED=$((FAILED + 1))
    FAILURES="${FAILURES}  - [$LEG] ${what}"$'\n'
    echo "  FAIL  [$LEG] $what${detail:+ - $detail}"
  fi
}

check_eq() {
  if [[ "$2" == "$3" ]]; then check "$1" 1; else check "$1" 0 "expected '$2', got '$3'"; fi
}

want() { [[ "$SCENARIO" == "all" || "$SCENARIO" == "$1" ]]; }

skip() {
  echo "  SKIP  [$LEG] $1 - $2"
  SKIPS="${SKIPS}- [$LEG] $1: $2"$'\n'
}

# --- session: Xvfb, jackd dummy, sandbox library ---------------------------

SESSION=0
XVFB_PID=""
JACK_PID=""
APP_PID=""
MON_PID=""
MON_FD_OPEN=0
GUI_LOCK_HELD=0
SESS=""
DATA=""
LOG=""
LOG_MARK=0
DISPLAY=""
LAUNCH_ENV=()

lock_gui() {
  GUI_LOCK_HELD=0
  local lock="${VOLUM_GUI_LOCK:-$HOME/volum-linux/locks/gui.lock}"
  if [[ -e "$lock" ]]; then
    exec 9>>"$lock"
    if ! flock -w 1800 9; then
      echo "e2e: gui.lock busy for 30 min" >&2
      return 1
    fi
    GUI_LOCK_HELD=1
    echo "  gui.lock held"
  fi
}

unlock_gui() {
  if [[ "$GUI_LOCK_HELD" == 1 ]]; then
    flock -u 9 || true
    exec 9>&- || true
    GUI_LOCK_HELD=0
    echo "  gui.lock released"
  fi
}

end_session() {
  [[ "$SESSION" == 1 ]] || return 0
  SESSION=0
  if [[ "$MON_FD_OPEN" == 1 ]]; then
    exec 6>&-
    MON_FD_OPEN=0
  fi
  if [[ -n "$MON_PID" ]] && kill -0 "$MON_PID" 2>/dev/null; then
    kill -9 "$MON_PID" 2>/dev/null || true
    wait "$MON_PID" 2>/dev/null || true
  fi
  MON_PID=""
  if [[ -n "$APP_PID" ]] && kill -0 "$APP_PID" 2>/dev/null; then
    kill -9 "$APP_PID" 2>/dev/null || true
    wait "$APP_PID" 2>/dev/null || true
  fi
  APP_PID=""
  if [[ -n "$JACK_PID" ]]; then
    kill "$JACK_PID" 2>/dev/null || true
    wait "$JACK_PID" 2>/dev/null || true
  fi
  JACK_PID=""
  if [[ -n "$XVFB_PID" ]]; then
    kill "$XVFB_PID" 2>/dev/null || true
    wait "$XVFB_PID" 2>/dev/null || true
  fi
  XVFB_PID=""
  unlock_gui
}

trap end_session EXIT

begin_session() {
  local name="$1"
  end_session
  lock_gui || return 1
  SESSION=1
  SESS="$OUT/$name"
  rm -rf "$SESS"
  mkdir -p "$SESS"
  DATA=""
  LOG=""
  if ! command -v xdpyinfo >/dev/null; then
    echo "e2e: xdpyinfo missing" >&2
    unlock_gui
    return 1
  fi
  XVFB_PID=""
  local n
  for n in $(seq 190 240); do
    [[ -e "/tmp/.X$n-lock" ]] && continue
    Xvfb ":$n" -screen 0 1600x1000x24 -nolisten tcp -noreset >"$SESS/xvfb.log" 2>&1 8>&- 9>&- &
    XVFB_PID=$!
    local _
    for _ in $(seq 50); do
      DISPLAY=":$n" xdpyinfo >/dev/null 2>&1 && break
      kill -0 "$XVFB_PID" 2>/dev/null || break
      sleep 0.1
    done
    if DISPLAY=":$n" xdpyinfo >/dev/null 2>&1; then export DISPLAY=":$n"; break; fi
    kill "$XVFB_PID" 2>/dev/null || true
    wait "$XVFB_PID" 2>/dev/null || true
    XVFB_PID=""
  done
  if [[ -z "$XVFB_PID" ]]; then
    echo "e2e: Xvfb did not start" >&2
    unlock_gui
    return 1
  fi

  if command -v prlimit >/dev/null && sudo -n true 2>/dev/null; then
    sudo -n prlimit --pid $$ --rtprio=95:95 --memlock=unlimited:unlimited || true
  fi
  if [[ ! -x "$OUT/volum-jack-probe" ]]; then
    cc -O2 -o "$OUT/volum-jack-probe" "$SCRIPT_DIR/linux/smoke/volum-jack-probe.c" -ljack -lm || return 1
  fi
  export JACK_DEFAULT_SERVER="volum-e2e-$$-$name"
  export JACK_NO_AUDIO_RESERVATION=1
  export JACK_NO_START_SERVER=1
  # Real-time first, the way the audio smoke does. WSL often refuses it; the
  # dummy server still runs with -r, and these scenarios do not count xruns.
  local jack_rt=""
  jackd --name "$JACK_DEFAULT_SERVER" -d dummy -r 48000 -p 256 >"$SESS/jackd.log" 2>&1 8>&- 9>&- &
  JACK_PID=$!
  if ! "$OUT/volum-jack-probe" wait-server 8; then
    kill "$JACK_PID" 2>/dev/null || true
    wait "$JACK_PID" 2>/dev/null || true
    JACK_PID=""
    jack_rt="-r"
    jackd -r --name "$JACK_DEFAULT_SERVER" -d dummy -r 48000 -p 256 >"$SESS/jackd.log" 2>&1 8>&- 9>&- &
    JACK_PID=$!
    if ! "$OUT/volum-jack-probe" wait-server 8; then
      echo "e2e: jackd did not come up" >&2
      cat "$SESS/jackd.log" >&2 || true
      end_session
      return 1
    fi
  fi
  echo "  jackd up${jack_rt:+ (no realtime)}"

  # ALSA_CONFIG_PATH replaces the system config, including the sequencer.
  # The default PCM stays null so nothing opens a speaker. seq.default is what
  # snd_seq_open("default") looks up; the MIDI sender and RtMidi both use that
  # name, and without it they fail even when /dev/snd/seq exists.
  cat >"$SESS/asound.conf" <<'ALSA'
pcm.!default { type null }
seq.hw { type hw }
seq.default { type hw }
ALSA
  export ALSA_CONFIG_PATH="$SESS/asound.conf"
  export PULSE_SERVER="unix:$SESS/no-pulse-server"
  export XDG_DATA_HOME="$SESS/xdg"
  DATA="$XDG_DATA_HOME/VoLum"
  mkdir -p "$DATA"
  LOG="$DATA/volum.log"
  # driver=1 / outdev=system selects the dummy JACK server. It is not evidence
  # that the app chose that device: a check has to read what the app wrote back.
  cat >"$DATA/settings.ini" <<'INI'
[audio]
driver=1
indev=system
outdev=system
in1=1
out1=1
out2=2
buffer=256
sr=48000
INI
  echo "  session $name DISPLAY=$DISPLAY JACK=$JACK_DEFAULT_SERVER"
}

log_mark() {
  if [[ -f "$LOG" ]]; then LOG_MARK=$(wc -c <"$LOG"); else LOG_MARK=0; fi
}

log_since() {
  if [[ ! -f "$LOG" ]]; then return 0; fi
  tail -c +"$((LOG_MARK + 1))" "$LOG" 2>/dev/null || true
}

find_gfx() {
  xwininfo -root -tree >"$SESS/tree.txt" 2>/dev/null || return 1
  python3 - "$SESS/tree.txt" <<'PY'
import re, sys
text = open(sys.argv[1], errors="replace").read()
exact = None
best = None
for line in text.splitlines():
    m = re.search(r"(0x[0-9a-fA-F]+).*\b(\d+)x(\d+)\+", line)
    if not m:
        continue
    wid, w, h = m.group(1), int(m.group(2)), int(m.group(3))
    if w == 900 and h == 600:
        exact = wid
        break
    if w >= 800 and h >= 500 and (best is None or w * h > best[0]):
        best = (w * h, wid)
if exact:
    print(exact)
elif best:
    print(best[1])
else:
    sys.exit(1)
PY
}

find_named() {
  local name="$1" id
  id=$(xdotool search --name "$name" 2>/dev/null | head -n 1 || true)
  [[ -n "$id" ]] && echo "$id"
}

wait_gfx() {
  local i id
  for i in $(seq 150); do
    id=$(find_gfx 2>/dev/null || true)
    if [[ -n "$id" ]]; then echo "$id"; return 0; fi
    if [[ -n "$APP_PID" ]] && ! kill -0 "$APP_PID" 2>/dev/null; then return 1; fi
    sleep 0.1
  done
  return 1
}

click_at() {
  local x="$1" y="$2" id
  id=$(find_gfx) || { echo "  no 900x600 window for click $x $y"; return 1; }
  xdotool mousemove --window "$id" --sync "$x" "$y" click 1 || return 1
  sleep "${3:-0.6}"
}

dblclick_at() {
  local x="$1" y="$2" id
  id=$(find_gfx) || { echo "  no 900x600 window for dblclick $x $y"; return 1; }
  xdotool mousemove --window "$id" --sync "$x" "$y" click --repeat 2 --delay 80 1 || return 1
  sleep "${3:-0.5}"
}

drag_at() {
  local x0="$1" y0="$2" x1="$3" y1="$4" steps="${5:-8}" id
  id=$(find_gfx) || { echo "  no 900x600 window for drag $x0,$y0 -> $x1,$y1"; return 1; }
  xdotool mousemove --window "$id" --sync "$x0" "$y0" mousedown 1 || return 1
  local s x y
  for s in $(seq 1 "$steps"); do
    x=$(( x0 + (x1 - x0) * s / steps ))
    y=$(( y0 + (y1 - y0) * s / steps ))
    xdotool mousemove --window "$id" --sync "$x" "$y" || { xdotool mouseup 1 || true; return 1; }
    sleep 0.03
  done
  xdotool mouseup 1 || return 1
  sleep 0.45
}

shot() {
  local dest="$1" id
  id=$(find_gfx 2>/dev/null || true)
  [[ -n "$id" ]] || return 0
  xwd -id "$id" -silent 2>/dev/null | convert xwd:- "$dest" 2>/dev/null || true
}

launch() {
  log_mark
  # A direct child, not a parenthesized subshell: bash's redirection of a
  # subshell can leave $! as a helper that exits immediately, so wait reports
  # "not a child" and the exit code is lost. The wrapper execs VoLum, so this
  # pid is the app and SIGTERM reaches it. CWD is the repo so ./rigs resolves.
  cat >"$SESS/run-app.sh" <<EOF
#!/bin/bash
cd $(printf '%q' "$ROOT") || exit 99
exec "\$@"
EOF
  chmod +x "$SESS/run-app.sh"
  if [[ ${#LAUNCH_ENV[@]} -gt 0 ]]; then
    "$SESS/run-app.sh" env "${LAUNCH_ENV[@]}" "$APP" "$@" >"$SESS/app.out" 2>&1 8>&- 9>&- &
  else
    "$SESS/run-app.sh" "$APP" "$@" >"$SESS/app.out" 2>&1 8>&- 9>&- &
  fi
  APP_PID=$!
}

quit_app() {
  local how="${1:-term}"
  [[ -n "$APP_PID" ]] || { APP_RC=hung; return 0; }
  case "$how" in
    term) kill -TERM "$APP_PID" 2>/dev/null || true ;;
    term2)
      # The first handler only sets the flag. A second SIGTERM, once that
      # handler has returned and before the quit finishes, _exit(3). Standard
      # signals coalesce, so the second one has to be a separate delivery.
      kill -TERM "$APP_PID" 2>/dev/null || true
      local i sent=0
      for i in 1 2 3 4 5 6 7 8; do
        sleep 0.005
        if kill -0 "$APP_PID" 2>/dev/null; then
          kill -TERM "$APP_PID" 2>/dev/null || true
          sent=1
          echo "  second SIGTERM about $((i * 5)) ms after the first; the process was still alive"
          break
        fi
      done
      [[ $sent == 1 ]] || echo "  process exited before a second SIGTERM could be delivered"
      ;;
    kill) kill -KILL "$APP_PID" 2>/dev/null || true ;;
  esac
  local i
  for i in $(seq 200); do
    kill -0 "$APP_PID" 2>/dev/null || break
    sleep 0.1
  done
  if kill -0 "$APP_PID" 2>/dev/null; then
    kill -9 "$APP_PID" 2>/dev/null || true
    wait "$APP_PID" 2>/dev/null || true
    APP_PID=""
    APP_RC=hung
    return 0
  fi
  # wait has to run in this shell. A command substitution would be a subshell,
  # and that subshell is not the parent of the app.
  APP_RC=0
  wait "$APP_PID" || APP_RC=$?
  APP_PID=""
}

wait_log() {
  local pattern="$1" secs="${2:-8}" i
  for i in $(seq $((secs * 10))); do
    if log_since | grep -a -E -q "$pattern"; then return 0; fi
    sleep 0.1
  done
  return 1
}

json_py() {
  python3 - "$@"
}

# --- fakes -----------------------------------------------------------------

write_fakes() {
  local dir="$1" mode="$2"
  mkdir -p "$dir"
  cat >"$dir/gdbus" <<'EOF'
#!/bin/bash
printf 'TOOL gdbus\n' >> "${VOLUM_E2E_TOOL_LOG:-/tmp/volum-e2e-tool.log}"
printf 'ARG %s\n' "$@" >> "${VOLUM_E2E_TOOL_LOG:-/tmp/volum-e2e-tool.log}"
exit 1
EOF
  cat >"$dir/dialog-fake" <<'EOF'
#!/bin/bash
# Absolute paths: the kdialog scenario removes /usr/bin from PATH so the real
# zenity is not found, and basename/cat would otherwise disappear with it.
log="${VOLUM_E2E_TOOL_LOG:-/tmp/volum-e2e-tool.log}"
name=$(/usr/bin/basename "$0" 2>/dev/null || echo tool)
{
  printf 'TOOL %s\n' "$name"
  printf 'ARG %s\n' "$@"
} >> "$log"
if [[ "${VOLUM_E2E_DIALOG_CANCEL:-}" == 1 ]]; then
  exit 1
fi
if [[ -n "${VOLUM_E2E_DIALOG_FILE:-}" && -f "${VOLUM_E2E_DIALOG_FILE}" ]]; then
  /bin/cat "${VOLUM_E2E_DIALOG_FILE}" 2>/dev/null || /usr/bin/cat "${VOLUM_E2E_DIALOG_FILE}"
  exit 0
fi
if [[ -n "${VOLUM_E2E_DIALOG_STDOUT:-}" ]]; then
  printf '%s\n' "$VOLUM_E2E_DIALOG_STDOUT"
fi
exit 0
EOF
  chmod +x "$dir/gdbus" "$dir/dialog-fake"
  rm -f "$dir/zenity" "$dir/kdialog"
  if [[ "$mode" == kdialog ]]; then
    cp "$dir/dialog-fake" "$dir/kdialog"
    chmod +x "$dir/kdialog"
  else
    cp "$dir/dialog-fake" "$dir/zenity"
    chmod +x "$dir/zenity"
  fi
}

# --- scenarios -------------------------------------------------------------

scenario_fresh() {
  LEG=fresh
  echo ""
  echo "[fresh] first launch with no library"
  begin_session fresh || { check "session started" 0; return; }
  launch
  local id
  id=$(wait_gfx || true)
  check "app opened a window" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  local rc
  quit_app term; rc=$APP_RC
  check_eq "SIGTERM quits with exit 0" 0 "$rc"
  check "volum-settings.json written" "$([[ -f "$DATA/volum-settings.json" ]] && echo 1 || echo 0)"
  check "volum.log written" "$([[ -f "$LOG" ]] && echo 1 || echo 0)"
  local mode tip preset
  mode=$(json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
print(j.get("volumUiMode",""))
PY
)
  tip=$(json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
v=j.get("buildTipSeen")
print("true" if v is True else "false" if v is False else "")
PY
)
  preset=$(json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
print(j.get("volumActivePresetId",""))
PY
)
  check_eq "a fresh install opens on PLAY" play "$mode"
  check_eq "the Tweak your sound note is still pending" false "$tip"
  check_eq "a fresh install starts on the first Factory Sound" "factory:12:v1" "$preset"
  local recall=0
  if [[ -f "$LOG" ]] && grep -a -q "recall slot=0 amp=factory:12 preset=factory:12:v1" "$LOG"; then recall=1; fi
  check "first launch recalls program 0" "$recall"
  local startup=0
  if [[ -f "$LOG" ]] && grep -a -q "startup" "$LOG"; then startup=1; fi
  check "log records startup" "$startup"
  local stream=0
  if [[ -f "$LOG" ]] && grep -a -q "stream open:" "$LOG"; then stream=1; fi
  check "log records the audio stream" "$stream"
  local key
  key=$(json_py "$DATA/content/volum-content.json" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
rows=j.get("midiSoundMap") or []
parts=[]
for row in sorted(rows, key=lambda r: int(r["slot"])):
    parts.append("%s:%s:%s" % (row["slot"], row["ampId"], row["presetId"]))
print("|".join(parts))
PY
)
  check_eq "PLAY pre-filled with five Factory Sounds on programs 0-4" "$PREFILL" "$key"
  json_py "$DATA/content/volum-content.json" <<'PY'
import json,sys
p=sys.argv[1]
j=json.load(open(p))
j["midiSoundMap"]=[]
json.dump(j, open(p,"w"))
PY
  launch
  id=$(wait_gfx || true)
  check "relaunch with a cleared board opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 1
  quit_app term; rc=$APP_RC
  check_eq "relaunch with a cleared board closed" 0 "$rc"
  local cleared
  cleared=$(json_py "$DATA/content/volum-content.json" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
print("yes" if "midiSoundMap" in j else "no")
print("|".join("%s:%s:%s" % (r["slot"], r["ampId"], r["presetId"]) for r in sorted(j.get("midiSoundMap") or [], key=lambda r: int(r["slot"]))))
PY
)
  local has empty
  has=$(printf '%s\n' "$cleared" | sed -n '1p')
  empty=$(printf '%s\n' "$cleared" | sed -n '2p')
  check_eq "cleared board keeps its midiSoundMap key" yes "$has"
  check_eq "cleared board is not pre-filled again" "" "$empty"
  end_session
}

scenario_presets() {
  LEG=presets
  echo ""
  echo "[presets] per-amp preset memory, then amp and preset switch"
  begin_session presets || { check "session started" 0; return; }
  launch
  local id
  id=$(wait_gfx || true)
  check "prep launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  quit_app term >/dev/null
  json_py "$DATA/content/volum-content.json" "$DATA/volum-settings.json" <<'PY'
import json,sys
content, settings = sys.argv[1], sys.argv[2]
reg=json.load(open(content))
banks=reg.setdefault("presetBanks", {})
banks["factory:0"]=[{"id":"preset_e2e_focused","name":"E2E Focused","settings":{}}]
banks["factory:5"]=[{"id":"preset_e2e_away","name":"E2E Away","settings":{}}]
json.dump(reg, open(content,"w"))
s=json.load(open(settings))
s["volumCustomMainId"]=""
s["lastAmpIdx"]=0
s["volumActivePresetId"]="preset_e2e_focused"
s["volumActivePresetIdByOwner"]={"factory:0":"preset_e2e_focused","factory:5":"preset_e2e_away"}
json.dump(s, open(settings,"w"))
PY
  local before
  before=$(python3 -c 'import os,sys; print(os.stat(sys.argv[1]).st_mtime_ns)' "$DATA/volum-settings.json")
  launch
  id=$(wait_gfx || true)
  check "seeded launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  local rc
  quit_app term; rc=$APP_RC
  check_eq "seeded launch closed" 0 "$rc"
  local after
  after=$(python3 -c 'import os,sys; print(os.stat(sys.argv[1]).st_mtime_ns)' "$DATA/volum-settings.json")
  check "settings rewritten on shutdown" "$([[ "$before" != "$after" ]] && echo 1 || echo 0)"
  local away focused
  away=$(json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
m=j.get("volumActivePresetIdByOwner") or {}
print(m.get("factory:5",""))
PY
)
  focused=$(json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
m=j.get("volumActivePresetIdByOwner") or {}
print(m.get("factory:0",""))
PY
)
  check_eq "focused amp keeps its preset" preset_e2e_focused "$focused"
  check_eq "amp never visited keeps its preset" preset_e2e_away "$away"

  launch
  id=$(wait_gfx || true)
  check "preset-switch launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  wait_log "recall slot=0 " 10 || true
  sleep 1
  click_at 803 175 0.8
  shot "$SESS/preset-switch.png"
  sleep 0.5
  quit_app term; rc=$APP_RC
  check_eq "preset-switch launch closed" 0 "$rc"
  local slot active
  slot=$(json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
print(j.get("lastPlaySlot",""))
PY
)
  active=$(json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
print(j.get("volumActivePresetId",""))
PY
)
  away=$(json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
m=j.get("volumActivePresetIdByOwner") or {}
print(m.get("factory:5",""))
PY
)
  check_eq "clicking PLAY sound 1 selects program 1" 1 "$slot"
  check_eq "clicking PLAY sound 1 recalls SLO Crunch" "factory:13:v2" "$active"
  check_eq "the unvisited amp still keeps its preset" preset_e2e_away "$away"

  json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
p=sys.argv[1]
j=json.load(open(p))
j["volumUiMode"]="build"
j["buildTipSeen"]=True
json.dump(j, open(p,"w"))
PY
  launch
  id=$(wait_gfx || true)
  check "amp-switch launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  # Diezel's star while Soldano, the amp of SLO Crunch, is the chosen one.
  click_at 828 120 0.8
  shot "$SESS/amp-switch.png"
  quit_app term; rc=$APP_RC
  check_eq "amp-switch launch closed" 0 "$rc"
  local amp
  amp=$(json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
print(j.get("lastAmpIdx",""))
PY
)
  check_eq "clicking the star of amp 3 selects it" 3 "$amp"
  end_session
}

pack_clicks_export() {
  click_at 869 22 0.8
  click_at 600 113 0.8
  click_at 525 346 0.8
  click_at 529 473 0.4
}

pack_clicks_import() {
  click_at 869 22 0.8
  click_at 600 113 0.8
  click_at 718 346 0.4
}

scenario_pack() {
  LEG=pack
  echo ""
  echo "[pack] export and open through VOLUM_PACK_SAVE_PATH / VOLUM_PACK_OPEN_PATH"
  begin_session pack || { check "session started" 0; return; }
  launch
  local id
  id=$(wait_gfx || true)
  check "source library opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  quit_app term >/dev/null
  local drop="$SESS/drop.volumpack"
  LAUNCH_ENV=("VOLUM_PACK_SAVE_PATH=$drop")
  launch
  id=$(wait_gfx || true)
  check "export launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  pack_clicks_export
  local i got=0
  for i in $(seq 30); do
    [[ -f "$drop" ]] && { got=1; break; }
    sleep 0.1
  done
  check "export wrote the .volumpack" "$got"
  local wrote=0
  if log_since | grep -a -q "export wrote "; then wrote=1; fi
  check "log line is export wrote" "$wrote"
  local rc
  quit_app term; rc=$APP_RC
  check_eq "export launch closed" 0 "$rc"
  LAUNCH_ENV=()
  local zipok=0
  if [[ -f "$drop" ]] && python3 -c 'import zipfile,sys; z=zipfile.ZipFile(sys.argv[1]); sys.exit(0 if "manifest.json" in z.namelist() else 1)' "$drop"; then zipok=1; fi
  check "pack is a zip with manifest.json" "$zipok"

  local open_root="$SESS/open-xdg"
  export XDG_DATA_HOME="$open_root"
  DATA="$XDG_DATA_HOME/VoLum"
  mkdir -p "$DATA"
  LOG="$DATA/volum.log"
  cat >"$DATA/settings.ini" <<'INI'
[audio]
driver=1
indev=system
outdev=system
in1=1
out1=1
out2=2
buffer=256
sr=48000
INI
  LAUNCH_ENV=("VOLUM_PACK_OPEN_PATH=$drop")
  launch
  id=$(wait_gfx || true)
  check "import launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  log_mark
  pack_clicks_import
  local opened=0
  if wait_log "opened " 8; then opened=1; fi
  check "log line is opened" "$opened"
  quit_app term; rc=$APP_RC
  check_eq "import launch closed" 0 "$rc"
  LAUNCH_ENV=()
  end_session
}

make_wav() {
  python3 - "$1" "$2" <<'PY'
import math, struct, sys, os
path, seed = sys.argv[1], int(sys.argv[2])
os.makedirs(os.path.dirname(path), exist_ok=True)
frames = 256
data = b"".join(struct.pack("<h", int(math.exp(-i/24.0)*12000*math.cos((i+seed)*0.7))) for i in range(frames))
body = b"RIFF" + struct.pack("<I", 36+len(data)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, 48000, 96000, 2, 16) + b"data" + struct.pack("<I", len(data)) + data
open(path, "wb").write(body)
PY
}

make_nam() {
  python3 - "$1" "$2" <<'PY'
import os, sys
path, seed = sys.argv[1], int(sys.argv[2])
os.makedirs(os.path.dirname(path), exist_ok=True)
open(path, "wb").write(b"NAM\n" + bytes([seed & 0xFF]) * 64 + b"\n")
PY
}

import_batch() {
  local kind="$1" ext="$2"
  local src="$SESS/picked-$kind"
  local stem="Cab_XY_asdasd_Studio_412_Brit_V30_D57"
  local f1="$src/${stem}_1.$ext" f2="$src/${stem}_2.$ext" f3="$src/${stem}_3.$ext"
  local f4="$src/Copy of take 1.$ext" f5="$src/other/${stem}_1.$ext"
  if [[ "$ext" == wav ]]; then
    make_wav "$f1" 1; make_wav "$f2" 2; make_wav "$f3" 3; cp "$f1" "$f4"; make_wav "$f5" 4
  else
    make_nam "$f1" 1; make_nam "$f2" 2; make_nam "$f3" 3; cp "$f1" "$f4"; make_nam "$f5" 4
  fi
  local joined
  joined=$(python3 -c 'import sys; print("|".join(sys.argv[1:]))' "$f1" "$f2" "$f3" "$f4" "$f5")
  LAUNCH_ENV=("VOLUM_IMPORT_OPEN_PATHS=$joined")
  launch
  local id
  id=$(wait_gfx || true)
  check "[$kind] app opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  if [[ "$kind" == IR ]]; then
    click_at 545 393 0.6
    click_at 545 415 0.7
  else
    # The capture name under NAM 1 on the signal line opens the pedal menu; Manage is its last row.
    click_at 143 523 0.6
    click_at 210 558 0.7
  fi
  click_at 450 175 1.2
  shot "$SESS/import-$kind.png"
  local rc
  quit_app term; rc=$APP_RC
  check_eq "[$kind] app closed" 0 "$rc"
  LAUNCH_ENV=()
  local count names uniq
  count=$(json_py "$DATA/content/volum-content.json" "$kind" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
key="irLibrary" if sys.argv[2]=="IR" else "customPedals"
items=j.get(key) or []
names=[it.get("name","") for it in items]
print(len(items))
print(len(set(names)))
print("|".join(names))
PY
)
  local n u listed
  n=$(printf '%s\n' "$count" | sed -n '1p')
  u=$(printf '%s\n' "$count" | sed -n '2p')
  listed=$(printf '%s\n' "$count" | sed -n '3p')
  check_eq "[$kind] four of five picked files imported" 4 "$n"
  check_eq "[$kind] every imported name is distinct" "$n" "$u"
  echo "  [$kind] names: $listed"
}

prepare_build() {
  launch
  local id
  id=$(wait_gfx || true)
  check "build prep opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  quit_app term >/dev/null
  json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
p=sys.argv[1]
j=json.load(open(p))
j["volumUiMode"]="build"
j["buildTipSeen"]=True
json.dump(j, open(p,"w"))
PY
}

scenario_import() {
  LEG=import
  echo ""
  echo "[import] Manage > Add through VOLUM_IMPORT_OPEN_PATHS"
  begin_session import-ir || { check "session started" 0; return; }
  prepare_build
  import_batch IR wav
  end_session
  begin_session import-pedal || { check "pedal session started" 0; return; }
  prepare_build
  import_batch pedal nam
  end_session
}

ensure_seq() {
  [[ -e /dev/snd/seq ]] && return 0
  if sudo -n true 2>/dev/null; then
    sudo -n modprobe snd-seq 2>/dev/null || true
    if [[ ! -e /dev/snd/seq ]]; then
      # GitHub's azure kernel ships snd-seq in linux-modules-extra, not the
      # base modules package. A kernel built with CONFIG_SND_SEQUENCER unset
      # (the WSL kernel on the box) still has nothing to load.
      local extra="linux-modules-extra-$(uname -r)"
      if apt-cache show "$extra" >/dev/null 2>&1; then
        sudo -n apt-get install -y --no-install-recommends "$extra" || true
        sudo -n depmod -a || true
        sudo -n modprobe snd-seq 2>/dev/null || true
      fi
    fi
    sudo -n modprobe snd-virmidi 2>/dev/null || true
    if [[ -e /dev/snd/seq ]]; then sudo -n chmod a+rw /dev/snd/seq || true; fi
  fi
  [[ -e /dev/snd/seq ]]
}

scenario_midi() {
  LEG=midi
  echo ""
  echo "[midi] Program Change and CC 102 through an ALSA virtual port"
  if ! ensure_seq; then
    # Same shape as the Windows harness when loopMIDI is absent: a missing port
    # is a skip, and --require-midi makes it a failure. The WSL kernel is built
    # with CONFIG_SND_SEQUENCER unset, and the GitHub azure image has no snd-seq
    # module even after linux-modules-extra.
    local why="no /dev/snd/seq (snd-seq did not load; this kernel has no sequencer module)"
    if [[ "${REQUIRE_MIDI:-0}" == 1 ]]; then
      check "ALSA sequencer /dev/snd/seq is present" 0 "$why"
    else
      skip "Program Change and CC 102 recall" "$why"
    fi
    return
  fi
  check "ALSA sequencer /dev/snd/seq is present" 1
  begin_session midi || { check "session started" 0; return; }
  cat >"$SESS/volum-alsa-midi.c" <<'EOF'
#include <alsa/asoundlib.h>
#include <stdio.h>
#include <string.h>
int main(void) {
  snd_seq_t *seq = NULL;
  if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_OUTPUT, 0) < 0) {
    fprintf(stderr, "snd_seq_open failed\n");
    return 1;
  }
  snd_seq_set_client_name(seq, "VoLum Loop");
  int port = snd_seq_create_simple_port(seq, "out",
      SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
      SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
  if (port < 0) return 1;
  int client = snd_seq_client_id(seq);
  printf("RTMIDI VoLum Loop:out %d:%d\n", client, port);
  fflush(stdout);
  char line[128];
  while (fgets(line, sizeof line, stdin)) {
    char cmd[16];
    int a = 0, b = 0, c = 0;
    int n = sscanf(line, "%15s %d %d %d", cmd, &a, &b, &c);
    if (n < 2) continue;
    if (!strcmp(cmd, "quit")) {
      snd_seq_delete_simple_port(seq, port);
      snd_seq_close(seq);
      printf("SENT quit\n");
      fflush(stdout);
      return 0;
    }
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, port);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    if (!strcmp(cmd, "pc") && n >= 3) snd_seq_ev_set_pgmchange(&ev, a, b);
    else if (!strcmp(cmd, "cc") && n >= 4) snd_seq_ev_set_controller(&ev, a, b, c);
    else if (!strcmp(cmd, "as")) { ev.type = SND_SEQ_EVENT_SENSING; ev.data.control.channel = a; }
    else continue;
    snd_seq_event_output(seq, &ev);
    snd_seq_drain_output(seq);
    printf("SENT %s\n", cmd);
    fflush(stdout);
  }
  return 0;
}
EOF
  gcc -O2 -o "$SESS/volum-alsa-midi" "$SESS/volum-alsa-midi.c" -lasound || { check "midi sender built" 0; end_session; return; }
  check "midi sender built" 1
  rm -f "$SESS/midi.cmd"
  mkfifo "$SESS/midi.cmd"
  "$SESS/volum-alsa-midi" <"$SESS/midi.cmd" >"$SESS/midi.out" 2>"$SESS/midi.err" &
  local midi_pid=$!
  exec 8>"$SESS/midi.cmd"
  local i name=""
  for i in $(seq 50); do
    name=$(sed -n 's/^RTMIDI //p' "$SESS/midi.out" | head -n 1)
    [[ -n "$name" ]] && break
    sleep 0.1
  done
  check "virtual port is listed by name" "$([[ -n "$name" ]] && echo 1 || echo 0)" "$name"
  if [[ -z "$name" ]]; then
    exec 8>&- || true
    kill "$midi_pid" 2>/dev/null || true
    end_session
    return
  fi
  python3 - "$DATA/settings.ini" "$name" <<'PY'
import sys
path, name = sys.argv[1], sys.argv[2]
with open(path, "a", encoding="ascii") as f:
    f.write("[midi]\nindev=%s\nindev2=%s\noutdev=off\ninchan=0\noutchan=0\n" % (name, name))
PY
  python3 - "$DATA/content/volum-content.json" <<'PY'
import json, os, sys
path = sys.argv[1]
os.makedirs(os.path.dirname(path), exist_ok=True)
board = [
    (3, "factory:12", "factory:12:v1"),
    (9, "factory:6", "factory:6:v1"),
    (42, "factory:0", "factory:0:v2"),
    (100, "factory:8", "factory:8:v1"),
    (101, "factory:13", "factory:13:v2"),
]
json.dump({"schemaVersion": 4, "midiSoundMap": [
    {"slot": s, "ampId": a, "presetId": p} for s, a, p in board
]}, open(path, "w"))
PY
  launch
  local id
  id=$(wait_gfx || true)
  check "app opened a window" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  local missed=0
  if grep -a -q "could not open the saved MIDI port" "$LOG" 2>/dev/null; then missed=1; fi
  check "the standalone opened the virtual port" "$([[ $missed == 0 ]] && echo 1 || echo 0)"

  midi_send() { echo "$1" >&8; }

  log_mark
  midi_send "pc 0 9"
  local ok=0
  if wait_log "recall slot=9 amp=factory:6 preset=factory:6:v1" 6; then ok=1; fi
  check "Program Change 9 recalls program 9" "$ok" "$(log_since | tr '\n' ' ')"

  log_mark
  midi_send "cc 0 102 42"
  ok=0
  if wait_log "recall slot=42 amp=factory:0 preset=factory:0:v2" 6; then ok=1; fi
  check "CC 102 value 42 recalls program 42" "$ok" "$(log_since | tr '\n' ' ')"

  log_mark
  local n
  for n in $(seq 64); do midi_send "as 0"; done
  midi_send "pc 0 9"
  ok=0
  if wait_log "recall slot=9 amp=factory:6 preset=factory:6:v1" 6; then ok=1; fi
  check "64 Active Sensing messages cannot crowd out the following Program Change" "$ok"

  log_mark
  midi_send "pc 0 7"
  ok=0
  if wait_log "slot=7 has no playable Sound; ignored" 6; then ok=1; fi
  check "Program Change 7 is ignored: program 7 is empty" "$ok" "$(log_since | tr '\n' ' ')"
  local recalled=0
  if log_since | grep -a -q "^.*recall "; then recalled=1; fi
  # The ignored line is the only new midi line; a recall in this slice is a failure.
  local bad=0
  if log_since | grep -a "\[midi\]" | grep -a -q "recall "; then bad=1; fi
  check "the empty program recalls nothing" "$([[ $bad == 0 ]] && echo 1 || echo 0)"

  log_mark
  for n in 3 100 9 42 101; do midi_send "pc 0 $n"; sleep 0.05; done
  ok=0
  if wait_log "recall slot=101 amp=factory:13 preset=factory:13:v2" 6; then ok=1; fi
  check "a burst ends on program 101" "$ok" "$(log_since | tr '\n' ' ')"
  local rc
  quit_app term; rc=$APP_RC
  check_eq "app closed gracefully with the MIDI port open" 0 "$rc"
  local saved
  saved=$(json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
j=json.load(open(sys.argv[1]))
print(j.get("lastPlaySlot",""))
print(j.get("volumActivePresetId",""))
PY
)
  check_eq "saved PLAY cursor is the last program played" 101 "$(printf '%s\n' "$saved" | sed -n '1p')"
  check_eq "saved active preset is the last Sound recalled" "factory:13:v2" "$(printf '%s\n' "$saved" | sed -n '2p')"

  json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
p=sys.argv[1]
j=json.load(open(p))
j["midiCh"]=2
json.dump(j, open(p,"w"))
PY
  launch
  id=$(wait_gfx || true)
  check "[one channel 2] app opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  log_mark
  midi_send "pc 0 3"
  midi_send "cc 0 102 9"
  sleep 2
  local ch1
  ch1=$(log_since | grep -a "\[midi\]" | grep -a -E "recall |ignored" || true)
  check_eq "[one channel 2] channel-1 messages are ignored" "" "$ch1"
  log_mark
  midi_send "cc 1 102 100"
  ok=0
  if wait_log "recall slot=100 amp=factory:8 preset=factory:8:v1" 6; then ok=1; fi
  check "[one channel 2] channel-2 CC 102 value 100 recalls program 100" "$ok"
  log_mark
  midi_send "pc 1 42"
  ok=0
  if wait_log "recall slot=42 amp=factory:0 preset=factory:0:v2" 6; then ok=1; fi
  check "[one channel 2] channel-2 Program Change 42 recalls program 42" "$ok"
  quit_app term; rc=$APP_RC
  check_eq "[one channel 2] app closed" 0 "$rc"
  local mch
  mch=$(json_py "$DATA/volum-settings.json" <<'PY'
import json,sys
print(json.load(open(sys.argv[1])).get("midiCh",""))
PY
)
  check_eq "[one channel 2] One channel = 2 survives the quit" 2 "$mch"
  # Drop the sequencer client while the process can still run userspace, then
  # stop tracking it. A blocking wait here used to hang the guest after the checks.
  echo "quit 0" >&8 || true
  local i
  for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
    if ! kill -0 "$midi_pid" 2>/dev/null; then
      break
    fi
    sleep 0.1
  done
  kill -9 "$midi_pid" 2>/dev/null || true
  exec 8>&- || true
  disown "$midi_pid" 2>/dev/null || true
  end_session
}

scenario_preferences() {
  LEG=preferences
  echo ""
  echo "[preferences] --preferences lists the dummy JACK device"
  begin_session preferences || { check "session started" 0; return; }
  local listed
  listed=$("$APP" --list-audio-devices 2>"$SESS/list.err" || true)
  printf '%s\n' "$listed" >"$SESS/list.txt"
  local has_jack=0 has_system=0
  if printf '%s\n' "$listed" | grep -a -q "JACK"; then has_jack=1; fi
  if printf '%s\n' "$listed" | grep -a -q "system"; then has_system=1; fi
  check "--list-audio-devices lists JACK" "$has_jack"
  check "--list-audio-devices lists the dummy device system" "$has_system"
  # The seed already says driver=1 / outdev=system. Snapshot it so the check
  # after quit can tell the app's rewrite from the bytes this script planted.
  cp "$DATA/settings.ini" "$SESS/settings.seed"
  log_mark
  launch --preferences
  local id
  id=$(wait_gfx || true)
  check "app opened a window" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  local pref="" i
  for i in $(seq 50); do
    pref=$(find_named "Preferences" || true)
    [[ -n "$pref" ]] && break
    sleep 0.1
  done
  check "Preferences dialog opened" "$([[ -n "$pref" ]] && echo 1 || echo 0)"
  sleep 0.6
  local drivers=0
  if wait_log "Preferences drivers: .*JACK" 8; then drivers=1; fi
  check "log lists JACK among Preferences drivers" "$drivers"
  if [[ -n "$pref" ]]; then
    xwd -id "$pref" -silent >"$SESS/preferences.xwd" 2>/dev/null || true
    convert "$SESS/preferences.xwd" "$SESS/preferences.png" 2>/dev/null || true
  fi
  local ocr=""
  if [[ -f "$SESS/preferences.png" ]]; then
    ocr=$(tesseract "$SESS/preferences.png" stdout --psm 6 2>/dev/null || true)
    if ! printf '%s\n' "$ocr" | grep -a -q "JACK"; then
      convert "$SESS/preferences.png" -resize 200% "$SESS/preferences-big.png" 2>/dev/null || true
      ocr+=$'\n'"$(tesseract "$SESS/preferences-big.png" stdout --psm 6 2>/dev/null || true)"
    fi
    printf '%s\n' "$ocr" >"$SESS/preferences.txt"
    echo "  preferences ocr: $(printf '%s\n' "$ocr" | tr '\n' ' ')"
  fi
  local saw_jack=0 saw_system=0
  if printf '%s\n' "$ocr" | grep -a -q "JACK"; then saw_jack=1; fi
  if printf '%s\n' "$ocr" | grep -a -qi "system"; then saw_system=1; fi
  check "Preferences dialog shows JACK" "$saw_jack"
  check "Preferences dialog shows the dummy device system" "$saw_system"
  local rc
  quit_app term; rc=$APP_RC
  check_eq "SIGTERM while Preferences is open quits with exit 0" 0 "$rc"
  # Grepping the seed stays green when the combo label is renamed to "Jack":
  # driver=1 does not contain the label. The app logs the label it put in the
  # combo ("Preferences drivers: ...") and rewrites settings.ini on the way out.
  local drivers_line label_jack=0 rewritten=0 ini_dev=0 ini_jack=0
  drivers_line=$(log_since | grep -a "Preferences drivers:" || true)
  if printf '%s\n' "$drivers_line" | grep -a -w -q "JACK"; then label_jack=1; fi
  # UpdateINI adds the midi section and in2, which the seed does not have, so a
  # byte-identical file means the process never wrote it back.
  if [[ -f "$DATA/settings.ini" && -f "$SESS/settings.seed" ]] && ! cmp -s "$DATA/settings.ini" "$SESS/settings.seed"; then
    rewritten=1
  fi
  if [[ -f "$DATA/settings.ini" ]] && grep -a -q "^outdev=system" "$DATA/settings.ini"; then ini_dev=1; fi
  if [[ $label_jack == 1 && $rewritten == 1 && $ini_dev == 1 ]]; then ini_jack=1; fi
  check "settings.ini still names the JACK system device" "$ini_jack" "drivers='$(printf '%s' "$drivers_line" | tr '\n' ' ')' rewritten=$rewritten outdev=$ini_dev"
  check "volum-settings.json persisted" "$([[ -f "$DATA/volum-settings.json" ]] && echo 1 || echo 0)"
  end_session
}

scenario_shutdown() {
  LEG=shutdown
  echo ""
  echo "[shutdown] SIGTERM persists settings; a second signal exits at once"
  begin_session shutdown || { check "session started" 0; return; }
  launch
  local id
  id=$(wait_gfx || true)
  check "app opened a window" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  local rc
  quit_app term; rc=$APP_RC
  check_eq "SIGTERM exits 0" 0 "$rc"
  local audio=0 plugin=0
  if [[ -f "$LOG" ]] && grep -a -q "audio teardown complete" "$LOG"; then audio=1; fi
  if [[ -f "$LOG" ]] && grep -a -q "plugin teardown complete" "$LOG"; then plugin=1; fi
  check "audio teardown complete" "$audio"
  check "plugin teardown complete" "$plugin"
  check "settings.ini persisted" "$([[ -f "$DATA/settings.ini" ]] && echo 1 || echo 0)"
  check "volum-settings.json persisted" "$([[ -f "$DATA/volum-settings.json" ]] && echo 1 || echo 0)"
  launch
  id=$(wait_gfx || true)
  check "second launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 1
  quit_app term2; rc=$APP_RC
  check_eq "a second SIGTERM exits at once with code 3" 3 "$rc"
  end_session
}

dialog_env() {
  local mode="$1" stdout="$2" cancel="$3"
  local dir="$SESS/fakes"
  write_fakes "$dir" "$mode"
  export VOLUM_E2E_TOOL_LOG="$SESS/tools.log"
  : >"$VOLUM_E2E_TOOL_LOG"
  printf '%s\n' "$stdout" >"$SESS/dialog-stdout.txt"
  # kdialog is the case with zenity missing. Which() searches the whole PATH,
  # so the real zenity has to be absent, not merely later than the fake directory.
  local path_rest="$PATH"
  if [[ "$mode" == kdialog ]]; then
    path_rest=""
    local d
    local dirs=()
    IFS=: read -ra dirs <<< "$PATH"
    for d in "${dirs[@]}"; do
      [[ -z "$d" ]] && continue
      [[ -x "$d/zenity" || -x "$d/kdialog" || -x "$d/gdbus" ]] && continue
      path_rest+="${path_rest:+:}$d"
    done
  fi
  LAUNCH_ENV=("PATH=$dir:$path_rest" "VOLUM_E2E_TOOL_LOG=$VOLUM_E2E_TOOL_LOG" "VOLUM_E2E_DIALOG_FILE=$SESS/dialog-stdout.txt" "VOLUM_E2E_DIALOG_CANCEL=$cancel")
}

scenario_dialog_export() {
  LEG=dialog-export
  echo ""
  echo "[dialog-export] fake zenity save path, including a space"
  begin_session dialog-export || { check "session started" 0; return; }
  launch
  wait_gfx >/dev/null || true
  sleep 2
  quit_app term >/dev/null
  local dest="$SESS/My VoLum Pack.volumpack"
  dialog_env zenity "$dest" 0
  launch
  local id
  id=$(wait_gfx || true)
  check "export launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  log_mark
  pack_clicks_export
  local got=0 i
  for i in $(seq 40); do [[ -f "$dest" ]] && { got=1; break; }; sleep 0.1; done
  check "the .volumpack is written at the zenity path" "$got"
  local wrote=0
  if log_since | grep -a -q "export wrote "; then wrote=1; fi
  check "log line is the same export wrote text" "$wrote"
  local used=0
  if grep -a -q "TOOL zenity" "$SESS/tools.log"; then used=1; fi
  check "zenity ran (the env hook did not replace it)" "$used"
  quit_app term >/dev/null
  LAUNCH_ENV=()
  local cancel_dest="$SESS/should-not-exist.volumpack"
  dialog_env zenity "$cancel_dest" 1
  launch
  id=$(wait_gfx || true)
  check "cancel launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  log_mark
  : >"$SESS/tools.log"
  pack_clicks_export
  sleep 1.5
  check "cancel writes nothing" "$([[ ! -f "$cancel_dest" ]] && echo 1 || echo 0)"
  local wrote2=0
  if log_since | grep -a -q "export wrote "; then wrote2=1; fi
  check "cancel does not log export wrote" "$([[ $wrote2 == 0 ]] && echo 1 || echo 0)"
  quit_app term >/dev/null
  LAUNCH_ENV=()
  end_session
}

scenario_dialog_open() {
  LEG=dialog-open
  echo ""
  echo "[dialog-open] fake zenity returns a pack; cancel leaves the library"
  begin_session dialog-open || { check "session started" 0; return; }
  launch
  wait_gfx >/dev/null || true
  sleep 2
  quit_app term >/dev/null
  local pack="$SESS/library.volumpack"
  LAUNCH_ENV=("VOLUM_PACK_SAVE_PATH=$pack")
  launch
  wait_gfx >/dev/null || true
  sleep 2
  pack_clicks_export
  local i
  for i in $(seq 30); do [[ -f "$pack" ]] && break; sleep 0.1; done
  check "setup export wrote a pack" "$([[ -f "$pack" ]] && echo 1 || echo 0)"
  quit_app term >/dev/null
  LAUNCH_ENV=()
  local hash_before
  hash_before=$(python3 -c 'import hashlib,sys; print(hashlib.sha256(open(sys.argv[1],"rb").read()).hexdigest())' "$DATA/content/volum-content.json")
  dialog_env zenity "$pack" 0
  launch
  local id
  id=$(wait_gfx || true)
  check "open launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  click_at 869 22 0.8
  click_at 600 113 0.8
  shot "$SESS/before-open.png"
  log_mark
  click_at 718 346 0.4
  local opened=0
  if wait_log "\[pack\] opened " 8; then opened=1; fi
  check "log line is opened" "$opened"
  sleep 0.4
  shot "$SESS/after-open.png"
  local differ=0
  if [[ -f "$SESS/before-open.png" && -f "$SESS/after-open.png" ]]; then
    local ae
    ae=$(compare -metric AE "$SESS/before-open.png" "$SESS/after-open.png" null: 2>&1 || true)
    echo "  open overlay AE=$ae"
    # The Import click without an overlay is menu flicker, measured at 7377.
    # The pack overlay covers most of the window, measured at about 530k.
    # 100000 is between them, so flicker cannot pass this check.
    if [[ "${ae%% *}" -gt 100000 ]]; then differ=1; fi
  fi
  check "the import screen is showing" "$differ"
  quit_app term >/dev/null
  LAUNCH_ENV=()

  hash_before=$(python3 -c 'import hashlib,sys; print(hashlib.sha256(open(sys.argv[1],"rb").read()).hexdigest())' "$DATA/content/volum-content.json")
  dialog_env zenity "$pack" 1
  launch
  id=$(wait_gfx || true)
  check "cancel launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  click_at 869 22 0.8
  click_at 600 113 0.8
  shot "$SESS/before-cancel.png"
  log_mark
  click_at 718 346 0.4
  sleep 1.5
  shot "$SESS/after-cancel.png"
  local opened2=0
  if log_since | grep -a -q "\[pack\] opened "; then opened2=1; fi
  check "cancel does not log opened" "$([[ $opened2 == 0 ]] && echo 1 || echo 0)"
  local same=0
  if [[ -f "$SESS/before-cancel.png" && -f "$SESS/after-cancel.png" ]]; then
    local ae2
    ae2=$(compare -metric AE "$SESS/before-cancel.png" "$SESS/after-cancel.png" null: 2>&1 || true)
    echo "  cancel overlay AE=$ae2"
    # The Import button's hover is a few thousand pixels. The pack overlay is most of the window.
    if [[ "${ae2%% *}" -lt 40000 ]]; then same=1; fi
  fi
  check "cancel leaves the overlay hidden" "$same"
  quit_app term >/dev/null
  local hash_after
  hash_after=$(python3 -c 'import hashlib,sys; print(hashlib.sha256(open(sys.argv[1],"rb").read()).hexdigest())' "$DATA/content/volum-content.json")
  check_eq "cancel leaves the library unchanged" "$hash_before" "$hash_after"
  LAUNCH_ENV=()
  end_session
}

# BUILD: the CUSTOM page of the star map, then its Add amp tile.
open_builder() {
  click_at 111 64 0.5
  click_at 54 118 0.8
}

scenario_dialog_import() {
  LEG=dialog-import
  echo ""
  echo "[dialog-import] fake kdialog (no zenity) returns two IRs"
  begin_session dialog-import || { check "session started" 0; return; }
  prepare_build
  local a="$SESS/one.wav" b="$SESS/two.wav"
  make_wav "$a" 11
  make_wav "$b" 12
  dialog_env kdialog "$a"$'\n'"$b" 0
  launch
  local id
  id=$(wait_gfx || true)
  check "import launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  log_mark
  click_at 545 393 0.6
  click_at 545 415 0.7
  click_at 450 175 0.4
  local i n=0
  for i in $(seq 40); do
    n=$(json_py "$DATA/content/volum-content.json" <<'PY'
import json,sys,os
p=sys.argv[1]
if not os.path.exists(p):
    print(0); raise SystemExit
print(len(json.load(open(p)).get("irLibrary") or []))
PY
)
    [[ "$n" == 2 ]] && break
    sleep 0.1
  done
  check_eq "both paths are imported" 2 "$n"
  local tool=0
  if grep -a -q "TOOL kdialog" "$SESS/tools.log"; then tool=1; fi
  local zen=0
  if grep -a -q "TOOL zenity" "$SESS/tools.log"; then zen=1; fi
  check "kdialog ran" "$tool"
  check "zenity was not on PATH" "$([[ $zen == 0 ]] && echo 1 || echo 0)"
  quit_app term >/dev/null
  LAUNCH_ENV=()

  dialog_env kdialog "$a"$'\n'"$b" 1
  local before
  before=$(json_py "$DATA/content/volum-content.json" <<'PY'
import json,sys
print(len(json.load(open(sys.argv[1])).get("irLibrary") or []))
PY
)
  launch
  id=$(wait_gfx || true)
  check "cancel launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  click_at 545 393 0.6
  click_at 545 415 0.7
  click_at 450 175 0.4
  sleep 1.5
  quit_app term >/dev/null
  local after
  after=$(json_py "$DATA/content/volum-content.json" <<'PY'
import json,sys
print(len(json.load(open(sys.argv[1])).get("irLibrary") or []))
PY
)
  check_eq "cancel imports nothing" "$before" "$after"
  LAUNCH_ENV=()
  end_session
}

scenario_dialog_builder() {
  LEG=dialog-builder
  echo ""
  echo "[dialog-builder] fake zenity returns one .nam; the draft lists it"
  begin_session dialog-builder || { check "session started" 0; return; }
  prepare_build
  local nam="$SESS/V30-E2E-1.nam"
  make_nam "$nam" 7
  dialog_env zenity "$nam" 0
  launch
  local id
  id=$(wait_gfx || true)
  check "builder launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  open_builder
  shot "$SESS/builder-empty.png"
  log_mark
  click_at 277 162 0.3
  local i listed=0
  for i in $(seq 30); do
    if [[ -f "$SESS/tools.log" ]] && grep -a -q "TOOL zenity" "$SESS/tools.log"; then listed=1; break; fi
    sleep 0.1
  done
  sleep 0.6
  shot "$SESS/builder-added.png"
  local ae=0 differ=0
  if [[ -f "$SESS/builder-empty.png" && -f "$SESS/builder-added.png" ]]; then
    convert "$SESS/builder-empty.png" -crop 400x40+70+180 "$SESS/row-empty.png" 2>/dev/null || true
    convert "$SESS/builder-added.png" -crop 400x40+70+180 "$SESS/row-added.png" 2>/dev/null || true
    if [[ -f "$SESS/row-empty.png" && -f "$SESS/row-added.png" ]]; then
      ae=$(compare -metric AE "$SESS/row-empty.png" "$SESS/row-added.png" null: 2>&1 || true)
      echo "  draft row AE=$ae"
      if [[ "${ae%% *}" -gt 150 ]]; then differ=1; fi
    fi
  fi
  local ocr=""
  if [[ -f "$SESS/row-added.png" ]]; then
    # Josefin on a dark row is too thin for tesseract until it is scaled, flattened and inverted.
    convert "$SESS/row-added.png" -resize 800% -colorspace Gray -negate -threshold 50% "$SESS/row-added-big.png" 2>/dev/null || true
    ocr=$(tesseract "$SESS/row-added-big.png" stdout --psm 7 2>/dev/null || true)
    printf '%s\n' "$ocr" >"$SESS/row.txt"
  fi
  local saw=0
  if printf '%s\n' "$ocr" | grep -a -E -q "E2E|V30"; then saw=1; fi
  # tools.log only proves the fake ran. A completion that returns before it
  # applies the path still logs TOOL zenity. The draft has to name that .nam.
  if [[ "$saw" != 1 ]]; then listed=0; fi
  check "zenity returned the .nam" "$listed" "draft=$(printf '%s' "$ocr" | tr '\n' ' ')"
  check "the draft row changed" "$differ"
  check "the draft lists V30-E2E-1.nam" "$saw" "$ocr"
  quit_app term >/dev/null
  LAUNCH_ENV=()

  dialog_env zenity "$nam" 1
  launch
  id=$(wait_gfx || true)
  check "cancel launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  open_builder
  shot "$SESS/builder-cancel-before.png"
  click_at 277 162 0.3
  sleep 1.2
  shot "$SESS/builder-cancel-after.png"
  local ae2 quiet=0
  if [[ -f "$SESS/builder-cancel-before.png" && -f "$SESS/builder-cancel-after.png" ]]; then
    convert "$SESS/builder-cancel-before.png" -crop 400x40+70+180 "$SESS/row-c1.png" 2>/dev/null || true
    convert "$SESS/builder-cancel-after.png" -crop 400x40+70+180 "$SESS/row-c2.png" 2>/dev/null || true
    if [[ -f "$SESS/row-c1.png" && -f "$SESS/row-c2.png" ]]; then
      ae2=$(compare -metric AE "$SESS/row-c1.png" "$SESS/row-c2.png" null: 2>&1 || true)
      echo "  cancel draft AE=$ae2"
      if [[ "${ae2%% *}" -lt 80 ]]; then quiet=1; fi
    fi
  fi
  check "cancel leaves the draft unchanged" "$quiet"
  quit_app term >/dev/null
  local has=0
  if [[ -f "$DATA/content/volum-content.json" ]] && grep -a -q "V30-E2E-1" "$DATA/content/volum-content.json"; then has=1; fi
  check "cancel did not save the .nam into the library" "$([[ $has == 0 ]] && echo 1 || echo 0)"
  LAUNCH_ENV=()
  end_session
}

scenario_custom_art() {
  LEG=custom-art
  echo ""
  echo "[custom-art] Custom art picker (13 faces) + reserved Maple pair PLAY motion, rest return, dark ground"
  begin_session custom-art || { check "session started" 0; return; }
  prepare_build

  # 1) Picker: save two custom amps from the 13-face scrollable gallery:
  #    art 1 (Spiral Crown, Right from 0) and art 12 (Pyrite, Left wrap from 0 scrolling to bottom).
  local nam1="$SESS/V30-HarmonicA-1.nam"
  local nam2="$SESS/V30-FractalB-1.nam"
  cp "$ROOT/rigs/Sebago Texas Flood/G12-Sbgo-1.nam" "$nam1"
  cp "$ROOT/rigs/THC Sunset/G12-THC-1.nam" "$nam2"

  dialog_env zenity "$nam1" 0
  launch
  local id
  id=$(wait_gfx || true)
  check "builder launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  open_builder
  click_at 200 121 0.6
  xdotool type --delay 20 "Spiral Amp"
  sleep 0.2
  xdotool key Return
  sleep 0.4
  click_at 277 162 0.8
  xdotool key Right
  sleep 0.4
  shot "$SESS/picker-spiral.png"
  click_at 656 526 1.0
  shot "$SESS/after-save-spiral.png"
  quit_app term >/dev/null
  LAUNCH_ENV=()

  dialog_env zenity "$nam2" 0
  launch
  id=$(wait_gfx || true)
  check "second builder launch opened" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  open_builder
  click_at 200 121 0.6
  xdotool type --delay 20 "Pyrite Amp"
  sleep 0.2
  xdotool key Return
  sleep 0.4
  click_at 277 162 0.8
  # Left arrow from default art 0 (Nodal Rose) wraps to art 12 (Pyrite) and scrolls it into view.
  xdotool key Left
  sleep 0.4
  shot "$SESS/picker-pyrite.png"
  click_at 656 526 1.0
  shot "$SESS/after-save-pyrite.png"
  quit_app term >/dev/null
  LAUNCH_ENV=()

  local saved_arts=""
  if [[ -f "$DATA/content/volum-content.json" ]]; then
    saved_arts=$(python3 - "$DATA/content/volum-content.json" <<'PY'
import json, sys
doc = json.load(open(sys.argv[1]))
arts = sorted(int(a.get("art", -1)) for a in doc.get("customAmps", []))
print(",".join(str(x) for x in arts))
PY
)
  fi
  check "picker saved Spiral Crown (1) and Pyrite (12)" "$([[ "$saved_arts" == "1,12" ]] && echo 1 || echo 0)" "saved_arts=$saved_arts"

  # 2) Non-debug PLAY check: the saved custom amp (Pyrite Amp, art 12) renders directly in PLAY without debug env.
  json_py "$DATA/volum-settings.json" <<'PY'
import json, sys
p = sys.argv[1]
j = json.load(open(p))
j["volumUiMode"] = "play"
j["buildTipSeen"] = True
json.dump(j, open(p, "w"))
PY
  launch
  id=$(wait_gfx || true)
  if [[ -n "$id" ]]; then
    sleep 1.6
    shot "$SESS/saved-play.png"
  fi
  quit_app term >/dev/null

  # 3) PLAY pixel proofs for custom faces (c0 Nodal Rose, c2 Harmonic Bridge, c12 Pyrite)
  #    and the reserved Maple pair (r0 Apollonian Orbit, r1 Penrose Prism).
  capture_art_spec() {
    local spec="$1" outpng="$2"
    LAUNCH_ENV=("VOLUM_ART_ANIM_DEBUG=$spec")
    launch
    local gid
    gid=$(wait_gfx || true)
    if [[ -n "$gid" ]]; then
      sleep 1.4
      shot "$outpng"
    fi
    quit_app term >/dev/null
    LAUNCH_ENV=()
  }

  capture_art_spec "c0:off" "$SESS/c0-off.png"
  capture_art_spec "c0:0:7.3" "$SESS/c0-rest.png"
  capture_art_spec "c0:0.9:2.4:0.0" "$SESS/c0-live-a.png"
  capture_art_spec "c0:0.9:5.2:0.0" "$SESS/c0-live-b.png"

  capture_art_spec "c2:off" "$SESS/c2-off.png"
  capture_art_spec "c2:0:7.3" "$SESS/c2-rest.png"
  capture_art_spec "c2:0.9:2.4:0.0" "$SESS/c2-live-a.png"
  capture_art_spec "c2:0.9:5.2:0.0" "$SESS/c2-live-b.png"

  capture_art_spec "c12:off" "$SESS/c12-off.png"
  capture_art_spec "c12:0:7.3" "$SESS/c12-rest.png"
  capture_art_spec "c12:0.9:2.4:0.0" "$SESS/c12-live-a.png"
  capture_art_spec "c12:0.9:5.2:0.0" "$SESS/c12-live-b.png"

  capture_art_spec "r0:off" "$SESS/r0-off.png"
  capture_art_spec "r0:0:7.3" "$SESS/r0-rest.png"
  capture_art_spec "r0:0.01:7.3" "$SESS/r0-quiet.png"
  capture_art_spec "r0:0.85:2.4:0.9" "$SESS/r0-live-pick.png"
  capture_art_spec "r0:0.85:2.4:0.0" "$SESS/r0-live-a.png"
  capture_art_spec "r0:0.85:5.2:0.0" "$SESS/r0-live-b.png"

  capture_art_spec "r1:off" "$SESS/r1-off.png"
  capture_art_spec "r1:0:7.3" "$SESS/r1-rest.png"
  capture_art_spec "r1:0.01:7.3" "$SESS/r1-quiet.png"
  capture_art_spec "r1:1.0:2.4:1.0" "$SESS/r1-live-pick.png"
  capture_art_spec "r1:1.0:2.4:0.0" "$SESS/r1-live-a.png"
  capture_art_spec "r1:1.0:5.2:0.0" "$SESS/r1-live-b.png"

  local metrics
  metrics=$(python3 - "$SESS" <<'PY'
import os, subprocess, sys

sess = sys.argv[1]
W, H = 660, 310
CROP = f"{W}x{H}+28+72"
CX, CY = W // 2, H // 2

def load_rgb(name):
    p = os.path.join(sess, name)
    if not os.path.isfile(p):
        return None
    raw = subprocess.check_output(["convert", p, "-crop", CROP, "+repage", "-depth", "8", "rgb:-"])
    if len(raw) != W * H * 3:
        return None
    return raw

def diff_stats(a, b, max_r=None):
    if a is None or b is None:
        return (999, 999.0, 0)
    max_d = 0
    sum_d = 0
    changed_px = 0
    count_px = 0
    r2_lim = (max_r * max_r) if max_r is not None else None
    for y in range(H):
        dy2 = (y - CY) * (y - CY)
        row_off = y * W * 3
        for x in range(W):
            if r2_lim is not None and (x - CX) * (x - CX) + dy2 > r2_lim:
                continue
            i = row_off + x * 3
            dr = abs(a[i] - b[i])
            dg = abs(a[i+1] - b[i+1])
            db = abs(a[i+2] - b[i+2])
            d = dr if dr >= dg and dr >= db else (dg if dg >= db else db)
            if d > max_d:
                max_d = d
            sum_d += dr + dg + db
            if d > 8:
                changed_px += 1
            count_px += 1
    mean_d = sum_d / float(max(1, count_px * 3))
    return (max_d, mean_d, changed_px)

def region_stats(buf, max_r=None):
    if buf is None:
        return (255, 0.0, 100.0, 0.0)
    lumas = []
    dark = 0
    white = 0
    bright_r = 0
    bright_b = 0
    bright_n = 0
    r2_lim = (max_r * max_r) if max_r is not None else None
    for y in range(H):
        dy2 = (y - CY) * (y - CY)
        row_off = y * W * 3
        for x in range(W):
            if r2_lim is not None and (x - CX) * (x - CX) + dy2 > r2_lim:
                continue
            i = row_off + x * 3
            r, g, b = buf[i], buf[i+1], buf[i+2]
            luma = (77 * r + 150 * g + 29 * b) >> 8
            lumas.append(luma)
            if luma < 55:
                dark += 1
            if r > 235 and g > 235 and b > 235:
                white += 1
            if luma > 90:
                bright_r += r
                bright_b += b
                bright_n += 1
    lumas.sort()
    n = max(1, len(lumas))
    med = lumas[n // 2]
    warm_delta = ((bright_r - bright_b) / float(bright_n)) if bright_n > 0 else 0.0
    return (med, 100.0 * dark / n, 100.0 * white / n, warm_delta)

imgs = {k: load_rgb(f"{k}.png") for k in [
    "saved-play",
    "c0-off", "c0-rest", "c0-live-a", "c0-live-b",
    "c2-off", "c2-rest", "c2-live-a", "c2-live-b",
    "c12-off", "c12-rest", "c12-live-a", "c12-live-b",
    "r0-off", "r0-rest", "r0-quiet", "r0-live-pick", "r0-live-a", "r0-live-b",
    "r1-off", "r1-rest", "r1-quiet", "r1-live-pick", "r1-live-a", "r1-live-b",
]}

# Saved custom amp (Pyrite Amp, art 12) without debug env matches c12 static face closely.
_, saved_play_diff, _ = diff_stats(imgs["saved-play"], imgs["c12-off"], max_r=136)

c0_rest_max, _, _ = diff_stats(imgs["c0-off"], imgs["c0-rest"])
_, _, c0_move_px = diff_stats(imgs["c0-live-a"], imgs["c0-live-b"])
c2_rest_max, _, _ = diff_stats(imgs["c2-off"], imgs["c2-rest"])
_, _, c2_move_px = diff_stats(imgs["c2-live-a"], imgs["c2-live-b"])
c12_rest_max, _, _ = diff_stats(imgs["c12-off"], imgs["c12-rest"])
_, _, c12_move_px = diff_stats(imgs["c12-live-a"], imgs["c12-live-b"])

r0_rest_max, _, _ = diff_stats(imgs["r0-off"], imgs["r0-rest"])
r0_quiet_max, r0_quiet_mean, r0_quiet_px = diff_stats(imgs["r0-off"], imgs["r0-quiet"])
_, _, r0_move_px = diff_stats(imgs["r0-off"], imgs["r0-live-pick"])
_, _, r0_glide_px = diff_stats(imgs["r0-live-a"], imgs["r0-live-b"])
_, _, _, r0_warm = region_stats(imgs["r0-live-pick"], max_r=136)

r1_rest_max, _, _ = diff_stats(imgs["r1-off"], imgs["r1-rest"])
r1_qcore_max, r1_qcore_mean, r1_qcore_px = diff_stats(imgs["r1-off"], imgs["r1-quiet"], max_r=34)
_, _, r1_move_px = diff_stats(imgs["r1-off"], imgs["r1-live-pick"])
_, _, r1_evolve_px = diff_stats(imgs["r1-live-a"], imgs["r1-live-b"])
r1_crys_med, r1_crys_dark, r1_crys_white, _ = region_stats(imgs["r1-live-pick"], max_r=136)
r1_core_med, r1_core_dark, r1_core_white, _ = region_stats(imgs["r1-live-pick"], max_r=34)

print(f"saved_play_diff={saved_play_diff:.3f}")
print(f"c0_rest_max={c0_rest_max}")
print(f"c0_move_px={c0_move_px}")
print(f"c2_rest_max={c2_rest_max}")
print(f"c2_move_px={c2_move_px}")
print(f"c12_rest_max={c12_rest_max}")
print(f"c12_move_px={c12_move_px}")
print(f"r0_rest_max={r0_rest_max}")
print(f"r0_quiet_max={r0_quiet_max}")
print(f"r0_quiet_mean={r0_quiet_mean:.3f}")
print(f"r0_quiet_px={r0_quiet_px}")
print(f"r0_move_px={r0_move_px}")
print(f"r0_glide_px={r0_glide_px}")
print(f"r0_warm={r0_warm:.1f}")
print(f"r1_rest_max={r1_rest_max}")
print(f"r1_qcore_max={r1_qcore_max}")
print(f"r1_qcore_mean={r1_qcore_mean:.3f}")
print(f"r1_qcore_px={r1_qcore_px}")
print(f"r1_move_px={r1_move_px}")
print(f"r1_evolve_px={r1_evolve_px}")
print(f"r1_crys_med={r1_crys_med}")
print(f"r1_crys_dark={r1_crys_dark:.1f}")
print(f"r1_crys_white={r1_crys_white:.2f}")
print(f"r1_core_med={r1_core_med}")
print(f"r1_core_dark={r1_core_dark:.1f}")
print(f"r1_core_white={r1_core_white:.2f}")
PY
)
  echo "$metrics" | sed 's/^/  /'
  local saved_play_diff
  local c0_rest_max c0_move_px c2_rest_max c2_move_px c12_rest_max c12_move_px
  local r0_rest_max r0_quiet_max r0_quiet_mean r0_quiet_px r0_move_px r0_glide_px r0_warm
  local r1_rest_max r1_qcore_max r1_qcore_mean r1_qcore_px r1_move_px r1_evolve_px
  local r1_crys_med r1_crys_dark r1_crys_white r1_core_med r1_core_dark r1_core_white
  eval "$metrics"

  check "Saved custom amp (Pyrite) renders in PLAY without debug override" "$(awk -v d="${saved_play_diff:-999}" 'BEGIN{print (d < 2.0) ? 1 : 0}')" "mean_diff=${saved_play_diff:-?}"
  check "Nodal Rose returns to exact rest pose and evolves across equal-energy clock" "$([[ "${c0_rest_max:-999}" -le 2 && "${c0_move_px:-0}" -gt 1200 ]] && echo 1 || echo 0)" "rest_max=${c0_rest_max:-?} clock_move_px=${c0_move_px:-?}"
  check "Harmonic Bridge returns to exact rest pose and evolves across equal-energy clock" "$([[ "${c2_rest_max:-999}" -le 2 && "${c2_move_px:-0}" -gt 1200 ]] && echo 1 || echo 0)" "rest_max=${c2_rest_max:-?} clock_move_px=${c2_move_px:-?}"
  check "Pyrite returns to exact rest pose and evolves across equal-energy clock" "$([[ "${c12_rest_max:-999}" -le 2 && "${c12_move_px:-0}" -gt 1200 ]] && echo 1 || echo 0)" "rest_max=${c12_rest_max:-?} clock_move_px=${c12_move_px:-?}"

  check "Reserved Apollonian Orbit returns to exact rest pose at non-zero clock" "$([[ "${r0_rest_max:-999}" -le 2 ]] && echo 1 || echo 0)" "max_diff=${r0_rest_max:-?}"
  check "Reserved Apollonian Orbit stays continuous near silence" "$(awk -v m="${r0_quiet_mean:-999}" 'BEGIN{print (m < 1.5) ? 1 : 0}')" "mean_diff=${r0_quiet_mean:-?} max=${r0_quiet_max:-?} px=${r0_quiet_px:-?}"
  check "Reserved Apollonian Orbit moves visibly in PLAY on sound + pick" "$([[ "${r0_move_px:-0}" -gt 1200 ]] && echo 1 || echo 0)" "changed_px=${r0_move_px:-?}"
  check "Reserved Apollonian Orbit chambers glide across equal-pick clock" "$([[ "${r0_glide_px:-0}" -gt 1200 ]] && echo 1 || echo 0)" "changed_px=${r0_glide_px:-?}"
  check "Reserved Apollonian Orbit holds warm gold-and-brass palette" "$(awk -v w="${r0_warm:-0}" 'BEGIN{print (w > 25.0) ? 1 : 0}')" "R-B=${r0_warm:-?}"

  check "Reserved Penrose Prism returns to exact rest pose at non-zero clock" "$([[ "${r1_rest_max:-999}" -le 2 ]] && echo 1 || echo 0)" "max_diff=${r1_rest_max:-?}"
  check "Reserved Penrose Prism core stays continuous near silence (no boundary jump)" "$([[ "${r1_qcore_max:-999}" -le 6 && "${r1_qcore_px:-999}" -lt 10 ]] && echo 1 || echo 0)" "core_max=${r1_qcore_max:-?} core_px=${r1_qcore_px:-?} core_mean=${r1_qcore_mean:-?}"
  check "Reserved Penrose Prism animates visibly in PLAY on loud note + pick" "$([[ "${r1_move_px:-0}" -gt 1200 ]] && echo 1 || echo 0)" "changed_px=${r1_move_px:-?}"
  check "Reserved Penrose Prism shimmer and Ammann trains evolve across equal-pick clock" "$([[ "${r1_evolve_px:-0}" -gt 1200 ]] && echo 1 || echo 0)" "changed_px=${r1_evolve_px:-?}"
  check "Reserved Penrose Prism crystal and core keep dark ground at loud peak (no white blob)" "$(awk -v cm="${r1_crys_med:-255}" -v cd="${r1_crys_dark:-0}" -v cw="${r1_crys_white:-100}" -v km="${r1_core_med:-255}" -v kd="${r1_core_dark:-0}" -v kw="${r1_core_white:-100}" 'BEGIN{print (cm < 60 && cd > 48.0 && cw < 1.0 && km < 110 && kd > 25.0 && kw < 1.0) ? 1 : 0}')" "crystal(med=${r1_crys_med:-?} dark=${r1_crys_dark:-?}% white=${r1_crys_white:-?}%) core(med=${r1_core_med:-?} dark=${r1_core_dark:-?}% white=${r1_core_white:-?}%)"

  end_session
}

scenario_mastervolume() {
  LEG=mastervolume
  echo ""
  echo "[mastervolume] Master Volume fader & MUTE in PLAY and BUILD (real-note stereo audio, persistence, clean quit)"
  begin_session mastervolume || { check "session started" 0; return; }

  local mon_cmd="$SESS/mon.cmd" mon_out="$SESS/mon.out" mon_err="$SESS/mon.err"
  local mon_line_no=0

  stop_monitor() {
    if [[ "$MON_FD_OPEN" == 1 ]]; then
      if [[ -n "$MON_PID" ]] && kill -0 "$MON_PID" 2>/dev/null; then
        printf 'quit\n' >&6 2>/dev/null || true
      fi
      exec 6>&-
      MON_FD_OPEN=0
    fi
    if [[ -n "$MON_PID" ]]; then
      local i
      for i in $(seq 30); do
        kill -0 "$MON_PID" 2>/dev/null || break
        sleep 0.1
      done
      kill -9 "$MON_PID" 2>/dev/null || true
      wait "$MON_PID" 2>/dev/null || true
      MON_PID=""
    fi
  }

  start_monitor() {
    stop_monitor
    rm -f "$mon_cmd" "$mon_out" "$mon_err"
    mkfifo "$mon_cmd"
    mon_line_no=0
    "$OUT/volum-jack-probe" monitor VoLum <"$mon_cmd" >"$mon_out" 2>"$mon_err" &
    MON_PID=$!
    exec 6>"$mon_cmd"
    MON_FD_OPEN=1
    local i ready=0
    for i in $(seq 80); do
      if [[ -f "$mon_out" ]] && grep -q '^READY ' "$mon_out"; then
        ready=1
        mon_line_no=$(wc -l <"$mon_out")
        break
      fi
      kill -0 "$MON_PID" 2>/dev/null || break
      sleep 0.1
    done
    if [[ $ready != 1 ]]; then
      stop_monitor
      return 1
    fi
    return 0
  }

  # sample_audio <ms> -> sets S_OK, S_FR, S_TGT, S_L, S_R, S_PKL, S_PKR, S_NZL, S_NZR, S_NF
  # Aborts the monitor on timeout/EOF so stale lines cannot contaminate later checks.
  sample_audio() {
    local ms="${1:-400}"
    S_OK=0; S_FR=0; S_TGT=1; S_L=""; S_R=""; S_PKL=""; S_PKR=""; S_NZL=""; S_NZR=""; S_NF=""
    if [[ "$MON_FD_OPEN" != 1 || -z "$MON_PID" ]] || ! kill -0 "$MON_PID" 2>/dev/null; then
      return 1
    fi
    if ! printf 'sample %s\n' "$ms" >&6 2>/dev/null; then
      stop_monitor
      return 1
    fi
    local i line=""
    # Wait up to 12 s (aligned past the probe's 10 s internal timeout).
    for i in $(seq 240); do
      local cur
      cur=$(wc -l <"$mon_out" 2>/dev/null || echo 0)
      if [[ "$cur" -gt "$mon_line_no" ]]; then
        mon_line_no=$cur
        line=$(sed -n "${cur}p" "$mon_out")
        break
      fi
      if ! kill -0 "$MON_PID" 2>/dev/null; then
        break
      fi
      sleep 0.05
    done
    if [[ "$line" == SAMPLE* ]]; then
      S_FR=$(printf '%s\n' "$line" | sed -n 's/.*frames=\([^ ]*\).*/\1/p')
      S_TGT=$(printf '%s\n' "$line" | sed -n 's/.*target=\([^ ]*\).*/\1/p')
      S_L=$(printf '%s\n' "$line" | sed -n 's/.*rms_l_dbfs=\([^ ]*\).*/\1/p')
      S_R=$(printf '%s\n' "$line" | sed -n 's/.*rms_r_dbfs=\([^ ]*\).*/\1/p')
      S_PKL=$(printf '%s\n' "$line" | sed -n 's/.*peak_l=\([^ ]*\).*/\1/p')
      S_PKR=$(printf '%s\n' "$line" | sed -n 's/.*peak_r=\([^ ]*\).*/\1/p')
      S_NZL=$(printf '%s\n' "$line" | sed -n 's/.*nonzero_l=\([^ ]*\).*/\1/p')
      S_NZR=$(printf '%s\n' "$line" | sed -n 's/.*nonzero_r=\([^ ]*\).*/\1/p')
      S_NF=$(printf '%s\n' "$line" | sed -n 's/.*nonfinite=\([^ ]*\).*/\1/p')
      S_OK=$(LC_ALL=C awk -v fr="$S_FR" -v tgt="$S_TGT" -v l="$S_L" -v r="$S_R" \
        -v nzl="$S_NZL" -v nzr="$S_NZR" -v nf="$S_NF" 'BEGIN {
          num = "^-?[0-9]+(\\.[0-9]+)?$"
          intg = "^[0-9]+$"
          ok = (fr ~ intg && tgt ~ intg && nzl ~ intg && nzr ~ intg && nf ~ intg &&
                l ~ num && r ~ num && (tgt+0) > 0 && (fr+0) >= (tgt+0))
          print ok ? 1 : 0
        }')
      [[ "$S_OK" == 1 ]] && return 0
    fi
    stop_monitor
    return 1
  }

  # --- Launch 1: PLAY + BUILD live stereo audio checks ---
  launch
  local id
  id=$(wait_gfx || true)
  check "launch 1 opened a window" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  local ports_ok=0
  if "$OUT/volum-jack-probe" wait-ports VoLum 20 >/dev/null 2>&1; then ports_ok=1; fi
  check "launch 1 opened JACK ports" "$ports_ok"
  sleep 2.5

  local mon_ok=0
  if start_monitor; then mon_ok=1; fi
  check "stereo JACK monitor attached" "$mon_ok" "$(cat "$mon_err" 2>/dev/null | tr '\n' ' ')"
  if [[ "$mon_ok" != 1 ]]; then
    stop_monitor
    quit_app term >/dev/null
    end_session
    return
  fi
  sleep 0.6

  # PLAY 0.0 dB unity (800 ms averages stereo Chorus/Reverb LFO modulation on Factory Sound 0)
  sample_audio 800 || true
  local u_ok="$S_OK" u_l="$S_L" u_r="$S_R"
  echo "  PLAY unity: ok=${u_ok} frames=${S_FR}/${S_TGT} L=${u_l} dBFS R=${u_r} dBFS peak=(${S_PKL},${S_PKR}) nz=(${S_NZL},${S_NZR}) nf=${S_NF}"
  check "PLAY unity outputs audible finite stereo note" \
    "$(LC_ALL=C awk -v ok="$u_ok" -v l="$u_l" -v r="$u_r" -v nf="$S_NF" 'BEGIN{print (ok==1 && nf==0 && l+0>-40 && r+0>-40) ? 1 : 0}')" \
    "ok=${u_ok} L=${u_l} R=${u_r} nf=${S_NF}"

  # PLAY drag down (841,510 -> 841,538 ~ -24 dB)
  drag_at 841 510 841 538 8 || check "PLAY drag down input delivered" 0
  sample_audio 800 || true
  local p_att_ok="$S_OK" p_att_l="$S_L" p_att_r="$S_R"
  echo "  PLAY dragged down: ok=${p_att_ok} L=${p_att_l} dBFS R=${p_att_r} dBFS"
  check "PLAY fader drag lowers both stereo channels by >= 10 dB" \
    "$(LC_ALL=C awk -v ok="$p_att_ok" -v uok="$u_ok" -v l="$p_att_l" -v r="$p_att_r" -v ul="$u_l" -v ur="$u_r" -v nf="$S_NF" 'BEGIN{print (ok==1 && uok==1 && nf==0 && l+0<=ul-10 && r+0<=ur-10 && l+0>-80 && r+0>-80) ? 1 : 0}')" \
    "unity=(${u_l},${u_r}) dragged=(${p_att_l},${p_att_r})"

  # PLAY MUTE (850, 580)
  click_at 850 580 0.5 || check "PLAY mute click delivered" 0
  sample_audio 400 || true
  echo "  PLAY muted: ok=${S_OK} frames=${S_FR}/${S_TGT} nz=(${S_NZL},${S_NZR}) peak=(${S_PKL},${S_PKR})"
  check "PLAY MUTE produces exact digital silence on both channels" \
    "$(LC_ALL=C awk -v ok="$S_OK" -v nzl="$S_NZL" -v nzr="$S_NZR" -v nf="$S_NF" 'BEGIN{print (ok==1 && nf==0 && nzl==0 && nzr==0) ? 1 : 0}')" \
    "ok=${S_OK} nz=(${S_NZL},${S_NZR}) peak=(${S_PKL},${S_PKR}) nf=${S_NF}"

  # PLAY unmute
  click_at 850 580 0.5 || check "PLAY unmute click delivered" 0
  sample_audio 800 || true
  echo "  PLAY unmuted: ok=${S_OK} L=${S_L} dBFS R=${S_R} dBFS"
  check "PLAY unmute returns to attenuated level" \
    "$(LC_ALL=C awk -v ok="$S_OK" -v aok="$p_att_ok" -v l="$S_L" -v r="$S_R" -v al="$p_att_l" -v ar="$p_att_r" -v nf="$S_NF" 'BEGIN{dl=l-al; if(dl<0)dl=-dl; dr=r-ar; if(dr<0)dr=-dr; print (ok==1 && aok==1 && nf==0 && dl<=3.5 && dr<=3.5) ? 1 : 0}')" \
    "expected=(${p_att_l},${p_att_r}) got=(${S_L},${S_R})"

  # PLAY double-click snap to 0.0 dB unity
  dblclick_at 841 538 0.5 || check "PLAY double-click delivered" 0
  sample_audio 800 || true
  echo "  PLAY snapped unity: ok=${S_OK} L=${S_L} dBFS R=${S_R} dBFS"
  check "PLAY double-click snaps audio back to unity" \
    "$(LC_ALL=C awk -v ok="$S_OK" -v uok="$u_ok" -v l="$S_L" -v r="$S_R" -v ul="$u_l" -v ur="$u_r" -v nf="$S_NF" 'BEGIN{dl=l-ul; if(dl<0)dl=-dl; dr=r-ur; if(dr<0)dr=-dr; print (ok==1 && uok==1 && nf==0 && dl<=3.5 && dr<=3.5) ? 1 : 0}')" \
    "unity=(${u_l},${u_r}) snapped=(${S_L},${S_R})"

  # Switch to BUILD (ModeToggle 743, 23)
  click_at 743 23 0.6 || check "switch to BUILD click delivered" 0
  sample_audio 800 || true
  echo "  BUILD unity: ok=${S_OK} L=${S_L} dBFS R=${S_R} dBFS"
  check "BUILD unity matches PLAY unity" \
    "$(LC_ALL=C awk -v ok="$S_OK" -v uok="$u_ok" -v l="$S_L" -v r="$S_R" -v ul="$u_l" -v ur="$u_r" -v nf="$S_NF" 'BEGIN{dl=l-ul; if(dl<0)dl=-dl; dr=r-ur; if(dr<0)dr=-dr; print (ok==1 && uok==1 && nf==0 && dl<=3.5 && dr<=3.5) ? 1 : 0}')" \
    "unity=(${u_l},${u_r}) build=(${S_L},${S_R})"

  # BUILD drag to OFF (836,412 -> 836,536)
  drag_at 836 412 836 536 10 || check "BUILD drag to OFF delivered" 0
  sample_audio 400 || true
  echo "  BUILD OFF: ok=${S_OK} nz=(${S_NZL},${S_NZR}) peak=(${S_PKL},${S_PKR})"
  check "BUILD fader at OFF produces exact digital silence" \
    "$(LC_ALL=C awk -v ok="$S_OK" -v nzl="$S_NZL" -v nzr="$S_NZR" -v nf="$S_NF" 'BEGIN{print (ok==1 && nf==0 && nzl==0 && nzr==0) ? 1 : 0}')" \
    "ok=${S_OK} nz=(${S_NZL},${S_NZR}) peak=(${S_PKL},${S_PKR}) nf=${S_NF}"

  # BUILD drag to +6 dB boost (836,536 -> 836,372)
  # Factory Sound 0 has stereo Chorus/Reverb LFO panning (~1.5-2 dB L/R swing) and
  # +6 dB lightly engages SoftSafetyClip, so require >= 2.0 dB per channel and >= 3.5 dB stereo average.
  drag_at 836 536 836 372 10 || check "BUILD drag to boost delivered" 0
  sample_audio 800 || true
  echo "  BUILD boost: ok=${S_OK} L=${S_L} dBFS R=${S_R} dBFS"
  check "BUILD boost raises stereo audio above unity (>= 2 dB each, >= 3.5 dB avg)" \
    "$(LC_ALL=C awk -v ok="$S_OK" -v uok="$u_ok" -v l="$S_L" -v r="$S_R" -v ul="$u_l" -v ur="$u_r" -v nf="$S_NF" 'BEGIN{avg=(l+r)/2.0; uavg=(ul+ur)/2.0; print (ok==1 && uok==1 && nf==0 && l+0>=ul+2.0 && r+0>=ur+2.0 && avg>=uavg+3.5) ? 1 : 0}')" \
    "unity=(${u_l},${u_r}) boost=(${S_L},${S_R})"

  # BUILD drag to ~-12 dB (836,372 -> 836,466)
  drag_at 836 372 836 466 8 || check "BUILD drag to attenuated delivered" 0
  sample_audio 800 || true
  local b_att_ok="$S_OK" b_att_l="$S_L" b_att_r="$S_R"
  echo "  BUILD attenuated: ok=${b_att_ok} L=${b_att_l} dBFS R=${b_att_r} dBFS"
  check "BUILD attenuation lowers both stereo channels by >= 6 dB" \
    "$(LC_ALL=C awk -v ok="$b_att_ok" -v uok="$u_ok" -v l="$b_att_l" -v r="$b_att_r" -v ul="$u_l" -v ur="$u_r" -v nf="$S_NF" 'BEGIN{print (ok==1 && uok==1 && nf==0 && l+0<=ul-6.0 && r+0<=ur-6.0 && l+0>-75 && r+0>-75) ? 1 : 0}')" \
    "unity=(${u_l},${u_r}) att=(${b_att_l},${b_att_r})"

  # BUILD MUTE (848, 573), unmute, then mute again so masterMute=true persistence is proven across restart
  click_at 848 573 0.5 || check "BUILD mute click delivered" 0
  sample_audio 400 || true
  check "BUILD MUTE produces exact digital silence" \
    "$(LC_ALL=C awk -v ok="$S_OK" -v nzl="$S_NZL" -v nzr="$S_NZR" -v nf="$S_NF" 'BEGIN{print (ok==1 && nf==0 && nzl==0 && nzr==0) ? 1 : 0}')" \
    "ok=${S_OK} nz=(${S_NZL},${S_NZR}) nf=${S_NF}"

  click_at 848 573 0.5 || check "BUILD unmute click delivered" 0
  sample_audio 800 || true
  check "BUILD unmute restores attenuated level" \
    "$(LC_ALL=C awk -v ok="$S_OK" -v aok="$b_att_ok" -v l="$S_L" -v r="$S_R" -v al="$b_att_l" -v ar="$b_att_r" -v nf="$S_NF" 'BEGIN{dl=l-al; if(dl<0)dl=-dl; dr=r-ar; if(dr<0)dr=-dr; print (ok==1 && aok==1 && nf==0 && dl<=3.5 && dr<=3.5) ? 1 : 0}')" \
    "expected=(${b_att_l},${b_att_r}) got=(${S_L},${S_R})"

  click_at 848 573 0.5 || check "BUILD re-mute click delivered" 0

  stop_monitor
  local rc
  quit_app term; rc=$APP_RC
  check_eq "launch 1 closed cleanly (SIGTERM exit 0)" 0 "$rc"
  local audio_td=0 plugin_td=0
  if log_since | grep -a -q "audio teardown complete"; then audio_td=1; fi
  if log_since | grep -a -q "plugin teardown complete"; then plugin_td=1; fi
  check "launch 1 logged audio teardown complete" "$audio_td"
  check "launch 1 logged plugin teardown complete" "$plugin_td"

  local s1
  s1=$(json_py "$DATA/volum-settings.json" <<'PY'
import json, math, sys
j = json.load(open(sys.argv[1]))
mv = j.get("masterVolume")
print(mv if isinstance(mv, (int, float)) and not isinstance(mv, bool) and math.isfinite(mv) else "MISSING")
print("true" if j.get("masterMute") is True else "false" if j.get("masterMute") is False else "MISSING")
print(j.get("volumUiMode", ""))
print(j.get("volumActivePresetId", ""))
PY
)
  local mv1 mm1 ui1 pr1
  mv1=$(printf '%s\n' "$s1" | sed -n '1p')
  mm1=$(printf '%s\n' "$s1" | sed -n '2p')
  ui1=$(printf '%s\n' "$s1" | sed -n '3p')
  pr1=$(printf '%s\n' "$s1" | sed -n '4p')
  check "launch 1 persisted attenuated masterVolume (-25 < dB < -3)" \
    "$(LC_ALL=C awk -v v="$mv1" 'BEGIN{print (v ~ /^-?[0-9]+(\.[0-9]+)?$/ && v+0 < -3.0 && v+0 > -25.0) ? 1 : 0}')" "masterVolume=$mv1"
  check_eq "launch 1 persisted masterMute=true" true "$mm1"
  check_eq "launch 1 persisted BUILD view" build "$ui1"

  # --- Launch 2: muted restart persistence + audible unmute + PLAY Sound recall keeps muted state ---
  launch
  id=$(wait_gfx || true)
  check "launch 2 reopened a window" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  "$OUT/volum-jack-probe" wait-ports VoLum 20 >/dev/null 2>&1 || true
  sleep 2.5
  if start_monitor; then
    sleep 0.6
    sample_audio 400 || true
    echo "  relaunch muted audio: ok=${S_OK} nz=(${S_NZL},${S_NZR}) peak=(${S_PKL},${S_PKR})"
    check "relaunch starts muted with exact digital silence" \
      "$(LC_ALL=C awk -v ok="$S_OK" -v nzl="$S_NZL" -v nzr="$S_NZR" -v nf="$S_NF" 'BEGIN{print (ok==1 && nf==0 && nzl==0 && nzr==0) ? 1 : 0}')" \
      "ok=${S_OK} nz=(${S_NZL},${S_NZR}) nf=${S_NF}"

    # Unmute in BUILD to verify the saved attenuated fader audio level survived restart
    click_at 848 573 0.5 || check "relaunch BUILD unmute delivered" 0
    sample_audio 800 || true
    echo "  relaunch unmuted audio: ok=${S_OK} L=${S_L} dBFS R=${S_R} dBFS (saved att=${b_att_l},${b_att_r})"
    check "relaunch unmute returns to persisted attenuated audio level" \
      "$(LC_ALL=C awk -v ok="$S_OK" -v aok="$b_att_ok" -v l="$S_L" -v r="$S_R" -v al="$b_att_l" -v ar="$b_att_r" -v nf="$S_NF" 'BEGIN{dl=l-al; if(dl<0)dl=-dl; dr=r-ar; if(dr<0)dr=-dr; print (ok==1 && aok==1 && nf==0 && dl<=3.5 && dr<=3.5) ? 1 : 0}')" \
      "expected=(${b_att_l},${b_att_r}) got=(${S_L},${S_R})"

    # Re-mute, switch to PLAY, and recall Sound 1 (SLO Crunch): mute must stay active
    click_at 848 573 0.5 || check "relaunch BUILD re-mute delivered" 0
    click_at 743 23 0.6 || check "relaunch switch to PLAY delivered" 0
    click_at 803 175 0.8 || check "relaunch PLAY Sound 1 click delivered" 0
    sample_audio 400 || true
    check "PLAY Sound recall preserves muted silence" \
      "$(LC_ALL=C awk -v ok="$S_OK" -v nzl="$S_NZL" -v nzr="$S_NZR" -v nf="$S_NF" 'BEGIN{print (ok==1 && nf==0 && nzl==0 && nzr==0) ? 1 : 0}')" \
      "ok=${S_OK} nz=(${S_NZL},${S_NZR}) nf=${S_NF}"
    stop_monitor
  else
    check "launch 2 stereo JACK monitor attached" 0
  fi

  quit_app term; rc=$APP_RC
  check_eq "launch 2 closed cleanly (SIGTERM exit 0)" 0 "$rc"

  local s2
  s2=$(json_py "$DATA/volum-settings.json" <<'PY'
import json, math, sys
j = json.load(open(sys.argv[1]))
mv = j.get("masterVolume")
print(mv if isinstance(mv, (int, float)) and not isinstance(mv, bool) and math.isfinite(mv) else "MISSING")
print("true" if j.get("masterMute") is True else "false" if j.get("masterMute") is False else "MISSING")
print(j.get("volumActivePresetId", ""))
PY
)
  local mv2 mm2 pr2
  mv2=$(printf '%s\n' "$s2" | sed -n '1p')
  mm2=$(printf '%s\n' "$s2" | sed -n '2p')
  pr2=$(printf '%s\n' "$s2" | sed -n '3p')
  check "Sound recall changed active preset to SLO Crunch" \
    "$([[ "$pr2" == "factory:13:v2" && "$pr2" != "$pr1" ]] && echo 1 || echo 0)" "pr1=$pr1 pr2=$pr2"
  check "masterVolume survived restart and Sound recall" \
    "$(LC_ALL=C awk -v a="$mv1" -v b="$mv2" 'BEGIN{num="^-?[0-9]+(\\.[0-9]+)?$"; d=a-b; if(d<0)d=-d; print (a ~ num && b ~ num && d<0.05) ? 1 : 0}')" "mv1=$mv1 mv2=$mv2"
  check_eq "masterMute=true survived restart and Sound recall" true "$mm2"

  # --- Launch 3: PLAY unmute + double-click 0.0 dB snap persists across restart ---
  launch
  id=$(wait_gfx || true)
  check "launch 3 opened in PLAY" "$([[ -n "$id" ]] && echo 1 || echo 0)"
  sleep 2
  click_at 850 580 0.5 || check "launch 3 PLAY unmute delivered" 0
  dblclick_at 841 520 0.6 || check "launch 3 PLAY double-click delivered" 0
  quit_app term; rc=$APP_RC
  check_eq "launch 3 closed cleanly (SIGTERM exit 0)" 0 "$rc"
  local s3
  s3=$(json_py "$DATA/volum-settings.json" <<'PY'
import json, math, sys
j = json.load(open(sys.argv[1]))
mv = j.get("masterVolume")
print(mv if isinstance(mv, (int, float)) and not isinstance(mv, bool) and math.isfinite(mv) else "MISSING")
print("true" if j.get("masterMute") is True else "false" if j.get("masterMute") is False else "MISSING")
PY
)
  local mv3 mm3
  mv3=$(printf '%s\n' "$s3" | sed -n '1p')
  mm3=$(printf '%s\n' "$s3" | sed -n '2p')
  check "PLAY double-click snap persisted 0.0 dB" \
    "$(LC_ALL=C awk -v v="$mv3" 'BEGIN{d=v+0; if(d<0)d=-d; print (v ~ /^-?[0-9]+(\.[0-9]+)?$/ && d<0.05) ? 1 : 0}')" "masterVolume=$mv3"
  check_eq "PLAY unmute persisted masterMute=false" false "$mm3"

  end_session
}

echo "VoLum Linux standalone end-to-end scenarios"
echo "  app: $APP"
echo "  out: $OUT"
echo "  scenario: $SCENARIO"

want fresh && scenario_fresh
want presets && scenario_presets
want pack && scenario_pack
want import && scenario_import
want midi && scenario_midi
want preferences && scenario_preferences
want shutdown && scenario_shutdown
want dialog-export && scenario_dialog_export
want dialog-open && scenario_dialog_open
want dialog-import && scenario_dialog_import
want dialog-builder && scenario_dialog_builder
want custom-art && scenario_custom_art
want mastervolume && scenario_mastervolume

echo ""
if [[ -n "$SKIPS" ]]; then
  echo "SKIPS"
  printf '%s' "$SKIPS"
fi
if [[ "$FAILED" -eq 0 ]]; then
  echo "ALL PASS  $CHECKS checks"
  exit 0
fi
echo "FAILED  $FAILED of $CHECKS checks"
printf '%s' "$FAILURES"
exit 1
