#!/usr/bin/env bash
# End-to-end verification script for the VoLum Android Signal Flow app:
# 1. Host C++ VoLumDspEngine tests + parity reference render
# 2. Gradle unit tests (:core, :design, :ui-a) + NDK/APK/androidTest builds
# 3. Headless landscape emulator boot (volum_phone, 2400x1080)
# 4. Native engine parity null test (host vs Android emulator <= -90 dBFS RMS)
# 5. Real-engine E2E + leftovers + coverage/reachability/touch-target instrumented tests
# 6. Live visual walkthrough of PLAY + BUILD + MIDI-clear confirmation + Tuner with MP4 clip
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
ANDROID_DIR="$REPO/NeuralAmpModeler/projects/android"
ENGINE_DIR="$ANDROID_DIR/engine"

OUT_DIR="${OUT_DIR:-$HOME/volum-android/out/e2e}"
CLIP_OUT=""
SKIP_BUILD=0
SKIP_HARNESS=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    --out-dir) OUT_DIR="$2"; shift 2 ;;
    --record-clip) CLIP_OUT="$2"; shift 2 ;;
    --skip-build) SKIP_BUILD=1; shift ;;
    --skip-harness) SKIP_HARNESS=1; shift ;;
    *) echo "Unknown arg: $1" >&2; exit 2 ;;
  esac
done

mkdir -p "$OUT_DIR/logs"
if [[ -z "$CLIP_OUT" ]]; then
  CLIP_OUT="$OUT_DIR/signal-flow-e2e.mp4"
fi

if [[ -f "$HOME/volum-android/env.sh" ]]; then
  # shellcheck disable=SC1091
  source "$HOME/volum-android/env.sh"
fi

CMAKE_BIN="${CMAKE_BIN:-$(command -v cmake || echo "$ANDROID_HOME/cmake/3.22.1/bin/cmake")}"
HOST_BUILD="$OUT_DIR/host-build"

log() { printf '[e2e-android %s] %s\n' "$(date +%H:%M:%S)" "$*"; }

# 1. Host C++ VoLumDspEngine tests + parity reference render
log "Building & running host C++ VoLumDspEngine tests"
"$CMAKE_BIN" -S "$ENGINE_DIR" -B "$HOST_BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  >"$OUT_DIR/logs/host-cmake.log" 2>&1
"$CMAKE_BIN" --build "$HOST_BUILD" --target volum_engine_tests volum_engine_render -j "$(nproc)" \
  >"$OUT_DIR/logs/host-build.log" 2>&1
"$HOST_BUILD/volum_engine_tests" "$REPO/rigs" | tee "$OUT_DIR/logs/host-tests.log"
"$HOST_BUILD/volum_engine_render" \
  "$REPO/NeuralAmpModeler/tests/golden_rigs/_input.wav" \
  "$REPO/rigs/Ampete One/AMP-Ampt-1.nam" \
  "$OUT_DIR/host.wav" >"$OUT_DIR/logs/host-render.json"

# 2. Gradle unit tests + NDK/APK builds
if [[ "$SKIP_BUILD" -eq 0 ]]; then
  log "Running Gradle unit tests and building APKs"
  (
    cd "$ANDROID_DIR"
    ./gradlew --console=plain \
      :core:test :design:testDebugUnitTest :ui-a:testDebugUnitTest :app:testDebugUnitTest \
      :engine:assembleDebug :engine:assembleDebugAndroidTest \
      :app:assembleDebug :app:assembleDebugAndroidTest
  ) | tee "$OUT_DIR/logs/gradle.log"
fi

APP_APK="$ANDROID_DIR/app/build/outputs/apk/debug/app-debug.apk"
APP_TEST_APK="$ANDROID_DIR/app/build/outputs/apk/androidTest/debug/app-debug-androidTest.apk"
ENGINE_TEST_APK="$ENGINE_DIR/build/outputs/apk/androidTest/debug/engine-debug-androidTest.apk"
test -s "$APP_APK"
test -s "$APP_TEST_APK"
test -s "$ENGINE_TEST_APK"

# Verify both ABIs were built for the native library
ARM_SO="$(find "$ENGINE_DIR/build" -path '*/arm64-v8a/libvolum_engine_jni.so' -print -quit)"
X86_SO="$(find "$ENGINE_DIR/build" -path '*/x86_64/libvolum_engine_jni.so' -print -quit)"
test -n "$ARM_SO" && test -s "$ARM_SO"
test -n "$X86_SO" && test -s "$X86_SO"
log "Verified native libs: arm64-v8a + x86_64"

# 3. Configure landscape AVD & boot headless emulator
SERIAL="emulator-5554"
adbx() { adb -s "$SERIAL" "$@" < /dev/null; }
boot_completed() {
  [[ "$(adbx shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" == "1" ]]
}

CFG="$HOME/.android/avd/volum_phone.avd/config.ini"
if [[ -f "$CFG" ]]; then
  set_cfg() {
    if grep -q "^$1=" "$CFG"; then sed -i "s|^$1=.*|$1=$2|" "$CFG"; else echo "$1=$2" >> "$CFG"; fi
  }
  set_cfg hw.lcd.width 2400
  set_cfg hw.lcd.height 1080
  set_cfg hw.lcd.density 420
  set_cfg hw.initialOrientation landscape
  set_cfg skin.name 2400x1080
  set_cfg skin.path _no_skin
  set_cfg showDeviceFrame no
fi

adb start-server >/dev/null 2>&1 || true
STARTED_EMU=0
if ! { adbx get-state 2>/dev/null | grep -q device && boot_completed; }; then
  log "Booting volum_phone emulator (2400x1080 landscape, KVM)"
  setsid nohup emulator -avd volum_phone -no-window -no-audio -no-boot-anim -no-snapshot \
    -gpu swiftshader_indirect -accel on -port 5554 -skin 2400x1080 \
    >"$OUT_DIR/logs/emulator.log" 2>&1 < /dev/null &
  STARTED_EMU=1
  timeout 180 adb -s "$SERIAL" wait-for-device
  elapsed=0
  until boot_completed; do
    sleep 3
    elapsed=$((elapsed + 3))
    [[ "$elapsed" -lt 300 ]] || { echo "Emulator boot timeout" >&2; exit 1; }
  done
  log "Emulator booted in ${elapsed}s"
fi

adbx shell svc power stayon true >/dev/null 2>&1 || true
adbx shell input keyevent 82 >/dev/null 2>&1 || true
adbx shell settings put system accelerometer_rotation 0 >/dev/null 2>&1 || true
adbx shell settings put system user_rotation 1 >/dev/null 2>&1 || true
adbx shell settings put secure immersive_mode_confirmations confirmed >/dev/null 2>&1 || true
adbx shell settings put global window_animation_scale 0.0 >/dev/null 2>&1 || true
adbx shell settings put global transition_animation_scale 0.0 >/dev/null 2>&1 || true

# 4. Native engine parity null test on emulator
log "Running EngineParityInstrumentedTest on emulator"
adbx install -r -t "$ENGINE_TEST_APK" >"$OUT_DIR/logs/install-engine-test.log" 2>&1
timeout 600 adb -s "$SERIAL" shell am instrument -w -r \
  -e class com.volum.engine.EngineParityInstrumentedTest \
  com.volum.engine.test/androidx.test.runner.AndroidJUnitRunner \
  < /dev/null >"$OUT_DIR/logs/engine-parity.log" 2>&1
grep -q 'OK (1 test)' "$OUT_DIR/logs/engine-parity.log"
adbx shell run-as com.volum.engine.test cat files/android.wav >"$OUT_DIR/android.wav"
adbx shell run-as com.volum.engine.test cat files/engine-result.json >"$OUT_DIR/logs/emulator-render.json"

python3 - "$OUT_DIR/host.wav" "$OUT_DIR/android.wav" "$OUT_DIR/logs/null-test.json" <<'PY'
import json, math, struct, sys
def samples(path):
    data = open(path, "rb").read()
    pos = 12
    audio = None
    while pos + 8 <= len(data):
        tag, size = data[pos:pos+4], struct.unpack_from("<I", data, pos + 4)[0]
        if tag == b"data":
            audio = data[pos+8:pos+8+size]
            break
        pos += 8 + size + (size & 1)
    return struct.unpack("<%df" % (len(audio) // 4), audio)
a, b = samples(sys.argv[1]), samples(sys.argv[2])
assert len(a) == len(b), f"frame mismatch {len(a)} != {len(b)}"
diff = [x - y for x, y in zip(a, b)]
peak = max(map(abs, diff), default=0.0)
rms = math.sqrt(sum(x*x for x in diff) / max(1, len(diff)))
db = lambda x: 20.0 * math.log10(x) if x > 0.0 else -300.0
res = {"frames": len(diff), "peak_dbfs": db(peak), "rms_dbfs": db(rms), "pass": db(rms) <= -90.0}
json.dump(res, open(sys.argv[3], "w"), indent=2)
print("NULL TEST:", json.dumps(res))
assert res["pass"], f"Null test failed: {res}"
PY

# 5. Install real app + verify fresh ungranted mic permission flow + run RealEngineAndLeftoversE2ETest
log "Installing VoLum APK and running MicPermissionDeniedE2ETest (fresh install without RECORD_AUDIO)"
adbx install -r -t "$APP_APK" >"$OUT_DIR/logs/install-app.log" 2>&1
adbx install -r -t "$APP_TEST_APK" >"$OUT_DIR/logs/install-app-test.log" 2>&1
adbx shell pm clear com.volum.android >/dev/null 2>&1 || true

timeout 300 adb -s "$SERIAL" shell am instrument -w -r \
  -e class com.volum.app.MicPermissionDeniedE2ETest \
  com.volum.android.test/androidx.test.runner.AndroidJUnitRunner \
  < /dev/null >"$OUT_DIR/logs/mic-denied-e2e.log" 2>&1
cat "$OUT_DIR/logs/mic-denied-e2e.log"
grep -q 'OK (1 test)' "$OUT_DIR/logs/mic-denied-e2e.log"

log "Granting RECORD_AUDIO and running RealEngineAndLeftoversE2ETest"
adbx shell pm clear com.volum.android >/dev/null 2>&1 || true
adbx shell pm grant com.volum.android android.permission.RECORD_AUDIO >/dev/null 2>&1 || true

adbx logcat -c || true
set +e
timeout 600 adb -s "$SERIAL" shell am instrument -w -r \
  -e class com.volum.app.RealEngineAndLeftoversE2ETest \
  com.volum.android.test/androidx.test.runner.AndroidJUnitRunner \
  < /dev/null >"$OUT_DIR/logs/real-e2e-test.log" 2>&1
E2E_RC=$?
set -e
cat "$OUT_DIR/logs/real-e2e-test.log"
if [[ "$E2E_RC" -ne 0 ]] || ! grep -q 'OK (1 test)' "$OUT_DIR/logs/real-e2e-test.log"; then
  adbx logcat -d >"$OUT_DIR/logs/real-e2e-crash-logcat.txt" 2>&1 || true
  grep -E 'FATAL|AndroidRuntime|DEBUG|VoLum|SIGSEGV|SIGABRT|JNI|AAudio|Exception' "$OUT_DIR/logs/real-e2e-crash-logcat.txt" | tail -n 80 || true
  exit 1
fi

log "Running PreEditorCaptureMenusTest and DesktopParityUiTest"
for spec in "com.volum.app.PreEditorCaptureMenusTest:OK (1 test)" "com.volum.app.DesktopParityUiTest:OK (6 tests)"; do
  cls="${spec%%:*}"
  expected="${spec#*:}"
  timeout 300 adb -s "$SERIAL" shell am instrument -w -r \
    -e class "$cls" \
    com.volum.android.test/androidx.test.runner.AndroidJUnitRunner \
    < /dev/null >"$OUT_DIR/logs/$cls.log" 2>&1
  cat "$OUT_DIR/logs/$cls.log"
  grep -qF "$expected" "$OUT_DIR/logs/$cls.log"
done

if [[ "$SKIP_HARNESS" -eq 0 ]]; then
  log "Running Signal Flow harness gates (CoverageTest, TouchTargetTest, ReachabilityTest)"
  for cls in com.volum.harness.tests.TouchTargetTest com.volum.harness.tests.CoverageTest com.volum.harness.tests.ReachabilityTest; do
    log "  -> $cls"
    timeout 900 adb -s "$SERIAL" shell am instrument -w -r \
      -e class "$cls" \
      com.volum.android.test/androidx.test.runner.AndroidJUnitRunner \
      < /dev/null >"$OUT_DIR/logs/$cls.log" 2>&1
    tail -n 5 "$OUT_DIR/logs/$cls.log"
    grep -q 'OK (' "$OUT_DIR/logs/$cls.log"
  done
fi

# 6. Scripted visual walkthrough of the real app on emulator + MP4 recording
log "Recording live Signal Flow E2E clip ($CLIP_OUT)"
adbx shell settings put global window_animation_scale 1.0 >/dev/null 2>&1 || true
adbx shell settings put global transition_animation_scale 1.0 >/dev/null 2>&1 || true
adbx shell am force-stop com.volum.android >/dev/null 2>&1 || true
adbx shell pm clear com.volum.android >/dev/null 2>&1 || true
adbx shell pm grant com.volum.android android.permission.RECORD_AUDIO >/dev/null 2>&1 || true
adbx shell rm -f /sdcard/volum-e2e.mp4 >/dev/null 2>&1 || true
adbx logcat -c || true

find_tap() {
  local needle="$1" xml="/tmp/volum_uidump.xml"
  adbx shell uiautomator dump /sdcard/uidump.xml >/dev/null 2>&1 || true
  adbx pull /sdcard/uidump.xml "$xml" >/dev/null 2>&1 || return 1
  python3 - "$needle" "$xml" <<'PY'
import sys, xml.etree.ElementTree as ET
needle = sys.argv[1].lower()
root = ET.parse(sys.argv[2]).getroot()
best = None
for n in root.iter("node"):
    txt = (n.attrib.get("text") or "").strip().lower()
    desc = (n.attrib.get("content-desc") or "").strip().lower()
    if txt == needle or desc == needle:
        rank = 0
    elif needle in f"{txt} {desc}":
        rank = 1
    else:
        continue
    b = n.attrib.get("bounds") or ""
    parts = b.replace("][", ",").replace("[", "").replace("]", "").split(",")
    if len(parts) != 4:
        continue
    x1, y1, x2, y2 = [int(p) for p in parts]
    if x2 - x1 < 8 or y2 - y1 < 8:
        continue
    area = (x2 - x1) * (y2 - y1)
    cand = (rank, area, (x1 + x2) // 2, (y1 + y2) // 2)
    if best is None or cand[:2] < best[:2]:
        best = cand
if best is None:
    sys.exit(1)
print(best[2], best[3])
PY
}

tap_control() {
  local needle="$1" label="$2" xy
  if xy="$(find_tap "$needle")"; then
    log "  tap $label at $xy"
    adbx shell input tap $xy
    return 0
  fi
  log "  control '$label' not matched"
  return 1
}

shot() {
  adbx exec-out screencap -p > "$1"
  test -s "$1"
}

# Launch the real app with a 220 Hz test guitar tone so live meters & PLAY art react to real C++ NAM DSP
adbx shell am start -W -n com.volum.android/com.volum.app.MainActivity \
  --ef test_tone_hz 220.0 --ef test_tone_amp 0.22 >"$OUT_DIR/logs/start-app.log" 2>&1
sleep 4

# Dismiss any emulator-level ANR/system dialog (e.g. Pixel Launcher on cold boot) before recording
for _ in 1 2; do
  if xy="$(find_tap "close app" 2>/dev/null)"; then
    log "  dismissing system dialog at $xy"
    adbx shell input tap $xy
    sleep 1
  else
    break
  fi
done
adbx shell am broadcast -a android.intent.action.CLOSE_SYSTEM_DIALOGS >/dev/null 2>&1 || true
sleep 1

adbx shell screenrecord --time-limit 45 --bit-rate 4000000 /sdcard/volum-e2e.mp4 >"$OUT_DIR/logs/screenrecord.log" 2>&1 &
REC_PID=$!
sleep 2
shot "$OUT_DIR/01-play.png"

tap_control "next sound" "Next sound"
sleep 2
shot "$OUT_DIR/02-play-recalled.png"

tap_control "switch to build" "Switch to BUILD"
sleep 2
shot "$OUT_DIR/03-build-amp.png"

tap_control "pre" "PRE section"
sleep 2
shot "$OUT_DIR/04-build-pre.png"

tap_control "post" "POST section"
sleep 2
shot "$OUT_DIR/05-build-post.png"

tap_control "settings" "Settings"
sleep 2
tap_control "midi" "MIDI tab"
sleep 2
shot "$OUT_DIR/06-settings-midi.png"

tap_control "clear program 0" "Clear program 0"
sleep 2
shot "$OUT_DIR/07-midi-clear-confirm.png"

tap_control "cancel" "Cancel clear"
sleep 1
tap_control "close" "Close settings"
sleep 1

tap_control "tuner" "Tuner"
sleep 3
shot "$OUT_DIR/08-tuner.png"
tap_control "close" "Close tuner"
sleep 1

tap_control "switch to play" "Switch to PLAY"
sleep 2

adbx shell pkill -2 screenrecord >/dev/null 2>&1 || true
wait "$REC_PID" || true
sleep 1
adbx pull /sdcard/volum-e2e.mp4 "$CLIP_OUT" >"$OUT_DIR/logs/pull-video.log" 2>&1
test -s "$CLIP_OUT"
log "Saved clip: $CLIP_OUT ($(stat -c %s "$CLIP_OUT") bytes)"

# Check logcat for fatal crashes/ANRs during the walkthrough
adbx logcat -d -s AndroidRuntime:E ActivityManager:E >"$OUT_DIR/logs/walk-logcat.log"
if grep -q "FATAL EXCEPTION" "$OUT_DIR/logs/walk-logcat.log"; then
  echo "FATAL EXCEPTION detected during walkthrough!" >&2
  cat "$OUT_DIR/logs/walk-logcat.log" >&2
  exit 1
fi

log "ALL ANDROID E2E GATES PASSED!"
