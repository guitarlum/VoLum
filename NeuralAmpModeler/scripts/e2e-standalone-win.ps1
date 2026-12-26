# End-to-end scenarios for the VoLum standalone, driven from a sandboxed
# LOCALAPPDATA so real user state is never touched.
#
# Every VoLum state path (volum-settings.json, content/volum-content.json,
# settings.ini, volum.log) is derived from %LOCALAPPDATA% - see VoLumPaths.h - so
# pointing that one variable at a temp directory gives a fully isolated instance.
# Each scenario seeds a starting state, launches the app, closes it gracefully so
# the shutdown save runs, then asserts on what landed on disk.
#
# These cover the class of bug this release was about: state that is correct in
# memory but lost, reset, or silently rewritten across a restart. Local-only -
# CI runners have no audio device, so the app cannot open a stream there.
#
# The midi scenario needs loopMIDI (https://www.tobias-erichsen.de/software/loopmidi.html)
# running with a port named "VoLum Loop" (-MidiPort). Without that port it prints
# SKIP and passes; -RequireMidi turns the missing port into a failure.
#
#   pwsh NeuralAmpModeler/scripts/e2e-standalone-win.ps1
#   pwsh NeuralAmpModeler/scripts/e2e-standalone-win.ps1 -Scenario upgrade -KeepSandbox
#   pwsh NeuralAmpModeler/scripts/e2e-standalone-win.ps1 -Scenario midi -RequireMidi

[CmdletBinding()]
param(
  [ValidateSet("all", "fresh", "roundtrip", "custom", "brokenrefs", "future", "upgrade", "presets", "corrupt",
    "samplerate", "savedialog", "pack", "packrestore", "chrome", "midi", "import", "mastervolume")]
  [string]$Scenario = "all",
  [string]$Exe,
  # Seed state for the round-trip and upgrade scenarios. Defaults to a copy of the
  # live library, which is the only place real .nam/.wav payloads exist on a dev box.
  [string]$SeedFrom,
  [int]$LaunchTimeoutSec = 60,
  [switch]$KeepSandbox,
  # pack/mastervolume scenario: also save overlays or key frames as <ShotsDir>\*.png.
  [string]$ShotsDir,
  # mastervolume scenario: optional H.264 MP4 path encoded via ffmpeg from in-process captures.
  [string]$VideoOut,
  # midi scenario: the loopMIDI port, found by name on both its WinMM sides.
  [string]$MidiPort = "VoLum Loop",
  [switch]$RequireMidi,
  # mastervolume scenario: run under -Scenario all (uses Windows default playback/recording device).
  [switch]$RequireAudio
)

$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$slnDir = (Resolve-Path (Join-Path $here "..")).Path

if (-not $Exe) { $Exe = Join-Path $slnDir "build-win\app\x64\Release\VoLum.exe" }
if (-not (Test-Path $Exe)) {
  Write-Error "VoLum.exe not found at $Exe. Build it first: pwsh $here\run-app-win.ps1"
}
if (-not $SeedFrom) { $SeedFrom = Join-Path $env:LOCALAPPDATA "VoLum" }

# The schema this build writes, so an upgrade is checked against the real target
# rather than a number that goes stale on the next bump.
$storeHeader = Get-Content (Join-Path $slnDir "VoLumContentStore.h") -Raw
if ($storeHeader -notmatch 'kContentSchemaVersion\s*=\s*(\d+)\s*;') {
  Write-Error "kContentSchemaVersion not found in VoLumContentStore.h"
}
$script:ContentSchemaVersion = [int]$Matches[1]

# The PLAY board a library that never stored a midiSoundMap gets, once (Get-MapKey form):
# The bestest Clean, SLO Crunch, Modern Rhythm, Crack the Skye, Ampete Lead.
$script:PrefillMapKey = @("0:factory:12:factory:12:v1", "1:factory:13:factory:13:v2", "2:factory:6:factory:6:v1",
  "3:factory:8:factory:8:v1", "4:factory:0:factory:0:v2") -join "|"

$script:Failures = @()
$script:Checks = 0

function Assert-True {
  param([string]$What, [bool]$Ok, [string]$Detail = "")
  $script:Checks++
  if ($Ok) {
    Write-Host ("  PASS  {0}" -f $What) -ForegroundColor Green
  }
  else {
    $script:Failures += $What
    Write-Host ("  FAIL  {0}{1}" -f $What, $(if ($Detail) { " - $Detail" } else { "" })) -ForegroundColor Red
  }
}

function Assert-Equal {
  param([string]$What, $Expected, $Actual)
  Assert-True $What ($Expected -eq $Actual) ("expected '{0}', got '{1}'" -f $Expected, $Actual)
}

function New-Sandbox {
  param([string]$Name)
  $dir = Join-Path ([IO.Path]::GetTempPath()) ("volum-e2e\" + $Name)
  if (Test-Path $dir) { Remove-Item $dir -Recurse -Force }
  New-Item -ItemType Directory -Path (Join-Path $dir "VoLum") -Force | Out-Null
  return $dir
}

# Copy the seed library into a sandbox. The seed's settings.ini is replaced: see
# Write-SandboxAudioConfig.
function Copy-SeedState {
  param([string]$SandboxRoot)
  if (-not (Test-Path $SeedFrom)) {
    throw "Seed state not found at $SeedFrom. Pass -SeedFrom, or launch VoLum once to create it."
  }
  Copy-Item (Join-Path $SeedFrom "*") (Join-Path $SandboxRoot "VoLum") -Recurse -Force
  # A log from the seed would make the fresh-log assertions meaningless.
  Remove-Item (Join-Path $SandboxRoot "VoLum\volum.log") -Force -ErrorAction SilentlyContinue
  Write-SandboxAudioConfig $SandboxRoot
}

# DirectSound on the default devices. The seed's own interface (an ASIO driver on a
# dev box) is often absent - unplugged, or unavailable while the session is locked -
# and any failed open puts a modal "Audio Error" box in front of the window, which
# blocks the graceful close every scenario asserts on.
function Write-SandboxAudioConfig {
  param([string]$SandboxRoot)
  @("[audio]", "driver=0", "indev=Default Device", "outdev=Default Device", "in1=1", "out1=1", "out2=2",
    "buffer=512", "sr=48000") | Set-Content (Join-Path $SandboxRoot "VoLum\settings.ini") -Encoding ASCII
}

# Launch VoLum against a sandboxed LOCALAPPDATA and close it the way a user would.
# CloseMainWindow posts WM_CLOSE, which runs the normal shutdown path - the one that
# saves settings. Killing the process instead would skip the save and make every
# persistence assertion below vacuous, so a hard kill is reported as a failure - and
# so is any non-zero exit, including the watchdog's own.
function Invoke-VoLumRun {
  # -Drive runs against the live window after the settle, before the graceful close.
  # -AcknowledgeNotice presses OK, as a user would, on a startup message box whose
  # "caption: text" matches it; the text lands in the result's `notices`. Any other
  # box is left up, so a launch it blocks still fails to open.
  # -Environment adds variables for this launch only (the Pack dialog hooks, self-capture).
  param([string]$SandboxRoot, [int]$SettleSec = 6, [scriptblock]$Drive, [string]$AcknowledgeNotice,
    [hashtable]$Environment = @{})

  $psi = New-Object System.Diagnostics.ProcessStartInfo
  $psi.FileName = $Exe
  $psi.UseShellExecute = $false
  $psi.EnvironmentVariables["LOCALAPPDATA"] = $SandboxRoot
  foreach ($k in $Environment.Keys) { $psi.EnvironmentVariables[$k] = [string]$Environment[$k] }
  $proc = [System.Diagnostics.Process]::Start($psi)

  # `noticesBeforeWindow` counts the acknowledged boxes that came up before the main
  # window existed; a notice raised from the open window lands in `notices` only.
  $result = [ordered]@{ started = $false; graceful = $false; exitCode = $null; drive = $null; notices = @();
    noticesBeforeWindow = 0 }
  $blocking = @{}
  $acknowledged = @{}
  $answerBoxes = {
    foreach ($box in [VoLumE2eUi]::OwnedDialogs($proc.Id)) {
      $text = [VoLumE2eUi]::DialogText($box)
      if ($AcknowledgeNotice -and $text -match $AcknowledgeNotice) {
        if (-not $acknowledged.ContainsKey($box)) {
          $acknowledged[$box] = $true
          $result.notices += $text
        }
        [VoLumE2eUi]::PressOk($box)
      }
      elseif (-not $blocking.ContainsKey($text)) {
        $blocking[$text] = $true
        Write-Host ("  startup blocked by a message box: {0}" -f $text) -ForegroundColor Yellow
      }
    }
  }
  $deadline = (Get-Date).AddSeconds($LaunchTimeoutSec)
  while ((Get-Date) -lt $deadline) {
    $proc.Refresh()
    if ($proc.HasExited) { break }
    if ($proc.MainWindowHandle -ne 0) { break }
    . $answerBoxes
    Start-Sleep -Milliseconds 250
  }

  if ($proc.HasExited) {
    $result.exitCode = $proc.ExitCode
    return $result
  }
  $proc.Refresh()
  $result.started = ($proc.MainWindowHandle -ne 0)
  $result.noticesBeforeWindow = @($result.notices).Count

  # Let the editor finish opening, restoring, and running its idle save. A notice the
  # open window raises is answered here, as a user would.
  if ($AcknowledgeNotice) {
    $settleEnd = (Get-Date).AddSeconds($SettleSec)
    while ((Get-Date) -lt $settleEnd) {
      . $answerBoxes
      Start-Sleep -Milliseconds 250
    }
  }
  else {
    Start-Sleep -Seconds $SettleSec
  }

  if ($Drive) {
    $proc.Refresh()
    try { $result.drive = & $Drive $proc }
    catch { Write-Host ("  drive step failed: {0}" -f $_.Exception.Message) -ForegroundColor Yellow }
  }

  [void]$proc.CloseMainWindow()
  if ($proc.WaitForExit(20000)) {
    $result.exitCode = $proc.ExitCode
    # Exiting is not enough. The shutdown watchdog exists precisely because a wedged
    # driver could hang the exit, and it reports a distinct non-zero code when it
    # kills the process - see kVoLumShutdownWatchdogExitCode. Accepting any exit
    # would let the release's headline fix regress into "the watchdog covers for it",
    # which is a leaked audio device and lost settings on every quit.
    $result.graceful = ($proc.ExitCode -eq 0)
    if (-not $result.graceful) {
      Write-Host ("  exit code {0} on close" -f $proc.ExitCode) -ForegroundColor Yellow
    }
  }
  else {
    $boxes = @([VoLumE2eUi]::OwnedDialogs($proc.Id) | ForEach-Object { [VoLumE2eUi]::DialogText($_) })
    $proc.Kill()
    [void]$proc.WaitForExit(10000)
    Write-Host "  window did not close within 20 s; process killed" -ForegroundColor Yellow
    foreach ($b in $boxes) { Write-Host ("  close blocked by a message box: {0}" -f $b) -ForegroundColor Yellow }
  }
  return $result
}

function Read-Json {
  param([string]$Path)
  if (-not (Test-Path $Path)) { return $null }
  return Get-Content $Path -Raw -Encoding UTF8 | ConvertFrom-Json
}

function Get-ContentIds {
  param($Registry)
  return [ordered]@{
    amps   = @($Registry.customAmps  | ForEach-Object { $_.id }) | Sort-Object
    irs    = @($Registry.irLibrary   | ForEach-Object { $_.id }) | Sort-Object
    pedals = @($Registry.customPedals | ForEach-Object { $_.id }) | Sort-Object
    scenes = @($Registry.customScenes | ForEach-Object { $_.id }) | Sort-Object
    presetBanks = @($Registry.presetBanks.PSObject.Properties.Name) | Sort-Object
  }
}

function Assert-NoContentLoss {
  param($Before, $After)
  $b = Get-ContentIds $Before
  $a = Get-ContentIds $After
  foreach ($kind in @("amps", "irs", "pedals", "scenes", "presetBanks")) {
    $missing = @($b[$kind] | Where-Object { $a[$kind] -notcontains $_ })
    Assert-True ("no {0} lost across launch" -f $kind) ($missing.Count -eq 0) ("missing: " + ($missing -join ", "))
  }
}

# --------------------------------------------------------------------------
# Scenario: first launch on a machine that has never run VoLum
# --------------------------------------------------------------------------
function Test-Fresh {
  Write-Host "`n[fresh] first launch with no existing state" -ForegroundColor Cyan
  $sandbox = New-Sandbox "fresh"
  Write-SandboxAudioConfig $sandbox
  $root = Join-Path $sandbox "VoLum"

  $run = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "app opened a window" $run.started
  Assert-True "app closed gracefully" $run.graceful

  $settings = Read-Json (Join-Path $root "volum-settings.json")
  Assert-True "volum-settings.json written on first run" ($null -ne $settings)
  if ($settings) {
    Assert-True "settings carry a schema version" ($null -ne $settings.version)
    Assert-True "settings carry per-amp scenes" ($null -ne $settings.amps)
    Assert-Equal "a fresh install opens on PLAY" "play" $settings.volumUiMode
    Assert-Equal "the Tweak your sound note is still pending" $false $settings.buildTipSeen
    Assert-Equal "a fresh install starts on the first Factory Sound" "factory:12:v1" $settings.volumActivePresetId
  }

  $log = Join-Path $root "volum.log"
  Assert-True "diagnostic log created" (Test-Path $log)
  if (Test-Path $log) {
    $text = Get-Content $log -Raw
    Assert-True "log records startup" ($text -match "startup")
    Assert-True "log records the audio configuration" ($text -match "reset|samplerate|sample rate|block")
    Assert-True "first launch recalls program 0" ($text -match "recall slot=0 amp=factory:12 preset=factory:12:v1")
  }

  $contentPath = Join-Path $root "content\volum-content.json"
  $content = Read-Json $contentPath
  Assert-True "first launch wrote volum-content.json" ($null -ne $content)
  Assert-Equal "PLAY pre-filled with five Factory Sounds on programs 0-4" $script:PrefillMapKey (Get-MapKey $content)
  if ($content) {
    # A player who cleared every switch keeps the empty board.
    $content | Add-Member -NotePropertyName midiSoundMap -NotePropertyValue @() -Force
    $content | ConvertTo-Json -Depth 60 | Set-Content $contentPath -Encoding UTF8
    $again = Invoke-VoLumRun -SandboxRoot $sandbox
    Assert-True "relaunch with a cleared board opened" $again.started
    Assert-True "relaunch with a cleared board closed gracefully" $again.graceful
    $cleared = Read-Json $contentPath
    Assert-True "cleared board keeps its midiSoundMap key" (
      $cleared -and $cleared.PSObject.Properties.Name -contains "midiSoundMap")
    Assert-Equal "cleared board is not pre-filled again" "" (Get-MapKey $cleared)
  }
  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
}

# --------------------------------------------------------------------------
# Scenario: a populated library survives a launch untouched
# --------------------------------------------------------------------------
function Test-Roundtrip {
  Write-Host "`n[roundtrip] existing library survives launch and quit" -ForegroundColor Cyan
  $sandbox = New-Sandbox "roundtrip"
  Copy-SeedState $sandbox
  $root = Join-Path $sandbox "VoLum"
  $contentPath = Join-Path $root "content\volum-content.json"
  $settingsPath = Join-Path $root "volum-settings.json"

  $contentBefore = Read-Json $contentPath
  $settingsBefore = Read-Json $settingsPath
  if (-not $contentBefore) { throw "Seed library has no volum-content.json; nothing to round-trip." }

  # Assigned + invalid slots must survive shutdown save. Holes are omitted; an
  # invalid row keeps its program number.
  $contentBefore | Add-Member -NotePropertyName midiSoundMap -NotePropertyValue @(
    [pscustomobject]@{ slot = 4; ampId = "factory:0"; presetId = "factory:0:v1" },
    [pscustomobject]@{ slot = 17; ampId = "deleted-amp"; presetId = "gone-preset" }
  ) -Force
  $contentBefore | ConvertTo-Json -Depth 60 | Set-Content $contentPath -Encoding UTF8
  $contentBefore = Read-Json $contentPath

  $run = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "app opened a window" $run.started
  Assert-True "app closed gracefully" $run.graceful

  $contentAfter = Read-Json $contentPath
  Assert-True "content registry still parses" ($null -ne $contentAfter)
  if ($contentAfter) {
    Assert-NoContentLoss $contentBefore $contentAfter

    $mapKey = {
      param($reg)
      @($reg.midiSoundMap | Sort-Object { [int]$_.slot } | ForEach-Object { "{0}:{1}:{2}" -f $_.slot, $_.ampId, $_.presetId }) -join "|"
    }
    Assert-Equal "midiSoundMap survives quit including invalid slot" (& $mapKey $contentBefore) (& $mapKey $contentAfter)

    # IR shaping is the newest field in the format and the easiest to drop on a
    # rewrite, so compare it value by value rather than just checking the id.
    foreach ($ir in @($contentBefore.irLibrary)) {
      $now = @($contentAfter.irLibrary | Where-Object { $_.id -eq $ir.id })[0]
      if (-not $now) { continue }
      foreach ($field in @("lowCutHz", "highCutHz")) {
        Assert-Equal ("IR '{0}' keeps {1}" -f $ir.name, $field) $ir.$field $now.$field
      }
    }

    # Every capture keeps its gain stage: this is the "custom amp came back on
    # channel 1 instead of 5" bug, seen from the library side.
    foreach ($amp in @($contentBefore.customAmps)) {
      $now = @($contentAfter.customAmps | Where-Object { $_.id -eq $amp.id })[0]
      if (-not $now) { continue }
      $wasCh = (@($amp.files | ForEach-Object { "$($_.slot):$($_.channel)" }) | Sort-Object) -join ","
      $nowCh = (@($now.files | ForEach-Object { "$($_.slot):$($_.channel)" }) | Sort-Object) -join ","
      Assert-Equal ("amp '{0}' keeps its slot/channel map" -f $amp.name) $wasCh $nowCh
    }
  }

  $settingsAfter = Read-Json $settingsPath
  Assert-True "settings still parse" ($null -ne $settingsAfter)
  if ($settingsBefore -and $settingsAfter) {
    # Which custom amp and preset the editor comes back on. Getting this wrong is
    # the "VST3 reopen drops the custom amp" family of bugs.
    foreach ($field in @("volumCustomMainId", "volumActivePresetId", "lastAmpIdx")) {
      Assert-Equal ("selection '{0}' survives" -f $field) $settingsBefore.$field $settingsAfter.$field
    }

    # The focused lane's scene is what the user sees on relaunch. Speaker and
    # channel are the two fields the reopen bugs corrupted.
    foreach ($prop in @($settingsBefore.amps.PSObject.Properties)) {
      $was = $prop.Value
      $now = $settingsAfter.amps.$($prop.Name)
      if (-not $now) {
        Assert-True ("amp scene '{0}' survives" -f $prop.Name) $false
        continue
      }
      foreach ($field in @("speaker", "channel", "activeIrId", "supportActiveIrId")) {
        if ($null -eq $was.$field) { continue }
        Assert-Equal ("amp '{0}' keeps {1}" -f $prop.Name, $field) $was.$field $now.$field
      }
    }
  }
  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
}

# --------------------------------------------------------------------------
# Scenario: in-place upgrade from a 1.2.0-shaped library
# --------------------------------------------------------------------------
function Test-Upgrade {
  Write-Host "`n[upgrade] 1.2.0 schema-v2 library upgraded in place" -ForegroundColor Cyan
  $sandbox = New-Sandbox "upgrade"
  Copy-SeedState $sandbox
  $root = Join-Path $sandbox "VoLum"
  $contentPath = Join-Path $root "content\volum-content.json"

  # Rewind the seed library to exactly what 1.2.0 would have written: schema v2, no
  # midiSoundMap and no IR shaping keys at all. Everything else (amps, pedals, presets,
  # payloads on disk) is untouched, so this is a real upgrade rather than a synthetic fixture.
  $reg = Read-Json $contentPath
  $reg.schemaVersion = 2
  if ($reg.PSObject.Properties.Name -contains "midiSoundMap") { $reg.PSObject.Properties.Remove("midiSoundMap") }
  foreach ($ir in @($reg.irLibrary)) {
    foreach ($field in @("trimDb", "lowCutHz", "highCutHz")) {
      if ($ir.PSObject.Properties.Name -contains $field) { $ir.PSObject.Properties.Remove($field) }
    }
  }
  $reg | ConvertTo-Json -Depth 40 | Set-Content $contentPath -Encoding UTF8
  $before = Read-Json $contentPath
  $irCount = @($before.irLibrary).Count

  $run = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "app opened a window" $run.started
  Assert-True "app closed gracefully" $run.graceful

  $after = Read-Json $contentPath
  Assert-True "upgraded registry still parses" ($null -ne $after)
  if ($after) {
    Assert-NoContentLoss $before $after
    # What a launch rewrites is decided by the IR trim migration alone (MigrateIrTrims
    # saves when it measured at least one IR). A library with nothing to measure is not
    # rewritten at launch: a v2 file stays v2 on disk until the first real save, and
    # the schema number is a capability marker, not a migration gate (VoLumContentStore.h
    # kContentSchemaVersion; 265856f1 stopped the legacy-scene drain from forcing a write).
    $measurable = @($before.irLibrary | Where-Object { $_.path -and (Test-Path (Join-Path $root ("content\" + $_.path))) }).Count
    if ($measurable -gt 0) {
      Assert-Equal ("registry upgraded to the current schema v{0}" -f $script:ContentSchemaVersion) `
        $script:ContentSchemaVersion $after.schemaVersion
    }
    else {
      Assert-Equal "nothing to migrate: the schema-v2 file is not rewritten at launch" 2 $after.schemaVersion
    }
    if ($irCount -gt 0) {
      $calibrated = @($after.irLibrary | Where-Object { $null -ne $_.trimDb }).Count
      Assert-Equal "every readable IR gained a measured trim (an unreadable one stays uncalibrated)" $measurable $calibrated
      # The migration rewrites the library in place and 1.2.0 cannot read the
      # result back, so the pre-migration copy is the user's only way home.
      Assert-True "pre-migration backup kept" (Test-Path (Join-Path $root "content\volum-content.json.pre-1.2.1.bak"))
    }
    Assert-True "corrupt-file backup NOT triggered" (-not (Test-Path (Join-Path $root "content\volum-content.json.bak")))
    Assert-Equal "1.2.x library gets the PLAY pre-fill on programs 0-4" $script:PrefillMapKey (Get-MapKey $after)
  }

  # Second launch must be a no-op: a migration that re-runs every time would keep
  # rewriting the library and could drift the trims. The pre-fill is one-time too:
  # a switch the player moved stays moved.
  $moved = if ($after) { @($after.midiSoundMap | Where-Object { [int]$_.slot -eq 2 })[0] } else { $null }
  if ($moved) {
    $moved.presetId = "factory:6:v2"
    $after | ConvertTo-Json -Depth 60 | Set-Content $contentPath -Encoding UTF8
  }
  $second = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "second launch opened" $second.started
  $again = Read-Json $contentPath
  if ($after -and $again) {
    $a = ($after.irLibrary | ConvertTo-Json -Depth 20 -Compress)
    $b = ($again.irLibrary | ConvertTo-Json -Depth 20 -Compress)
    Assert-Equal "migration is idempotent across relaunch" $a $b
    Assert-Equal "pre-fill does not repeat over the player's edit" (Get-MapKey $after) (Get-MapKey $again)
  }
  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
}

# --------------------------------------------------------------------------
# Scenario: the custom-amp reopen bugs, reproduced from disk
# --------------------------------------------------------------------------
function Test-CustomLane {
  Write-Host "`n[custom] custom MAIN amp on its upper channel with an active IR" -ForegroundColor Cyan
  $sandbox = New-Sandbox "custom"
  Copy-SeedState $sandbox
  $root = Join-Path $sandbox "VoLum"
  $settingsPath = Join-Path $root "volum-settings.json"
  $contentPath = Join-Path $root "content\volum-content.json"

  $reg = Read-Json $contentPath
  # Needs a custom amp with more than one DIRECT capture, otherwise there is no
  # upper channel to lose. Pick the first one that qualifies.
  $amp = @($reg.customAmps | Where-Object { @($_.files | Where-Object { $_.slot -lt 0 }).Count -gt 1 })[0]
  if (-not $amp) {
    Write-Host "  SKIP  seed library has no custom amp with two DIRECT captures" -ForegroundColor Yellow
    if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
    return
  }
  $ir = @($reg.irLibrary)[0]
  if (-not $ir) {
    Write-Host "  SKIP  seed library has no IR" -ForegroundColor Yellow
    if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
    return
  }

  # Stepper position of the amp's highest assigned channel. This is the number that
  # got clobbered: restoring an active IR forced the lane onto a DIRECT capture
  # derived from a runtime default instead of from this saved position, so a lane
  # saved on gain stage 5 came back on 1 and the position was rewritten to 0.
  $channels = @($amp.files | ForEach-Object { $_.channel }) | Sort-Object -Unique
  $topPos = $channels.Count - 1
  if ($topPos -lt 1) {
    Write-Host "  SKIP  custom amp has only one assigned channel" -ForegroundColor Yellow
    if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
    return
  }

  # A custom amp keeps its own scene in the content store; the settings file only
  # records which one is focused. Seeding the wrong one silently tests nothing, so
  # both halves are written here.
  $scene = $reg.customScenes.$($amp.id)
  if (-not $scene) {
    Write-Host ("  SKIP  no stored scene for amp {0}" -f $amp.id) -ForegroundColor Yellow
    if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
    return
  }
  $scene.channel = $topPos
  $scene.activeIrId = $ir.id
  $reg | ConvertTo-Json -Depth 60 | Set-Content $contentPath -Encoding UTF8

  $settings = Read-Json $settingsPath
  $settings.volumCustomMainId = $amp.id
  $settings | ConvertTo-Json -Depth 60 | Set-Content $settingsPath -Encoding UTF8

  Write-Host ("  seeded amp '{0}' ({1}) on channel position {2} of [{3}] with IR '{4}'" -f `
      $amp.name, $amp.id, $topPos, ($channels -join ","), $ir.name)

  $run = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "app opened a window" $run.started
  Assert-True "app closed gracefully" $run.graceful

  $after = Read-Json $settingsPath
  Assert-True "settings still parse" ($null -ne $after)
  if ($after) {
    Assert-Equal "custom MAIN amp still selected" $amp.id $after.volumCustomMainId
  }
  $regAfter = Read-Json $contentPath
  if ($regAfter) {
    $sceneAfter = $regAfter.customScenes.$($amp.id)
    Assert-Equal "channel position survives the IR restore" $topPos $sceneAfter.channel
    Assert-Equal "active IR survives" $ir.id $sceneAfter.activeIrId
  }

  # The settings file agreeing with itself is not enough: the bug this pins left the
  # persisted position correct while loading the WRONG capture, so the UI said
  # channel 5 and the user heard channel 1. Only the load log can tell them apart.
  # "read", not "loaded": the loader thread logs the file it parsed, which is the
  # part that identifies the capture. Accept either word so this keeps working
  # across the wording change.
  $topChannel = $channels[$topPos]
  $expected = @($amp.files | Where-Object { $_.slot -lt 0 -and $_.channel -eq $topChannel })[0]
  $log = Join-Path $root "volum.log"
  if ($expected -and (Test-Path $log)) {
    $loaded = @(Get-Content $log | Select-String -Pattern "\[model\] MAIN (?:read|loaded) (.+)$" |
        ForEach-Object { $_.Matches[0].Groups[1].Value.Trim() })
    $last = if ($loaded.Count) { $loaded[-1] } else { "" }
    $leaf = Split-Path $expected.storedPath -Leaf
    Assert-True ("MAIN loaded the channel {0} capture" -f $topChannel) ($last -like ("*" + $leaf)) `
      ("expected *{0}, log says '{1}'" -f $leaf, $last)
  }
  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
}

# --------------------------------------------------------------------------
# Scenario: references that no longer resolve on this machine
# --------------------------------------------------------------------------
function Test-BrokenRefs {
  Write-Host "`n[brokenrefs] scenes pointing at content that is gone" -ForegroundColor Cyan
  $sandbox = New-Sandbox "brokenrefs"
  Copy-SeedState $sandbox
  $root = Join-Path $sandbox "VoLum"
  $settingsPath = Join-Path $root "volum-settings.json"
  $contentPath = Join-Path $root "content\volum-content.json"

  # Phase 1: ids that name nothing. A user gets here by deleting content, or by
  # opening a library that was built on another machine.
  $reg = Read-Json $contentPath
  $settings = Read-Json $settingsPath
  $lane = $settings.amps.PSObject.Properties.Name[$settings.lastAmpIdx]

  $settings.volumCustomMainId = "amp_does_not_exist"
  $settings.volumActivePresetId = "preset_does_not_exist"
  $settings.amps.$lane.activeIrId = "ir_does_not_exist"
  $settings | ConvertTo-Json -Depth 60 | Set-Content $settingsPath -Encoding UTF8

  $run = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "app opens with unresolvable references" $run.started
  Assert-True "app closed gracefully" $run.graceful

  $after = Read-Json $settingsPath
  Assert-True "settings still parse" ($null -ne $after)
  if ($after) {
    # A dangling id must be dropped, not written back out: keeping it would make
    # every future save carry a reference that can never resolve again.
    Assert-Equal "unknown custom amp id dropped" "" $after.volumCustomMainId
    Assert-Equal "preset id of the unknown amp dropped" "" $after.volumActivePresetId
    Assert-Equal "unknown IR id dropped from the lane" "" $after.amps.$lane.activeIrId
  }
  $regAfter = Read-Json $contentPath
  Assert-True "library survived the bad references" (
    $regAfter -and @($regAfter.customAmps).Count -eq @($reg.customAmps).Count)

  # Phase 2: the focused custom amp itself is damaged - a channel position past the
  # end of its channel list, and the capture it should load deleted from disk. Both
  # only reach the restore path when that amp is the focused one, so this needs its
  # own launch rather than being folded into phase 1.
  $reg = Read-Json $contentPath
  $amp = @($reg.customAmps | Where-Object { $reg.customScenes.PSObject.Properties.Name -contains $_.id })[0]
  if (-not $amp) {
    Write-Host "  SKIP  seed library has no custom amp with a stored scene" -ForegroundColor Yellow
    if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
    return
  }
  $channels = @($amp.files | ForEach-Object { $_.channel }) | Sort-Object -Unique
  $topChannel = $channels[-1]
  $victim = @($amp.files | Where-Object { $_.slot -lt 0 -and $_.channel -eq $topChannel })[0]
  $reg.customScenes.$($amp.id).channel = 99
  $reg.customScenes.$($amp.id).activeIrId = ""
  $reg | ConvertTo-Json -Depth 60 | Set-Content $contentPath -Encoding UTF8

  $settings = Read-Json $settingsPath
  $settings.volumCustomMainId = $amp.id
  $settings | ConvertTo-Json -Depth 60 | Set-Content $settingsPath -Encoding UTF8

  $victimPath = $null
  if ($victim) {
    $victimPath = Join-Path $root ("content\" + ($victim.storedPath -replace "/", "\"))
    if (Test-Path $victimPath) { Remove-Item $victimPath -Force } else { $victimPath = $null }
  }
  Remove-Item (Join-Path $root "volum.log") -Force -ErrorAction SilentlyContinue

  $run2 = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "app opens with a damaged focused amp" $run2.started
  Assert-True "app closed gracefully after the damaged amp" $run2.graceful

  $regAfter = Read-Json $contentPath
  if ($regAfter) {
    $pos = $regAfter.customScenes.$($amp.id).channel
    Assert-True "out-of-range channel position clamped into range" (
      $pos -ge 0 -and $pos -lt $channels.Count) ("position is $pos, amp has $($channels.Count) channels")
  }
  if ($victimPath) {
    $log = Join-Path $root "volum.log"
    $text = if (Test-Path $log) { Get-Content $log -Raw } else { "" }
    Assert-True "missing capture recorded in the log" ($text -match "(?i)fail|missing|not found|error") `
      "nothing in volum.log mentions the failed load"
  }
  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
}

# --------------------------------------------------------------------------
# Scenario: library written by a build newer than this one
# --------------------------------------------------------------------------
function Test-FutureSchema {
  Write-Host "`n[future] library from a newer build (A/B downgrade)" -ForegroundColor Cyan
  $sandbox = New-Sandbox "future"
  Copy-SeedState $sandbox
  $root = Join-Path $sandbox "VoLum"
  $contentPath = Join-Path $root "content\volum-content.json"
  $settingsPath = Join-Path $root "volum-settings.json"

  # Running an older build for one session is a normal thing to do when comparing
  # releases. It may not understand everything it reads, but it must not treat the
  # file as corrupt and it must not silently drop the user's library.
  $reg = Read-Json $contentPath
  $reg.schemaVersion = 99
  $reg | Add-Member -NotePropertyName "somethingFromTheFuture" -NotePropertyValue @{ a = 1 } -Force
  $reg | ConvertTo-Json -Depth 60 | Set-Content $contentPath -Encoding UTF8
  $settings = Read-Json $settingsPath
  $settings.version = 99
  $settings | ConvertTo-Json -Depth 60 | Set-Content $settingsPath -Encoding UTF8
  $before = Read-Json $contentPath

  $run = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "app opens on a newer-schema library" $run.started
  Assert-True "app closed gracefully" $run.graceful
  Assert-True "newer library not treated as corrupt" (-not (Test-Path (Join-Path $root "content\volum-content.json.bak")))

  $after = Read-Json $contentPath
  Assert-True "newer library still parses" ($null -ne $after)
  if ($after) { Assert-NoContentLoss $before $after }
  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
}

# --------------------------------------------------------------------------
# Scenario: every amp's selected preset comes back, not just the focused one
#
# Reported from 1.2.1 testing: "only the last active amp remembers the selected
# preset". Settings stored a single active preset id - whichever amp was in focus
# when the file was written - so every other amp reopened reading "No Preset".
#
# Two amps are seeded with a preset each and the app is launched focused on the
# first. The second is never visited during the run, which is the whole point: its
# selection has to survive a session that never touches it.
# --------------------------------------------------------------------------
function Test-PresetMemory {
  Write-Host "`n[presets] every amp's selected preset survives a restart" -ForegroundColor Cyan
  $sandbox = New-Sandbox "presets"
  Copy-SeedState $sandbox
  $root = Join-Path $sandbox "VoLum"
  $contentPath = Join-Path $root "content\volum-content.json"
  $settingsPath = Join-Path $root "volum-settings.json"

  $focusedOwner = "factory:0"
  $awayOwner = "factory:5"
  $focusedPreset = "preset_e2e_focused"
  $awayPreset = "preset_e2e_away"

  $reg = Read-Json $contentPath
  if (-not $reg) { throw "Seed library has no volum-content.json; nothing to hang a preset bank on." }
  if (-not $reg.presetBanks) {
    $reg | Add-Member -NotePropertyName presetBanks -NotePropertyValue ([pscustomobject]@{}) -Force
  }
  # A bank entry needs an id to be kept by the registry reader; `settings` is left
  # empty so the preset simply means "factory defaults", which is enough to be
  # found by id.
  $reg.presetBanks | Add-Member -NotePropertyName $focusedOwner -NotePropertyValue `
  @([pscustomobject]@{ id = $focusedPreset; name = "E2E Focused"; settings = [pscustomobject]@{} }) -Force
  $reg.presetBanks | Add-Member -NotePropertyName $awayOwner -NotePropertyValue `
  @([pscustomobject]@{ id = $awayPreset; name = "E2E Away"; settings = [pscustomobject]@{} }) -Force
  $reg | ConvertTo-Json -Depth 60 | Set-Content $contentPath -Encoding UTF8

  $settings = Read-Json $settingsPath
  if (-not $settings) { throw "Seed library has no volum-settings.json." }
  # Focus a factory amp, not a custom one, so the owner key is predictable.
  $settings | Add-Member -NotePropertyName volumCustomMainId -NotePropertyValue "" -Force
  $settings | Add-Member -NotePropertyName lastAmpIdx -NotePropertyValue 0 -Force
  $settings | Add-Member -NotePropertyName volumActivePresetId -NotePropertyValue $focusedPreset -Force
  $settings | Add-Member -NotePropertyName volumActivePresetIdByOwner -NotePropertyValue ([pscustomobject]@{
      $focusedOwner = $focusedPreset
      $awayOwner    = $awayPreset
    }) -Force
  $settings | ConvertTo-Json -Depth 60 | Set-Content $settingsPath -Encoding UTF8
  $writtenBefore = (Get-Item $settingsPath).LastWriteTimeUtc

  $run = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "app opened a window" $run.started
  Assert-True "app closed gracefully" $run.graceful

  # Without this the rest is vacuous: if the app never rewrote the file, the seeded
  # keys would still be sitting there and every assertion below would pass against
  # a build that cannot read them.
  Assert-True "settings rewritten on shutdown" ((Get-Item $settingsPath).LastWriteTimeUtc -ne $writtenBefore)

  $after = Read-Json $settingsPath
  Assert-True "settings still parse" ($null -ne $after)
  if ($after) {
    Assert-True "per-amp preset map written back" ($null -ne $after.volumActivePresetIdByOwner)
    Assert-Equal "focused amp keeps its preset" $focusedPreset $after.volumActivePresetIdByOwner.$focusedOwner
    # The regression itself: an amp that was not in focus for the whole session.
    Assert-Equal "amp never visited keeps its preset" $awayPreset $after.volumActivePresetIdByOwner.$awayOwner
    # The 1.2.0 key stays truthful for the focused amp, so an older build reading
    # this file behaves exactly as it did before.
    Assert-Equal "single-id key still names the focused amp's preset" $focusedPreset $after.volumActivePresetId
  }
  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
}

# --------------------------------------------------------------------------
# Scenario: unreadable library must not brick the app
# --------------------------------------------------------------------------
function Test-Corrupt {
  Write-Host "`n[corrupt] truncated content registry" -ForegroundColor Cyan
  $sandbox = New-Sandbox "corrupt"
  Write-SandboxAudioConfig $sandbox
  $root = Join-Path $sandbox "VoLum"
  New-Item -ItemType Directory -Path (Join-Path $root "content") -Force | Out-Null
  '{ "schemaVersion": 3, "customAmps": [ { "id": "amp_trunc"' |
    Set-Content (Join-Path $root "content\volum-content.json") -Encoding UTF8

  # The recovery is announced in a message box over the open window. It used to come
  # up alone from OnUIOpen, before the window was shown.
  $run = Invoke-VoLumRun -SandboxRoot $sandbox -AcknowledgeNotice "^VoLum: Could not read the library"
  Assert-Equal "recovery notice shown once" 1 @($run.notices).Count
  Assert-Equal "recovery notice waits for the window" 0 $run.noticesBeforeWindow
  Assert-True "recovery notice names the .bak" (@($run.notices | Where-Object { $_ -match "volum-content\.json\.bak" }).Count -eq 1) `
    ("notices: " + ($run.notices -join " | "))
  Assert-True "app still opens with an unreadable library" $run.started
  Assert-True "app closed gracefully" $run.graceful
  Assert-True "unreadable library moved aside as .bak" (Test-Path (Join-Path $root "content\volum-content.json.bak"))
  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
}

# --------------------------------------------------------------------------
# Scenario: settings.ini names a sample rate the device cannot open
#
# Reachable from an ordinary file: settings.ini records whatever rate was in use at
# the last quit, and the next session may be on a different interface - or on the
# same one after its control panel was changed. Before 1.2.1 the open failed, the
# failure was reported through a MessageBox posted to a window that did not exist
# yet, and the app came up with no audio and no explanation.
# --------------------------------------------------------------------------
function Test-SampleRate {
  Write-Host "`n[samplerate] settings.ini names a rate the device does not offer" -ForegroundColor Cyan
  $sandbox = New-Sandbox "samplerate"
  $root = Join-Path $sandbox "VoLum"
  $ini = Join-Path $root "settings.ini"

  # DirectSound with the default devices, so this runs the same way on any Windows
  # machine instead of depending on which interface happens to be plugged in. 12345 Hz
  # is not in RtAudio's SAMPLE_RATES table, so no device can report it as supported.
  @(
    "[audio]",
    "driver=0",
    "indev=Default Device",
    "outdev=Default Device",
    "in1=1",
    "out1=1",
    "out2=2",
    "buffer=512",
    "sr=12345"
  ) | Set-Content $ini -Encoding ASCII

  $run = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "app opens despite an unopenable stored rate" $run.started
  Assert-True "app closed gracefully" $run.graceful

  # The correction needs a device to be corrected against. When no driver on this
  # machine can open a stream at all, VoLum logs no "stream open" line and there is
  # nothing to assert - report that rather than passing or failing on nothing.
  $log = Join-Path $root "volum.log"
  $opened = if (Test-Path $log) { (Get-Content $log -Raw) -match 'stream open: (\d+) Hz' } else { $false }
  if (-not $opened) {
    Write-Host "  SKIP  no audio device opened a stream on this machine" -ForegroundColor Yellow
    if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
    return
  }
  $openedRate = [int]$Matches[1]

  $after = Get-Content $ini -Raw
  $rate = if ($after -match '(?m)^sr=(\d+)') { [int]$Matches[1] } else { 0 }
  Assert-True "stream opened at a real rate, not the stored one" ($openedRate -ne 12345) "opened at $openedRate"
  Assert-Equal "settings.ini records the rate the driver opened" $openedRate $rate

  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
}

# --------------------------------------------------------------------------
# Scenario: PLAY "Add this sound" on an unsaved sound, cancelled and then saved
#
# Reported on 1.3.0: with PLAY empty and the Default sound, Add opened the name
# dialog and Cancel still created a preset (sometimes a PLAY slot too); a few
# rounds left "New Preset", "New Preset 2", ... behind. Cancel / Esc / a click
# outside must write nothing; Save must create one preset and one PLAY slot.
#
# Input goes to VoLum's plugin window as window messages, not through the cursor
# and the foreground window: it runs the real iPlug WndProc -> IGraphics -> control
# path, and it works on a locked desktop, where synthetic clicks land on the lock
# screen. Canvas coordinates are the 900x600 layout (dialog 420x188 centred; see
# VoLumNameDialog.h BoxRect).
# --------------------------------------------------------------------------
if (-not ([System.Management.Automation.PSTypeName]'VoLumE2eUi').Type) {
  Add-Type @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class VoLumE2eUi {
  delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr p, EnumProc f, IntPtr l);
  [DllImport("user32.dll")] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] static extern uint MapVirtualKey(uint code, uint type);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc f, IntPtr l);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr h, uint cmd);
  [DllImport("user32.dll")] static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr h);
  [DllImport("user32.dll")] static extern bool AttachThreadInput(uint from, uint to, bool attach);
  [DllImport("user32.dll")] static extern bool GetKeyboardState(byte[] s);
  [DllImport("user32.dll")] static extern bool SetKeyboardState(byte[] s);
  [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
  [DllImport("user32.dll", EntryPoint = "SendMessageW", CharSet = CharSet.Unicode)]
  static extern IntPtr SendText(IntPtr h, uint msg, IntPtr w, StringBuilder l);
  [DllImport("winmm.dll", EntryPoint = "PlaySoundW", CharSet = CharSet.Unicode)]
  static extern bool PlaySoundW(string pszSound, IntPtr hmod, uint fdwSound);
  [StructLayout(LayoutKind.Sequential)] struct RECT { public int Left, Top, Right, Bottom; }

  // SND_ASYNC (0x1) | SND_NODEFAULT (0x2) | SND_LOOP (0x8) | SND_FILENAME (0x20000)
  public static bool PlayWavLoop(string path) { return PlaySoundW(path, IntPtr.Zero, 0x2000B); }
  public static void StopWav() { PlaySoundW(null, IntPtr.Zero, 0); }

  // Visible owned dialog boxes of a process: its MessageBoxes. VoLum's main window
  // is an unowned #32770, so it never matches.
  public static IntPtr[] OwnedDialogs(int pid) {
    var found = new System.Collections.Generic.List<IntPtr>();
    EnumWindows((h, l) => {
      uint p; GetWindowThreadProcessId(h, out p);
      if (p != (uint)pid || !IsWindowVisible(h) || GetWindow(h, 4) == IntPtr.Zero) return true;
      var c = new StringBuilder(64);
      GetClassName(h, c, 64);
      if (c.ToString() == "#32770") found.Add(h);
      return true;
    }, IntPtr.Zero);
    return found.ToArray();
  }
  static string TextOf(IntPtr h) {
    var s = new StringBuilder(1024);
    SendText(h, 0x000D, (IntPtr)s.Capacity, s); // WM_GETTEXT
    return s.ToString();
  }
  // "Caption: body" of a MessageBox.
  public static string DialogText(IntPtr box) {
    var body = new StringBuilder();
    EnumChildWindows(box, (h, l) => {
      var c = new StringBuilder(64);
      GetClassName(h, c, 64);
      if (c.ToString() == "Static") body.Append(TextOf(h));
      return true;
    }, IntPtr.Zero);
    return TextOf(box) + ": " + body.ToString().Trim();
  }
  // WM_COMMAND with the button's own id: a lone OK button in a MessageBox is
  // IDCANCEL, not IDOK. Works without input, so also on a locked desktop.
  public static void PressOk(IntPtr box) {
    IntPtr button = IntPtr.Zero;
    EnumChildWindows(box, (h, l) => {
      var c = new StringBuilder(64);
      GetClassName(h, c, 64);
      if (c.ToString() != "Button") return true;
      button = h;
      return false;
    }, IntPtr.Zero);
    if (button != IntPtr.Zero) PostMessage(box, 0x0111, (IntPtr)GetDlgCtrlID(button), button);
  }

  public static IntPtr PlugWindow(IntPtr main) {
    IntPtr found = IntPtr.Zero;
    EnumChildWindows(main, (h, l) => {
      var c = new StringBuilder(64);
      GetClassName(h, c, 64);
      if (c.ToString() != "IPlugWndClass") return true;
      found = h;
      return false;
    }, IntPtr.Zero);
    return found;
  }
  // Canvas pixels, scaled to the actual client size.
  public static void Click(IntPtr plug, int cx, int cy) {
    RECT r; GetClientRect(plug, out r);
    double s = (r.Right - r.Left) / 900.0;
    int x = (int)Math.Round(cx * s), y = (int)Math.Round(cy * s);
    IntPtr at = (IntPtr)((y << 16) | (x & 0xFFFF));
    SendMessage(plug, 0x0200, IntPtr.Zero, at);     // WM_MOUSEMOVE
    SendMessage(plug, 0x0201, (IntPtr)1, at);       // WM_LBUTTONDOWN, MK_LBUTTON
    SendMessage(plug, 0x0202, IntPtr.Zero, at);     // WM_LBUTTONUP
  }
  public static void DoubleClick(IntPtr plug, int cx, int cy) {
    Click(plug, cx, cy);
    RECT r; GetClientRect(plug, out r);
    double s = (r.Right - r.Left) / 900.0;
    int x = (int)Math.Round(cx * s), y = (int)Math.Round(cy * s);
    IntPtr at = (IntPtr)((y << 16) | (x & 0xFFFF));
    SendMessage(plug, 0x0203, (IntPtr)1, at);       // WM_LBUTTONDBLCLK, MK_LBUTTON
    SendMessage(plug, 0x0202, IntPtr.Zero, at);     // WM_LBUTTONUP
  }
  public static void MouseDown(IntPtr plug, int cx, int cy) {
    RECT r; GetClientRect(plug, out r);
    double s = (r.Right - r.Left) / 900.0;
    int x = (int)Math.Round(cx * s), y = (int)Math.Round(cy * s);
    IntPtr at = (IntPtr)((y << 16) | (x & 0xFFFF));
    SendMessage(plug, 0x0200, IntPtr.Zero, at);     // WM_MOUSEMOVE
    SendMessage(plug, 0x0201, (IntPtr)1, at);       // WM_LBUTTONDOWN, MK_LBUTTON
  }
  public static void MouseMove(IntPtr plug, int cx, int cy, bool leftDown) {
    RECT r; GetClientRect(plug, out r);
    double s = (r.Right - r.Left) / 900.0;
    int x = (int)Math.Round(cx * s), y = (int)Math.Round(cy * s);
    IntPtr at = (IntPtr)((y << 16) | (x & 0xFFFF));
    SendMessage(plug, 0x0200, leftDown ? (IntPtr)1 : IntPtr.Zero, at);
  }
  public static void MouseUp(IntPtr plug, int cx, int cy) {
    RECT r; GetClientRect(plug, out r);
    double s = (r.Right - r.Left) / 900.0;
    int x = (int)Math.Round(cx * s), y = (int)Math.Round(cy * s);
    IntPtr at = (IntPtr)((y << 16) | (x & 0xFFFF));
    SendMessage(plug, 0x0202, IntPtr.Zero, at);     // WM_LBUTTONUP
  }
  // iPlug derives the character from WM_KEYDOWN via ToAscii on the app thread's own
  // keyboard state, which a message cannot carry: Shift is never down, so text is
  // lowercase.
  public static void Key(IntPtr plug, int vk) {
    long scan = MapVirtualKey((uint)vk, 0);
    SendMessage(plug, 0x0100, (IntPtr)vk, (IntPtr)(1 | (scan << 16)));                   // WM_KEYDOWN
    SendMessage(plug, 0x0101, (IntPtr)vk, (IntPtr)(1 | (scan << 16) | 0xC0000000L));     // WM_KEYUP
  }
  // iPlug reads Ctrl / Shift with GetKeyState on its own thread, so the key state is
  // shared with that thread for the stroke. Returns false when it could not be.
  public static bool KeyMod(IntPtr plug, int vk, bool shift, bool ctrl) {
    uint pid;
    uint target = GetWindowThreadProcessId(plug, out pid);
    uint self = GetCurrentThreadId();
    if (!AttachThreadInput(self, target, true)) return false;
    byte[] saved = new byte[256];
    GetKeyboardState(saved);
    byte[] state = (byte[])saved.Clone();
    if (shift) { state[0x10] = 0x80; state[0xA0] = 0x80; }
    if (ctrl) { state[0x11] = 0x80; state[0xA2] = 0x80; }
    SetKeyboardState(state);
    Key(plug, vk);
    SetKeyboardState(saved);
    AttachThreadInput(self, target, false);
    return true;
  }
  // Lowercase letters, digits and spaces.
  public static void Type(IntPtr plug, string text) {
    foreach (char c in text) Key(plug, c == ' ' ? 0x20 : (int)char.ToUpperInvariant(c));
  }
}
'@
}

function Get-PresetRows {
  param($Registry)
  $rows = @()
  if ($Registry -and $Registry.presetBanks) {
    foreach ($bank in $Registry.presetBanks.PSObject.Properties) {
      foreach ($pr in @($bank.Value)) { $rows += [pscustomobject]@{ owner = $bank.Name; id = $pr.id; name = $pr.name } }
    }
  }
  return , $rows
}

function Get-MidiMapRows {
  param($Registry)
  if ($Registry -and $Registry.midiSoundMap) { return , @($Registry.midiSoundMap) }
  return , @()
}

function Test-SaveDialog {
  Write-Host "`n[savedialog] PLAY Add this sound: Cancel writes nothing, Save adds one Sound" -ForegroundColor Cyan
  $sandbox = New-Sandbox "savedialog"
  $root = Join-Path $sandbox "VoLum"
  Write-SandboxAudioConfig $sandbox
  $contentPath = Join-Path $root "content\volum-content.json"
  $settingsPath = Join-Path $root "volum-settings.json"
  $logPath = Join-Path $root "volum.log"

  # First launch writes a real settings file and pre-fills PLAY; the second opens
  # straight into PLAY on factory amp 0 with no preset selected (the Default sound)
  # and an empty board, which a player gets by clearing every switch.
  $first = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "first launch opened a window" $first.started
  $settings = Read-Json $settingsPath
  if (-not $settings) { Assert-True "first launch wrote volum-settings.json" $false; return }
  $content = Read-Json $contentPath
  if (-not $content) { Assert-True "first launch wrote volum-content.json" $false; return }
  $content | Add-Member -NotePropertyName midiSoundMap -NotePropertyValue @() -Force
  $content | ConvertTo-Json -Depth 60 | Set-Content $contentPath -Encoding UTF8
  $settings | Add-Member -NotePropertyName volumUiMode -NotePropertyValue "play" -Force
  $settings | Add-Member -NotePropertyName volumCustomMainId -NotePropertyValue "" -Force
  $settings | Add-Member -NotePropertyName volumActivePresetId -NotePropertyValue "" -Force
  $settings | Add-Member -NotePropertyName volumActivePresetIdByOwner -NotePropertyValue ([pscustomobject]@{}) -Force
  $settings | ConvertTo-Json -Depth 60 | Set-Content $settingsPath -Encoding UTF8
  $presetsBefore = (Get-PresetRows (Read-Json $contentPath)).Count
  $mapBefore = (Get-MidiMapRows (Read-Json $contentPath)).Count
  Assert-Equal "PLAY board emptied before the Add run" 0 $mapBefore
  Remove-Item $logPath -Force -ErrorAction SilentlyContinue

  $addSound = @(450, 324)   # PLAY empty board: "+ Add this sound"
  $cancel = @(351, 351)     # dialog Cancel button
  $outside = @(450, 150)    # scrim above the dialog box

  $run = Invoke-VoLumRun -SandboxRoot $sandbox -SettleSec 7 -Drive {
    param($proc)
    $h = [VoLumE2eUi]::PlugWindow($proc.MainWindowHandle)
    if ($h -eq [IntPtr]::Zero) { throw "no IPlugWndClass child under the main window" }
    $open = { [VoLumE2eUi]::Click($h, $addSound[0], $addSound[1]); Start-Sleep -Milliseconds 400 }
    for ($i = 0; $i -lt 5; $i++) {
      & $open
      [VoLumE2eUi]::Click($h, $cancel[0], $cancel[1]); Start-Sleep -Milliseconds 400
    }
    & $open
    [VoLumE2eUi]::Key($h, 0x1B); Start-Sleep -Milliseconds 400
    & $open
    [VoLumE2eUi]::Click($h, $outside[0], $outside[1]); Start-Sleep -Milliseconds 400
    $afterCancels = Read-Json $contentPath

    # Save through the keyboard route: the seed is selected, typing replaces it,
    # Ctrl+Backspace takes the last word back off, Enter commits (trailing space trimmed).
    & $open
    [VoLumE2eUi]::Type($h, "e2e lead x"); Start-Sleep -Milliseconds 200
    $ctrlShared = [VoLumE2eUi]::KeyMod($h, 0x08, $false, $true); Start-Sleep -Milliseconds 200
    [VoLumE2eUi]::Key($h, 0x0D); Start-Sleep -Milliseconds 1000
    return @{ afterCancels = $afterCancels; ctrlShared = $ctrlShared }
  }
  Assert-True "app opened a window" $run.started
  Assert-True "app closed gracefully" $run.graceful

  $log = if (Test-Path $logPath) { Get-Content $logPath -Raw } else { "" }
  $opens = ([regex]::Matches($log, "save dialog open")).Count
  $cancels = ([regex]::Matches($log, "save dialog cancelled")).Count
  $commits = ([regex]::Matches($log, "save dialog commit")).Count
  # Positive control: without it a missed click would pass every "nothing written"
  # check below for free.
  Assert-Equal "Add opened the name dialog 8 times" 8 $opens
  Assert-Equal "Cancel x5, Esc and outside click each cancelled" 7 $cancels
  Assert-Equal "exactly one commit (Enter)" 1 $commits

  $mid = if ($run.drive) { $run.drive.afterCancels } else { $null }
  Assert-Equal "no preset written by 7 cancelled dialogs" $presetsBefore (Get-PresetRows $mid).Count
  Assert-Equal "no PLAY slot written by 7 cancelled dialogs" $mapBefore (Get-MidiMapRows $mid).Count

  $after = Read-Json $contentPath
  $rows = Get-PresetRows $after
  Assert-Equal "Save created exactly one preset" ($presetsBefore + 1) $rows.Count
  $saved = @($rows | Where-Object { $_.name -ceq "e2e lead" })[0]
  Assert-True "Ctrl reached VoLum for Ctrl+Backspace" ($run.drive -and $run.drive.ctrlShared)
  Assert-True "preset carries the typed name, last word removed by Ctrl+Backspace" ($null -ne $saved) ("names: " + (($rows | ForEach-Object { $_.name }) -join ", "))
  $map = Get-MidiMapRows $after
  Assert-Equal "Save added exactly one PLAY slot" ($mapBefore + 1) $map.Count
  if ($saved -and $map.Count -ge 1) {
    Assert-True "the PLAY slot is the saved preset" (@($map | Where-Object { $_.presetId -eq $saved.id }).Count -eq 1)
  }

  # BUILD: Ctrl+S opens the dialog from PRE and POST, also once a knob is selected
  # there (a clicked PRE knob, a POST knob picked with Enter). A selected knob used to
  # take every key and drop the ones it did not use, Ctrl+S among them.
  Write-Host "  [savedialog] BUILD Ctrl+S from PRE / POST, with and without a selected knob" -ForegroundColor Cyan
  $settings = Read-Json $settingsPath
  $settings | Add-Member -NotePropertyName volumUiMode -NotePropertyValue "build" -Force
  $settings | ConvertTo-Json -Depth 60 | Set-Content $settingsPath -Encoding UTF8
  Remove-Item $logPath -Force -ErrorAction SilentlyContinue
  $preKnob = @(388, 485)   # COMP INPUT, the first knob of the PRE focus that key 1 lands on
  $build = Invoke-VoLumRun -SandboxRoot $sandbox -SettleSec 7 -Drive {
    param($proc)
    $h = [VoLumE2eUi]::PlugWindow($proc.MainWindowHandle)
    if ($h -eq [IntPtr]::Zero) { throw "no IPlugWndClass child under the main window" }
    $save = {
      if (-not [VoLumE2eUi]::KeyMod($h, 0x53, $false, $true)) { $script:ctrlNotShared = $true }
      Start-Sleep -Milliseconds 400
      [VoLumE2eUi]::Key($h, 0x1B); Start-Sleep -Milliseconds 300
    }
    $script:ctrlNotShared = $false
    [VoLumE2eUi]::Key($h, 0x31); Start-Sleep -Milliseconds 300   # 1 = PRE
    & $save
    [VoLumE2eUi]::Click($h, $preKnob[0], $preKnob[1]); Start-Sleep -Milliseconds 300
    & $save
    [VoLumE2eUi]::Key($h, 0x33); Start-Sleep -Milliseconds 300   # 3 = POST
    & $save
    [VoLumE2eUi]::Key($h, 0x0D); Start-Sleep -Milliseconds 300   # Enter selects the POST knob
    & $save
    return @{ ctrlShared = -not $script:ctrlNotShared }
  }
  Assert-True "BUILD run opened a window" $build.started
  Assert-True "BUILD run closed gracefully" $build.graceful
  Assert-True "Ctrl reached VoLum (AttachThreadInput)" ($build.drive -and $build.drive.ctrlShared)
  $log = if (Test-Path $logPath) { Get-Content $logPath -Raw } else { "" }
  Assert-Equal "Ctrl+S opened the dialog from PRE, PRE knob, POST, POST knob" 4 ([regex]::Matches($log, "save dialog open")).Count
  Assert-Equal "each BUILD dialog cancelled with Esc" 4 ([regex]::Matches($log, "save dialog cancelled")).Count
  Assert-Equal "cancelled BUILD dialogs wrote no preset" $rows.Count (Get-PresetRows (Read-Json $contentPath)).Count
  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }

  # A dirty Factory Sound on the LIVE switch used to be overwritten: Save As from
  # Add this sound retargeted that switch onto the new User copy, so finish() saw
  # it assigned and added nothing. SaveOrigin::AddSound leaves the Factory row alone.
  Write-Host "  [savedialog] Add this sound on a tweaked Factory switch adds a new switch" -ForegroundColor Cyan
  $sandbox = New-Sandbox "savedialog-factory"
  $root = Join-Path $sandbox "VoLum"
  Write-SandboxAudioConfig $sandbox
  $contentPath = Join-Path $root "content\volum-content.json"
  $settingsPath = Join-Path $root "volum-settings.json"
  $logPath = Join-Path $root "volum.log"

  $first = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "Factory case: first launch opened a window" $first.started
  $content = Read-Json $contentPath
  if (-not $content) { Assert-True "Factory case: first launch wrote volum-content.json" $false; return }
  $content | Add-Member -NotePropertyName midiSoundMap -NotePropertyValue @(
    [pscustomobject]@{ slot = 0; ampId = "factory:0"; presetId = "factory:0:v1" }
  ) -Force
  $content | ConvertTo-Json -Depth 60 | Set-Content $contentPath -Encoding UTF8

  $settings = Read-Json $settingsPath
  if (-not $settings) { Assert-True "Factory case: first launch wrote volum-settings.json" $false; return }
  $settings | Add-Member -NotePropertyName volumUiMode -NotePropertyValue "build" -Force
  $settings | Add-Member -NotePropertyName volumCustomMainId -NotePropertyValue "" -Force
  $settings | Add-Member -NotePropertyName lastAmpIdx -NotePropertyValue 0 -Force
  $settings | Add-Member -NotePropertyName lastPlaySlot -NotePropertyValue 0 -Force
  $settings | Add-Member -NotePropertyName volumActivePresetId -NotePropertyValue "factory:0:v1" -Force
  $settings | Add-Member -NotePropertyName volumActivePresetIdByOwner -NotePropertyValue ([pscustomobject]@{
      "factory:0" = "factory:0:v1"
    }) -Force
  $settings | ConvertTo-Json -Depth 60 | Set-Content $settingsPath -Encoding UTF8

  $presetsBefore = (Get-PresetRows (Read-Json $contentPath)).Count
  $mapBefore = Get-MidiMapRows (Read-Json $contentPath)
  Assert-equal "Factory case: seeded one PLAY row" 1 $mapBefore.Count
  Remove-Item $logPath -Force -ErrorAction SilentlyContinue

  # One-slot rail: Add sits under the thumb (VoLumPlaySurface AddRect), centre ~803,161.
  $railAdd = @(803, 161)
  $preKnob = @(388, 485)   # COMP INPUT under PRE focus (same as BUILD Ctrl+S case)
  $named = "factory add sound"
  $factory = Invoke-VoLumRun -SandboxRoot $sandbox -SettleSec 7 -Drive {
    param($proc)
    $h = [VoLumE2eUi]::PlugWindow($proc.MainWindowHandle)
    if ($h -eq [IntPtr]::Zero) { throw "no IPlugWndClass child under the main window" }
    # Tweak the live Factory Sound so Add this sound must Save As first.
    [VoLumE2eUi]::Key($h, 0x31); Start-Sleep -Milliseconds 300   # 1 = PRE
    [VoLumE2eUi]::Click($h, $preKnob[0], $preKnob[1]); Start-Sleep -Milliseconds 300
    for ($i = 0; $i -lt 4; $i++) { [VoLumE2eUi]::Key($h, 0x26); Start-Sleep -Milliseconds 80 }  # Up
    [VoLumE2eUi]::Key($h, 0x50); Start-Sleep -Milliseconds 500   # P = PLAY
    [VoLumE2eUi]::Click($h, $railAdd[0], $railAdd[1]); Start-Sleep -Milliseconds 400
    [VoLumE2eUi]::Type($h, $named); Start-Sleep -Milliseconds 200
    [VoLumE2eUi]::Key($h, 0x0D); Start-Sleep -Milliseconds 1000
  }
  Assert-True "Factory case: app opened a window" $factory.started
  Assert-True "Factory case: app closed gracefully" $factory.graceful

  $log = if (Test-Path $logPath) { Get-Content $logPath -Raw } else { "" }
  # Positive control: the sound was dirty (dialog opened) and the click hit Add.
  Assert-equal "Factory case: dirty Add opened the name dialog once" 1 ([regex]::Matches($log, "save dialog open")).Count
  Assert-equal "Factory case: exactly one save dialog commit" 1 ([regex]::Matches($log, "save dialog commit")).Count

  $after = Read-Json $contentPath
  $presetRows = Get-PresetRows $after
  Assert-equal "Factory case: exactly one User preset created" ($presetsBefore + 1) $presetRows.Count
  $saved = @($presetRows | Where-Object { $_.name -ceq $named })[0]
  Assert-True "Factory case: preset carries the typed name" ($null -ne $saved) `
    ("names: " + (($presetRows | ForEach-Object { $_.name }) -join ", "))

  $map = Get-MidiMapRows $after
  Assert-equal "Factory case: map gained exactly one row" 2 $map.Count
  $slot0 = @($map | Where-Object { [int]$_.slot -eq 0 })[0]
  Assert-True "Factory case: slot 0 still present" ($null -ne $slot0)
  if ($slot0) {
    Assert-equal "Factory case: slot 0 amp stays Factory" "factory:0" $slot0.ampId
    Assert-equal "Factory case: slot 0 preset stays Factory Sound" "factory:0:v1" $slot0.presetId
  }
  if ($saved) {
    $newRow = @($map | Where-Object { $_.presetId -eq $saved.id })[0]
    Assert-True "Factory case: new map row points at the saved User preset" ($null -ne $newRow) `
      ("map: " + (($map | ForEach-Object { "{0}:{1}:{2}" -f $_.slot, $_.ampId, $_.presetId }) -join " | "))
  }
  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }

  # The LIVE marker stays set through BUILD, so only a save started in PLAY on the
  # switch's own Sound may repoint that switch.
  Write-Host "  [savedialog] BUILD Ctrl+S on a switch-assigned preset leaves PLAY alone" -ForegroundColor Cyan
  $build = Invoke-SaveOnLiveSwitch -Label "BUILD save case" -SandboxName "savedialog-build" -Named "build save copy"
  if ($build) {
    $slot0 = $build.slot0
    if ($slot0) {
      Assert-Equal "BUILD save case: slot 0 amp unchanged" "factory:0" $slot0.ampId
      Assert-Equal "BUILD save case: slot 0 still the Factory Sound" "factory:0:v1" $slot0.presetId
    }
  }

  Write-Host "  [savedialog] PLAY Ctrl+S on a tweaked Factory switch moves that switch" -ForegroundColor Cyan
  $play = Invoke-SaveOnLiveSwitch -Label "PLAY save case" -SandboxName "savedialog-play" -Named "play save copy" -TweakThenPlay
  if ($play) {
    $slot0 = $play.slot0
    if ($slot0 -and $play.saved) {
      Assert-Equal "PLAY save case: slot 0 amp unchanged" "factory:0" $slot0.ampId
      Assert-Equal "PLAY save case: slot 0 now holds the saved preset" $play.saved.id $slot0.presetId
    }
  }
}

# One Ctrl+S save with the Factory Sound of amp 0 live on PLAY switch 0. Starts in
# BUILD; -TweakThenPlay turns a PRE knob and presses P first, so the prompt opens in
# PLAY on a dirty Factory Sound. Asserts the save happened and the map kept one row;
# returns slot 0 and the saved preset row for the caller's verdict on the switch.
function Invoke-SaveOnLiveSwitch {
  param([string]$Label, [string]$SandboxName, [string]$Named, [switch]$TweakThenPlay)
  $sandbox = New-Sandbox $SandboxName
  $root = Join-Path $sandbox "VoLum"
  Write-SandboxAudioConfig $sandbox
  $contentPath = Join-Path $root "content\volum-content.json"
  $settingsPath = Join-Path $root "volum-settings.json"
  $logPath = Join-Path $root "volum.log"

  $first = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "${Label}: first launch opened a window" $first.started
  $content = Read-Json $contentPath
  if (-not $content) { Assert-True "${Label}: first launch wrote volum-content.json" $false; return $null }
  $content | Add-Member -NotePropertyName midiSoundMap -NotePropertyValue @(
    [pscustomobject]@{ slot = 0; ampId = "factory:0"; presetId = "factory:0:v1" }
  ) -Force
  $content | ConvertTo-Json -Depth 60 | Set-Content $contentPath -Encoding UTF8

  $settings = Read-Json $settingsPath
  if (-not $settings) { Assert-True "${Label}: first launch wrote volum-settings.json" $false; return $null }
  $settings | Add-Member -NotePropertyName volumUiMode -NotePropertyValue "build" -Force
  $settings | Add-Member -NotePropertyName volumCustomMainId -NotePropertyValue "" -Force
  $settings | Add-Member -NotePropertyName lastAmpIdx -NotePropertyValue 0 -Force
  $settings | Add-Member -NotePropertyName lastPlaySlot -NotePropertyValue 0 -Force
  $settings | Add-Member -NotePropertyName volumActivePresetId -NotePropertyValue "factory:0:v1" -Force
  $settings | Add-Member -NotePropertyName volumActivePresetIdByOwner -NotePropertyValue ([pscustomobject]@{
      "factory:0" = "factory:0:v1"
    }) -Force
  $settings | ConvertTo-Json -Depth 60 | Set-Content $settingsPath -Encoding UTF8

  $presetsBefore = (Get-PresetRows (Read-Json $contentPath)).Count
  Remove-Item $logPath -Force -ErrorAction SilentlyContinue
  $preKnob = @(388, 485)   # COMP INPUT under PRE focus
  $tweak = [bool]$TweakThenPlay
  $run = Invoke-VoLumRun -SandboxRoot $sandbox -SettleSec 7 -Drive {
    param($proc)
    $h = [VoLumE2eUi]::PlugWindow($proc.MainWindowHandle)
    if ($h -eq [IntPtr]::Zero) { throw "no IPlugWndClass child under the main window" }
    if ($tweak) {
      [VoLumE2eUi]::Key($h, 0x31); Start-Sleep -Milliseconds 300   # 1 = PRE
      [VoLumE2eUi]::Click($h, $preKnob[0], $preKnob[1]); Start-Sleep -Milliseconds 300
      for ($i = 0; $i -lt 4; $i++) { [VoLumE2eUi]::Key($h, 0x26); Start-Sleep -Milliseconds 80 }  # Up
      [VoLumE2eUi]::Key($h, 0x50); Start-Sleep -Milliseconds 500   # P = PLAY
    }
    $ctrlShared = [VoLumE2eUi]::KeyMod($h, 0x53, $false, $true); Start-Sleep -Milliseconds 400   # Ctrl+S
    [VoLumE2eUi]::Type($h, $Named); Start-Sleep -Milliseconds 200
    [VoLumE2eUi]::Key($h, 0x0D); Start-Sleep -Milliseconds 1000
    return @{ ctrlShared = $ctrlShared }
  }
  Assert-True "${Label}: app opened a window" $run.started
  Assert-True "${Label}: app closed gracefully" $run.graceful
  Assert-True "${Label}: Ctrl reached VoLum" ($run.drive -and $run.drive.ctrlShared)

  $log = if (Test-Path $logPath) { Get-Content $logPath -Raw } else { "" }
  # Positive control: the save really happened, so the map verdict is not free.
  Assert-Equal "${Label}: Ctrl+S opened the name dialog once" 1 ([regex]::Matches($log, "save dialog open")).Count
  Assert-Equal "${Label}: exactly one save dialog commit" 1 ([regex]::Matches($log, "save dialog commit")).Count
  $after = Read-Json $contentPath
  $presetRows = Get-PresetRows $after
  Assert-Equal "${Label}: exactly one User preset created" ($presetsBefore + 1) $presetRows.Count
  $saved = @($presetRows | Where-Object { $_.name -ceq $Named })[0]
  Assert-True "${Label}: preset carries the typed name" ($null -ne $saved) `
    ("names: " + (($presetRows | ForEach-Object { $_.name }) -join ", "))

  $map = Get-MidiMapRows $after
  Assert-Equal "${Label}: map still has one row" 1 $map.Count
  $slot0 = @($map | Where-Object { [int]$_.slot -eq 0 })[0]
  Assert-True "${Label}: slot 0 still present" ($null -ne $slot0)
  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
  return @{ slot0 = $slot0; saved = $saved }
}

# --------------------------------------------------------------------------
# Scenario: Pack export -> import through the real Settings -> SYSTEM overlay
#
# Library A (the screenshot seed plus a Sound on the custom amp and a PLAY map)
# exports Everything, a Sounds subset and A whole amp through the overlay. Each
# Pack is imported through the overlay into a fresh, empty library B, and B's
# registry and payload files are compared with A's for exactly what that scope
# promises. Then the three verbs run against a library that already has the
# items, and a truncated Pack is refused without writing anything.
#
# The native Save / Open dialogs cannot be driven on a locked desktop, so
# VOLUM_PACK_SAVE_PATH / VOLUM_PACK_OPEN_PATH stand in for them
# (VoLumPackActions.inc.cpp); everything after the chosen path is the code the
# button runs. Canvas coordinates: the modal is 560x408 centred in 900x600
# (VoLumPackOverlay.h, VoLumPackLayout.h).
# --------------------------------------------------------------------------
$script:PackUi = @{
  gear = @(869, 22); system = @(600, 113); export = @(525, 346); import = @(718, 346)
  go = @(529, 473); cancel = @(371, 473)
  scopeSounds = @(250, 174); scopeAmp = @(250, 198)
  exportRow0 = 227 # centre of the first export tick row; rows are 20 px apart
  verbOverwrite = @(272, 397); verbAdd = @(447, 397); verbReset = @(622, 397)
  alsoSettings = @(300, 441)
}

function Invoke-PackClick {
  param([IntPtr]$Plug, $At, [int]$SleepMs = 450)
  [VoLumE2eUi]::Click($Plug, $At[0], $At[1])
  Start-Sleep -Milliseconds $SleepMs
}

# VoLum paints itself into <CaptureDir>\<stem>.bmp (VoLumSelfCapture.h), which
# works on a locked workstation. Only with -ShotsDir.
function Save-PackShot {
  param([string]$CaptureDir, [string]$Name)
  if (-not $ShotsDir) { return }
  $stem = "e2e-" + [DateTime]::UtcNow.Ticks
  $done = Join-Path $CaptureDir "done.txt"
  Remove-Item $done -Force -ErrorAction SilentlyContinue
  [IO.File]::WriteAllText((Join-Path $CaptureDir "request.txt"), $stem)
  $until = (Get-Date).AddSeconds(8)
  $landed = $false
  while ((Get-Date) -lt $until) {
    if ((Test-Path $done) -and ((Get-Content $done -Raw) -like "$stem.bmp *")) { $landed = $true; break }
    Start-Sleep -Milliseconds 100
  }
  if (-not $landed) { Write-Host ("  shot {0} did not land" -f $Name) -ForegroundColor Yellow; return }
  Add-Type -AssemblyName System.Drawing
  New-Item -ItemType Directory -Path $ShotsDir -Force | Out-Null
  $bmp = Join-Path $CaptureDir "$stem.bmp"
  $img = [System.Drawing.Image]::FromFile($bmp)
  try { $img.Save((Join-Path $ShotsDir "$Name.png"), [System.Drawing.Imaging.ImageFormat]::Png) }
  finally { $img.Dispose() }
  Remove-Item $bmp -Force -ErrorAction SilentlyContinue
}

function Read-PackArchive {
  param([string]$Path)
  Add-Type -AssemblyName System.IO.Compression.FileSystem
  $zip = [IO.Compression.ZipFile]::OpenRead($Path)
  try {
    $out = @{ names = @($zip.Entries | ForEach-Object { $_.FullName }) }
    foreach ($n in @("manifest.json", "library.json", "settings.json")) {
      $e = $zip.GetEntry($n)
      if ($e) {
        $r = New-Object IO.StreamReader($e.Open(), [Text.Encoding]::UTF8)
        $out[$n] = $r.ReadToEnd()
        $r.Close()
      }
    }
    return $out
  }
  finally { $zip.Dispose() }
}

function ConvertTo-Canon { param($Value) return ($Value | ConvertTo-Json -Depth 40 -Compress) }

function Get-PresetIndex {
  param($Registry)
  $ix = @{}
  if ($Registry -and $Registry.presetBanks) {
    foreach ($bank in $Registry.presetBanks.PSObject.Properties) {
      foreach ($pr in @($bank.Value)) {
        $ix[$pr.id] = [pscustomobject]@{ owner = $bank.Name; name = $pr.name; settings = (ConvertTo-Canon $pr.settings) }
      }
    }
  }
  return $ix
}

function Get-MapKey {
  param($Registry)
  $rows = Get-MidiMapRows $Registry
  return (@($rows | Sort-Object { [int]$_.slot } |
      ForEach-Object { "{0}:{1}:{2}" -f $_.slot, $_.ampId, $_.presetId }) -join "|")
}

function Join-Ids { param($Ids) return ((@($Ids) | Where-Object { $_ } | Sort-Object) -join ",") }

function Get-StoredFile {
  param([string]$Root, [string]$Rel)
  return (Join-Path $Root ("content\" + ($Rel -replace "/", "\")))
}

function Get-FileSha {
  param([string]$Path)
  if (-not (Test-Path -LiteralPath $Path)) { return "" }
  return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}

# B holds exactly the promised items, each identical to A's, with the same bytes
# behind every stored path.
function Assert-PackLanded {
  param([string]$Label, $SrcReg, [string]$SrcRoot, $DstReg, [string]$DstRoot,
    [string[]]$Amps = @(), [string[]]$Irs = @(), [string[]]$Pedals = @(), [string[]]$Presets = @())
  if (-not $DstReg) { Assert-True "[$Label] receiver library written" $false; return }
  $sameBytes = {
    param($rel)
    $b = Get-StoredFile $DstRoot $rel
    (Test-Path -LiteralPath $b) -and ((Get-FileSha (Get-StoredFile $SrcRoot $rel)) -eq (Get-FileSha $b))
  }
  foreach ($id in $Amps) {
    $s = @($SrcReg.customAmps | Where-Object { $_.id -eq $id })[0]
    $d = @($DstReg.customAmps | Where-Object { $_.id -eq $id })[0]
    Assert-True "[$Label] custom amp '$($s.name)' imported" ($null -ne $d)
    if (-not $d) { continue }
    Assert-Equal "[$Label] custom amp '$($s.name)' identical" (ConvertTo-Canon $s) (ConvertTo-Canon $d)
    foreach ($f in @($s.files | Where-Object { $_.storedPath })) {
      Assert-True "[$Label] capture '$($f.storedPath)' on disk with the same bytes" (& $sameBytes $f.storedPath)
    }
  }
  foreach ($kind in @(@{ key = "irLibrary"; ids = $Irs; what = "IR" }, @{ key = "customPedals"; ids = $Pedals; what = "pedal" })) {
    foreach ($id in $kind.ids) {
      $s = @($SrcReg.($kind.key) | Where-Object { $_.id -eq $id })[0]
      $d = @($DstReg.($kind.key) | Where-Object { $_.id -eq $id })[0]
      Assert-True "[$Label] $($kind.what) '$($s.name)' imported" ($null -ne $d)
      if (-not $d) { continue }
      Assert-Equal "[$Label] $($kind.what) '$($s.name)' identical" (ConvertTo-Canon $s) (ConvertTo-Canon $d)
      Assert-True "[$Label] $($kind.what) file '$($s.path)' on disk with the same bytes" (& $sameBytes $s.path)
    }
  }
  $si = Get-PresetIndex $SrcReg
  $di = Get-PresetIndex $DstReg
  foreach ($id in $Presets) {
    $s = $si[$id]
    $d = $di[$id]
    Assert-True "[$Label] preset '$($s.name)' imported" ($null -ne $d)
    if (-not $d) { continue }
    Assert-Equal "[$Label] preset '$($s.name)' stays on its amp" $s.owner $d.owner
    Assert-Equal "[$Label] preset '$($s.name)' keeps its name" $s.name $d.name
    Assert-Equal "[$Label] preset '$($s.name)' keeps its settings" $s.settings $d.settings
  }
  Assert-Equal "[$Label] no other custom amps" (Join-Ids $Amps) (Join-Ids ($DstReg.customAmps | ForEach-Object { $_.id }))
  Assert-Equal "[$Label] no other IRs" (Join-Ids $Irs) (Join-Ids ($DstReg.irLibrary | ForEach-Object { $_.id }))
  Assert-Equal "[$Label] no other pedals" (Join-Ids $Pedals) (Join-Ids ($DstReg.customPedals | ForEach-Object { $_.id }))
  Assert-Equal "[$Label] no other presets" (Join-Ids $Presets) (Join-Ids $di.Keys)
}

# A fresh library B opens `$PackPath` through Settings -> SYSTEM -> Import Pack...
# `$Choose` clicks verbs / the settings box before Import.
function Invoke-PackImportFresh {
  param([string]$Name, [string]$PackPath, [scriptblock]$Choose)
  $sandbox = New-Sandbox ("pack-import-" + $Name)
  Write-SandboxAudioConfig $sandbox
  $cap = Join-Path $sandbox "capture"
  New-Item -ItemType Directory -Path $cap -Force | Out-Null
  $run = Invoke-VoLumRun -SandboxRoot $sandbox -SettleSec 7 `
    -Environment @{ VOLUM_PACK_OPEN_PATH = $PackPath; VOLUM_SELF_CAPTURE_DIR = $cap } -Drive {
    param($proc)
    $h = [VoLumE2eUi]::PlugWindow($proc.MainWindowHandle)
    if ($h -eq [IntPtr]::Zero) { throw "no IPlugWndClass child under the main window" }
    $ui = $script:PackUi
    Invoke-PackClick $h $ui.gear
    Invoke-PackClick $h $ui.system
    Invoke-PackClick $h $ui.import 900
    Save-PackShot $cap "06-import-$Name"
    if ($Choose) { & $Choose $h $cap }
    Invoke-PackClick $h $ui.go 1500
    Save-PackShot $cap "06-import-$Name-done"
  }
  Assert-True "[$Name] receiver opened" $run.started
  Assert-True "[$Name] receiver closed gracefully" $run.graceful
  $root = Join-Path $sandbox "VoLum"
  $log = Join-Path $root "volum.log"
  return @{
    sandbox = $sandbox; root = $root
    reg = Read-Json (Join-Path $root "content\volum-content.json")
    settings = Read-Json (Join-Path $root "volum-settings.json")
    log = $(if (Test-Path $log) { Get-Content $log -Raw } else { "" })
  }
}

function Test-Pack {
  Write-Host "`n[pack] export Everything / Sounds / A whole amp, import each into a fresh library" -ForegroundColor Cyan
  $ui = $script:PackUi
  $seed = Join-Path (Split-Path -Parent $slnDir) "docs\screenshot-seed"
  $sandA = New-Sandbox "pack-source"
  $rootA = Join-Path $sandA "VoLum"
  Copy-Item (Join-Path $seed "volum-settings.json") $rootA -Force
  Copy-Item (Join-Path $seed "volum-dual-amp-settings.json") $rootA -Force
  Copy-Item (Join-Path $seed "content") $rootA -Recurse -Force
  Write-SandboxAudioConfig $sandA
  $contentA = Join-Path $rootA "content\volum-content.json"

  # A Sound on the custom amp (its owner and PRE pedal must travel with it), the
  # custom pedal on a factory Sound, and a PLAY map over all three kinds of owner.
  $j = Read-Json $contentA
  $ampId = $j.customAmps[0].id
  $irId = $j.irLibrary[0].id
  $pedalId = $j.customPedals[0].id
  $pedalIdx = $j.customPedals[0].legacyIndex
  $skelId = "preset_e2e_skel"
  $leadBoost = @($j.presetBanks.'factory:13' | Where-Object { $_.name -eq "Lead Boost" })[0]
  if (-not $leadBoost -or $leadBoost.settings.activeIrId -ne $irId) { throw "seed changed: Lead Boost no longer carries the custom IR" }
  $j.presetBanks | Add-Member -NotePropertyName $ampId -NotePropertyValue @([pscustomobject]@{
      id = $skelId; name = "Skeleton Lead"; settings = [pscustomobject]@{ preNam1Capture = $pedalIdx }
    }) -Force
  foreach ($pr in $j.presetBanks.'factory:13') { if ($pr.name -eq "Crunch Rhythm") { $pr.settings.preNam1Capture = $pedalIdx } }
  $j | Add-Member -NotePropertyName midiSoundMap -NotePropertyValue @(
    [pscustomobject]@{ slot = 0; ampId = "factory:13"; presetId = "preset_402e30dc" },
    [pscustomobject]@{ slot = 1; ampId = $ampId; presetId = $skelId },
    [pscustomobject]@{ slot = 5; ampId = "factory:14"; presetId = "preset_sunset1c3" }
  ) -Force
  $j | ConvertTo-Json -Depth 100 | Set-Content $contentA -Encoding UTF8
  $crunchId = "preset_402e30dc"
  $sunsetId = "preset_sunset1c3"

  $packDir = Join-Path $sandA "packs"
  New-Item -ItemType Directory -Path $packDir -Force | Out-Null
  $drop = Join-Path $packDir "drop.volumpack"
  $capA = Join-Path $sandA "capture"
  New-Item -ItemType Directory -Path $capA -Force | Out-Null
  $state = @{ emptySoundsWrote = $null; took = @() }

  # PLAY Sounds first by program number (not bank key): 00 Crunch Rhythm, 01 Skeleton
  # Lead, 05 Sunset Crunch, then non-PLAY Lead Boost / Clean Verb.
  $runA = Invoke-VoLumRun -SandboxRoot $sandA -SettleSec 7 `
    -Environment @{ VOLUM_PACK_SAVE_PATH = $drop; VOLUM_SELF_CAPTURE_DIR = $capA } -Drive {
    param($proc)
    $h = [VoLumE2eUi]::PlugWindow($proc.MainWindowHandle)
    if ($h -eq [IntPtr]::Zero) { throw "no IPlugWndClass child under the main window" }
    $take = {
      param($name)
      $until = (Get-Date).AddSeconds(6)
      while (-not (Test-Path $drop) -and (Get-Date) -lt $until) { Start-Sleep -Milliseconds 100 }
      if (Test-Path $drop) {
        Move-Item $drop (Join-Path $packDir "$name.volumpack") -Force
        $state.took += $name
      }
    }
    Invoke-PackClick $h $ui.gear
    Invoke-PackClick $h $ui.system
    Save-PackShot $capA "06-settings-system"
    Invoke-PackClick $h $ui.export
    Save-PackShot $capA "06-export-everything"
    Invoke-PackClick $h $ui.go 900
    & $take "everything"

    # Sounds with nothing ticked: Export... is dead (dimmed).
    Invoke-PackClick $h $ui.export
    Invoke-PackClick $h $ui.scopeSounds
    Save-PackShot $capA "06-export-sounds-empty"
    Save-PackShot $capA "23-export-disabled"
    Invoke-PackClick $h $ui.go 900
    $state.emptySoundsWrote = Test-Path $drop

    # Tick all three PLAY rows (program order) to prove list order via the manifest.
    Invoke-PackClick $h @(300, $ui.exportRow0)
    Invoke-PackClick $h @(300, ($ui.exportRow0 + 1 * 20))
    Invoke-PackClick $h @(300, ($ui.exportRow0 + 2 * 20))
    Save-PackShot $capA "23-export-sounds-order"
    Invoke-PackClick $h $ui.go 900
    & $take "sounds-play-order"

    # Re-open Sounds: Skeleton Lead (row 1) + Lead Boost (row 3) for the Share pack.
    Invoke-PackClick $h $ui.export
    Invoke-PackClick $h $ui.scopeSounds
    Invoke-PackClick $h @(300, ($ui.exportRow0 + 1 * 20))
    Invoke-PackClick $h @(300, ($ui.exportRow0 + 3 * 20))
    Save-PackShot $capA "06-export-sounds"
    Invoke-PackClick $h $ui.go 900
    & $take "sounds"

    Invoke-PackClick $h $ui.export
    Invoke-PackClick $h $ui.scopeAmp
    Invoke-PackClick $h @(300, $ui.exportRow0)
    Save-PackShot $capA "06-export-amp"
    Invoke-PackClick $h $ui.go 900
    & $take "amp"
  }
  Assert-True "source opened" $runA.started
  Assert-True "source closed gracefully" $runA.graceful
  Assert-equal "zero-tick Sounds export wrote nothing" $false $state.emptySoundsWrote
  Assert-equal "four Packs written through Export..." "everything,sounds-play-order,sounds,amp" ($state.took -join ",")
  $regA = Read-Json $contentA
  $logA = if (Test-Path (Join-Path $rootA "volum.log")) { Get-Content (Join-Path $rootA "volum.log") -Raw } else { "" }
  Assert-equal "log records four exports" 4 ([regex]::Matches($logA, "\[pack\] export wrote")).Count
  if (-not $regA -or $state.took.Count -ne 4) {
    if (-not $KeepSandbox) { Remove-Item $sandA -Recurse -Force -ErrorAction SilentlyContinue }
    return
  }
  $allAmps = @($regA.customAmps | ForEach-Object { $_.id })
  $allIrs = @($regA.irLibrary | ForEach-Object { $_.id })
  $allPedals = @($regA.customPedals | ForEach-Object { $_.id })
  $allPresets = @((Get-PresetIndex $regA).Keys)
  $everything = Join-Path $packDir "everything.volumpack"
  $soundsPlayOrder = Join-Path $packDir "sounds-play-order.volumpack"
  $sounds = Join-Path $packDir "sounds.volumpack"
  $amp = Join-Path $packDir "amp.volumpack"

  # PLAY-only Sounds: selection order follows the program-sorted tick list.
  $po = Read-PackArchive $soundsPlayOrder
  $mpo = $po["manifest.json"] | ConvertFrom-Json
  Assert-equal "PLAY Sounds export order is program number" ($crunchId + "," + $skelId + "," + $sunsetId) ((@($mpo.presets) -join ","))

    # What each file carries, straight from the archive.
  $pe = Read-PackArchive $everything
  $me = $pe["manifest.json"] | ConvertFrom-Json
  Assert-Equal "Everything manifest job" "everything" $me.job
  Assert-True "Everything carries settings and the MIDI map" ($me.includesSettings -and $me.includesMidiSoundMap -and $pe["settings.json"])
  Assert-Equal "Everything carries every preset" (Join-Ids $allPresets) (Join-Ids $me.presets)
  Assert-Equal "Everything carries the PLAY map" (Get-MapKey $regA) (Get-MapKey ($pe["library.json"] | ConvertFrom-Json))
  $ps = Read-PackArchive $sounds
  $ms = $ps["manifest.json"] | ConvertFrom-Json
  Assert-Equal "Sounds manifest job" "share" $ms.job
  Assert-Equal "Sounds carries the two ticked presets" (Join-Ids @($skelId, $leadBoost.id)) (Join-Ids $ms.presets)
  Assert-Equal "Sounds pulls the custom-amp owner" $ampId (Join-Ids $ms.customAmps)
  Assert-Equal "Sounds pulls Lead Boost's IR" $irId (Join-Ids $ms.irLibrary)
  Assert-Equal "Sounds pulls Skeleton Lead's pedal" $pedalId (Join-Ids $ms.pedals)
  Assert-True "Sounds carries no settings" (-not $ps["settings.json"] -and -not $ms.includesSettings)
  Assert-Equal "Sounds carries no MIDI map" "" (Get-MapKey ($ps["library.json"] | ConvertFrom-Json))
  $pa = Read-PackArchive $amp
  $ma = $pa["manifest.json"] | ConvertFrom-Json
  Assert-Equal "Amp manifest job" "share" $ma.job
  Assert-Equal "Amp carries the amp" $ampId (Join-Ids $ma.customAmps)
  Assert-Equal "Amp carries its bank" $skelId (Join-Ids $ma.presets)
  Assert-Equal "Amp pulls its preset's pedal" $pedalId (Join-Ids $ma.pedals)
  Assert-Equal "Amp carries no IR" "" (Join-Ids $ma.irLibrary)

  # Everything + "Also restore machine settings".
  $e = Invoke-PackImportFresh "everything" $everything {
    param($h, $cap)
    Invoke-PackClick $h $ui.alsoSettings
    Save-PackShot $cap "06-import-everything-settings"
  }
  Assert-PackLanded "everything" $regA $rootA $e.reg $e.root $allAmps $allIrs $allPedals $allPresets
  Assert-Equal "[everything] PLAY map restored" (Get-MapKey $regA) (Get-MapKey $e.reg)
  $packSettings = $pe["settings.json"] | ConvertFrom-Json
  if ($e.settings -and $packSettings) {
    foreach ($field in @("lastAmpIdx", "volumCustomMainId", "volumActivePresetId", "liteMode")) {
      Assert-Equal "[everything] machine setting '$field' restored" $packSettings.$field $e.settings.$field
    }
    # Compared after the receiver quit: the restored rig has to survive its own
    # next settings save, not just land in the file.
    Assert-Equal "[everything] per-amp scenes restored" (ConvertTo-Canon $packSettings.amps) (ConvertTo-Canon $e.settings.amps)
    Assert-Equal "[everything] POST effects restored" (ConvertTo-Canon $packSettings.effects) (ConvertTo-Canon $e.settings.effects)
  }
  else { Assert-True "[everything] machine settings readable" $false }
  Assert-True "[everything] log records the settings import" ($e.log -match "\[pack\] import overwrite \+settings: applied")

  # Everything without the box: library only, machine and MIDI slots untouched.
  $n = Invoke-PackImportFresh "everything-nosettings" $everything $null
  Assert-PackLanded "everything-nosettings" $regA $rootA $n.reg $n.root $allAmps $allIrs $allPedals $allPresets
  Assert-Equal "[everything-nosettings] PLAY map not applied without the box (pre-fill stays)" $script:PrefillMapKey (Get-MapKey $n.reg)
  Assert-True "[everything-nosettings] machine settings not restored" (
    $n.settings -and $n.settings.lastAmpIdx -ne $packSettings.lastAmpIdx) ("lastAmpIdx " + $n.settings.lastAmpIdx)
  if (-not $KeepSandbox) { Remove-Item $n.sandbox -Recurse -Force -ErrorAction SilentlyContinue }

  $s = Invoke-PackImportFresh "sounds" $sounds $null
  Assert-PackLanded "sounds" $regA $rootA $s.reg $s.root @($ampId) @($irId) @($pedalId) @($skelId, $leadBoost.id)
  Assert-Equal "[sounds] a Share Pack brings no MIDI slots (pre-fill stays)" $script:PrefillMapKey (Get-MapKey $s.reg)
  if (-not $KeepSandbox) { Remove-Item $s.sandbox -Recurse -Force -ErrorAction SilentlyContinue }

  $a = Invoke-PackImportFresh "amp" $amp $null
  Assert-PackLanded "amp" $regA $rootA $a.reg $a.root @($ampId) @() @($pedalId) @($skelId)
  if (-not $KeepSandbox) { Remove-Item $a.sandbox -Recurse -Force -ErrorAction SilentlyContinue }

  # The verbs, against the library that already holds everything: a renamed
  # preset and replaced capture bytes stand for "mine", plus one local-only preset.
  $vRoot = $e.root
  $vContent = Join-Path $vRoot "content\volum-content.json"
  $vReg = Read-Json $vContent
  if ($vReg) {
    foreach ($pr in @($vReg.presetBanks.$ampId)) { if ($pr.id -eq $skelId) { $pr.name = "Mine Renamed" } }
    $vReg.presetBanks | Add-Member -NotePropertyName "factory:0" -NotePropertyValue @([pscustomobject]@{
        id = "preset_e2e_local"; name = "Local Only"; settings = [pscustomobject]@{}
      }) -Force
    $vReg | ConvertTo-Json -Depth 100 | Set-Content $vContent -Encoding UTF8
    $capRel = @($regA.customAmps[0].files | Where-Object { $_.storedPath })[0].storedPath
    $capFile = Get-StoredFile $vRoot $capRel
    [IO.File]::WriteAllText($capFile, "LOCAL-CAPTURE-BYTES")
    # Point the local catalog at a different leaf so Add writes the Pack path as an
    # orphan and Overwrite leaves the local leaf unreferenced.
    $localRel = ($capRel -replace '\.nam$', '_local.nam')
    $localFile = Get-StoredFile $vRoot $localRel
    New-Item -ItemType Directory -Path (Split-Path $localFile) -Force | Out-Null
    [IO.File]::WriteAllText($localFile, "LOCAL-CAPTURE-BYTES")
    foreach ($a in @($vReg.customAmps)) {
      foreach ($f in @($a.files)) { if ($f.storedPath -eq $capRel) { $f.storedPath = $localRel } }
    }
    $vReg | ConvertTo-Json -Depth 100 | Set-Content $vContent -Encoding UTF8
    Remove-Item $capFile -Force -ErrorAction SilentlyContinue
    $localSha = Get-FileSha $localFile
    $packSha = Get-FileSha (Get-StoredFile $rootA $capRel)
    $verbState = @{}
    $packbak = Join-Path $vRoot "content\volum-content.json.packbak"
    $vCap = Join-Path $e.sandbox "capture"
    $readState = {
      $r = Read-Json $vContent
      $ix = Get-PresetIndex $r
      $ampPath = @($r.customAmps[0].files | Where-Object { $_.storedPath })[0].storedPath
      @{ skelName = $(if ($ix[$skelId]) { $ix[$skelId].name } else { "" }); local = $ix.ContainsKey("preset_e2e_local")
        sha = (Get-FileSha (Get-StoredFile $vRoot $ampPath))
        packPathExists = [bool](Test-Path (Get-StoredFile $vRoot $capRel))
        localPathExists = [bool](Test-Path (Get-StoredFile $vRoot $localRel))
        packbakNamesLocal = [bool]((Test-Path $packbak) -and ((Get-Content $packbak -Raw) -like "*$localRel*"))
        ampPath = $ampPath }
    }
    $runV = Invoke-VoLumRun -SandboxRoot $e.sandbox -SettleSec 7 `
      -Environment @{ VOLUM_PACK_OPEN_PATH = $everything; VOLUM_SELF_CAPTURE_DIR = $vCap } -Drive {
      param($proc)
      $h = [VoLumE2eUi]::PlugWindow($proc.MainWindowHandle)
      if ($h -eq [IntPtr]::Zero) { throw "no IPlugWndClass child under the main window" }
      Invoke-PackClick $h $ui.gear
      Invoke-PackClick $h $ui.system
      Invoke-PackClick $h $ui.import 900
      Invoke-PackClick $h $ui.verbAdd
      Save-PackShot $vCap "06-import-verb-add"
      Save-PackShot $vCap "23-import-keep-mine"
      Invoke-PackClick $h $ui.go 1500
      $verbState.add = & $readState
      Invoke-PackClick $h $ui.import 900
      Invoke-PackClick $h $ui.go 1500
      $verbState.overwrite = & $readState
      Invoke-PackClick $h $ui.import 900
      Invoke-PackClick $h $ui.verbReset
      Save-PackShot $vCap "06-import-verb-reset"
      Invoke-PackClick $h $ui.go 1500
      $verbState.reset = & $readState
    }
    Assert-True "[verbs] app opened" $runV.started
    Assert-True "[verbs] app closed gracefully" $runV.graceful
    if ($verbState.add) {
      Assert-Equal "[verbs] Add keeps my preset name" "Mine Renamed" $verbState.add.skelName
      Assert-Equal "[verbs] Add keeps my capture bytes" $localSha $verbState.add.sha
      Assert-True "[verbs] Add keeps my local-only preset" $verbState.add.local
      Assert-equal "[verbs] Add keeps my catalog path" $localRel $verbState.add.ampPath
      Assert-True "[verbs] Add deletes the unreferenced Pack payload" (-not $verbState.add.packPathExists)
      Assert-True "[verbs] Add keeps my payload file" $verbState.add.localPathExists
    }
    else { Assert-True "[verbs] Add ran" $false }
    if ($verbState.overwrite) {
      Assert-Equal "[verbs] Overwrite takes the Pack's name" "Skeleton Lead" $verbState.overwrite.skelName
      Assert-Equal "[verbs] Overwrite takes the Pack's capture bytes" $packSha $verbState.overwrite.sha
      Assert-True "[verbs] Overwrite keeps my local-only preset" $verbState.overwrite.local
      Assert-equal "[verbs] Overwrite takes the Pack catalog path" $capRel $verbState.overwrite.ampPath
      Assert-True "[verbs] Overwrite keeps the Pack payload" $verbState.overwrite.packPathExists
      # The replaced capture is the undo point's payload: volum-content.json.packbak (the
      # pre-import library) still names it, so it stays until a later import supersedes
      # that backup (VoLumPack.h ApplyPack, b7c02983 / 4e11e45c; unit test "Overwrite keeps
      # the replaced amp's private file for the Pack backup"). Reset below must reclaim it.
      Assert-True "[verbs] Overwrite keeps my replaced payload for the Pack backup" $verbState.overwrite.localPathExists
      Assert-True "[verbs] Overwrite's .packbak names the replaced payload" $verbState.overwrite.packbakNamesLocal
    }
    else { Assert-True "[verbs] Overwrite ran" $false }
    if ($verbState.reset) {
      Assert-True "[verbs] Reset deletes my local-only preset" (-not $verbState.reset.local)
      # The next import replaced the backup that named it: nothing is left behind.
      Assert-True "[verbs] the next import reclaims my replaced payload" (-not $verbState.reset.localPathExists)
      Assert-True "[verbs] the new .packbak no longer names it" (-not $verbState.reset.packbakNamesLocal)
      Assert-Equal "[verbs] Reset keeps the Pack's preset" "Skeleton Lead" $verbState.reset.skelName
    }
    else { Assert-True "[verbs] Reset ran" $false }
    $vAfter = Read-Json $vContent
    Assert-PackLanded "verbs after Reset" $regA $rootA $vAfter $vRoot $allAmps $allIrs $allPedals $allPresets
  }
  else { Assert-True "[verbs] library readable" $false }
  if (-not $KeepSandbox) { Remove-Item $e.sandbox -Recurse -Force -ErrorAction SilentlyContinue }

  # A truncated download: refused with a reason, nothing written.
  $bytes = [IO.File]::ReadAllBytes($everything)
  $corrupt = Join-Path $packDir "truncated.volumpack"
  $cut = New-Object byte[] ([int]($bytes.Length * 0.6))
  [Array]::Copy($bytes, $cut, $cut.Length)
  [IO.File]::WriteAllBytes($corrupt, $cut)
  $c = Invoke-PackImportFresh "corrupt" $corrupt $null
  if ($ShotsDir -and (Test-Path (Join-Path $ShotsDir "06-import-corrupt.png"))) {
    Copy-Item (Join-Path $ShotsDir "06-import-corrupt.png") (Join-Path $ShotsDir "23-import-damaged.png") -Force
  }
  Assert-True "[corrupt] refusal logged with Pack copy" ($c.log -match "\[pack\] open refused: This Pack is damaged\.") `
  (($c.log -split "`n" | Where-Object { $_ -match "\[pack\]" }) -join " / ")
  Assert-True "[corrupt] refusal log keeps the technical reason" ($c.log -match "\[pack\] open refused: This Pack is damaged\. \(.+\)")
  Assert-True "[corrupt] no import ran" ($c.log -notmatch "\[pack\] import ")
  $cr = $c.reg
  Assert-True "[corrupt] library holds nothing" (-not $cr -or (
      @($cr.customAmps).Count + @($cr.irLibrary).Count + @($cr.customPedals).Count + (Get-PresetIndex $cr).Count -eq 0))
  $stray = @(Get-ChildItem (Join-Path $c.root "content") -Recurse -File -ErrorAction SilentlyContinue |
      Where-Object { $_.Name -notin @("volum-content.json", "volum-content.lock") })
  Assert-True "[corrupt] no payload file written" ($stray.Count -eq 0) (($stray | ForEach-Object { $_.FullName }) -join ", ")
  if (-not $KeepSandbox) {
    Remove-Item $c.sandbox -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item $sandA -Recurse -Force -ErrorAction SilentlyContinue
  }
}

# --------------------------------------------------------------------------
# Scenario: Everything import with machine settings onto a running rig (F-88)
#
# The sender saves its Everything Pack in PLAY on Ampete One, with a scene of its
# own and Dual on with Soldano as SUPPORT. The receiver runs THC Sunset in BUILD
# with Klon and Halcyon on. Reset + "Also restore machine settings" must leave
# Ampete One with the Pack's scene and Dual partner, after the receiver's own
# saves and a relaunch, and keep the Pack's Dual key out of volum-settings.json.
# The broken build folded the outgoing THC sound into Ampete One's scene while
# the PLAY surface refreshed mid-restore, and a Pack carried no Dual state.
# --------------------------------------------------------------------------
function Test-PackRestore {
  Write-Host "`n[packrestore] Everything + machine settings from PLAY keeps the Pack's scene and Dual partner" -ForegroundColor Cyan
  $ui = $script:PackUi
  $seed = Join-Path (Split-Path -Parent $slnDir) "docs\screenshot-seed"
  $dualKey = "volumDualAmpSettings"
  $seedInto = {
    param([string]$Sandbox, [scriptblock]$Settings, [scriptblock]$Dual)
    $root = Join-Path $Sandbox "VoLum"
    Copy-Item (Join-Path $seed "content") $root -Recurse -Force
    $s = Read-Json (Join-Path $seed "volum-settings.json")
    & $Settings $s
    $s | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $root "volum-settings.json") -Encoding UTF8
    $d = Read-Json (Join-Path $seed "volum-dual-amp-settings.json")
    if ($Dual) { & $Dual $d }
    $d | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $root "volum-dual-amp-settings.json") -Encoding UTF8
    Write-SandboxAudioConfig $Sandbox
    return $root
  }

  $sandA = New-Sandbox "packrestore-source"
  $rootA = & $seedInto $sandA {
    param($s)
    $s.lastAmpIdx = 0
    $s | Add-Member -NotePropertyName volumUiMode -NotePropertyValue "play" -Force
    $s | Add-Member -NotePropertyName lastPlaySlot -NotePropertyValue (-1) -Force
    $s.volumActivePresetId = ""
    $a = $s.amps.'Ampete One'
    $a.channel = 1
    $a.preNam1Active = $true
    $a.preNam1Capture = 2
    $a.preNam2Active = $false
    $a.postDelayActive = $true
    $a.postTremoloActive = $false
  } {
    param($d)
    $a = $d.amps.'Ampete One'
    $a.dualAmpActive = $true
    $a.supportAmp = 13
    $a.supportChannel = 2
  }
  $packDir = Join-Path $sandA "packs"
  New-Item -ItemType Directory -Path $packDir -Force | Out-Null
  $packPath = Join-Path $packDir "everything-play.volumpack"
  $runA = Invoke-VoLumRun -SandboxRoot $sandA -SettleSec 7 -Environment @{ VOLUM_PACK_SAVE_PATH = $packPath } -Drive {
    param($proc)
    $h = [VoLumE2eUi]::PlugWindow($proc.MainWindowHandle)
    if ($h -eq [IntPtr]::Zero) { throw "no IPlugWndClass child under the main window" }
    Invoke-PackClick $h $ui.gear
    Invoke-PackClick $h $ui.system
    Invoke-PackClick $h $ui.export
    Invoke-PackClick $h $ui.go 900
    $until = (Get-Date).AddSeconds(6)
    while (-not (Test-Path $packPath) -and (Get-Date) -lt $until) { Start-Sleep -Milliseconds 100 }
  }
  Assert-True "[packrestore] sender opened" $runA.started
  Assert-True "[packrestore] sender closed gracefully" $runA.graceful
  Assert-True "[packrestore] sender wrote the Everything Pack" (Test-Path $packPath)
  if (-not (Test-Path $packPath)) {
    if (-not $KeepSandbox) { Remove-Item $sandA -Recurse -Force -ErrorAction SilentlyContinue }
    return
  }
  $packSettings = (Read-PackArchive $packPath)["settings.json"] | ConvertFrom-Json
  Assert-True "[packrestore] the Pack carries machine settings" ($null -ne $packSettings)
  if (-not $packSettings) { return }
  Assert-Equal "[packrestore] the Pack was saved in PLAY" "play" $packSettings.volumUiMode
  Assert-Equal "[packrestore] the Pack was saved on Ampete One" 0 $packSettings.lastAmpIdx
  $packScene = $packSettings.amps.'Ampete One'
  $packDual = $(if ($packSettings.$dualKey) { $packSettings.$dualKey.amps.'Ampete One' })
  Assert-True "[packrestore] the Pack carries Ampete One's Dual partner" (
    $packDual -and $packDual.dualAmpActive -and $packDual.supportAmp -eq 13) ("Dual " + (ConvertTo-Canon $packDual))

  $sandB = New-Sandbox "packrestore-receiver"
  $rootB = & $seedInto $sandB {
    param($s)
    $s | Add-Member -NotePropertyName volumUiMode -NotePropertyValue "build" -Force
  } $null
  $thcLive = (Read-Json (Join-Path $rootB "volum-settings.json")).amps.'THC Sunset'
  Assert-Equal "[packrestore] the receiver starts on THC Sunset" 14 (Read-Json (Join-Path $rootB "volum-settings.json")).lastAmpIdx
  Assert-True "[packrestore] the Pack's Ampete One scene differs from the receiver's THC sound" (
    (ConvertTo-Canon $packScene) -ne (ConvertTo-Canon $thcLive))

  $runB = Invoke-VoLumRun -SandboxRoot $sandB -SettleSec 7 -Environment @{ VOLUM_PACK_OPEN_PATH = $packPath } -Drive {
    param($proc)
    $h = [VoLumE2eUi]::PlugWindow($proc.MainWindowHandle)
    if ($h -eq [IntPtr]::Zero) { throw "no IPlugWndClass child under the main window" }
    Invoke-PackClick $h $ui.gear
    Invoke-PackClick $h $ui.system
    Invoke-PackClick $h $ui.import 900
    Invoke-PackClick $h $ui.verbReset
    Invoke-PackClick $h $ui.alsoSettings
    Invoke-PackClick $h $ui.go 1500
    # Past the 2 s debounce ceiling, so the receiver's own settings save has run.
    Start-Sleep -Seconds 3
  }
  Assert-True "[packrestore] receiver opened" $runB.started
  Assert-True "[packrestore] receiver closed gracefully" $runB.graceful
  $logPath = Join-Path $rootB "volum.log"
  $log = $(if (Test-Path $logPath) { Get-Content $logPath -Raw } else { "" })
  Assert-True "[packrestore] log records the Reset settings import" ($log -match "\[pack\] import reset \+settings: applied")

  $runC = Invoke-VoLumRun -SandboxRoot $sandB -SettleSec 7
  Assert-True "[packrestore] receiver relaunched" $runC.started
  Assert-True "[packrestore] receiver closed gracefully after the relaunch" $runC.graceful

  $settingsPath = Join-Path $rootB "volum-settings.json"
  $settings = Read-Json $settingsPath
  $dual = Read-Json (Join-Path $rootB "volum-dual-amp-settings.json")
  if (-not $settings -or -not $dual) {
    Assert-True "[packrestore] receiver settings readable" $false
  }
  else {
    Assert-Equal "[packrestore] Ampete One stays the focused amp" 0 $settings.lastAmpIdx
    Assert-Equal "[packrestore] Ampete One keeps the Pack's scene" (ConvertTo-Canon $packScene) (ConvertTo-Canon $settings.amps.'Ampete One')
    Assert-Equal "[packrestore] every amp's scene is the Pack's" (ConvertTo-Canon $packSettings.amps) (ConvertTo-Canon $settings.amps)
    Assert-True "[packrestore] the Pack's Dual key stays out of volum-settings.json" (
      -not (Get-Content $settingsPath -Raw).Contains('"' + $dualKey + '"'))
    $ampete = $dual.amps.'Ampete One'
    Assert-True "[packrestore] Ampete One keeps Dual on" ($ampete -and $ampete.dualAmpActive)
    Assert-Equal "[packrestore] Ampete One keeps Soldano as SUPPORT" 13 $(if ($ampete) { $ampete.supportAmp })
    Assert-Equal "[packrestore] the Dual sidecar is the Pack's" (ConvertTo-Canon $packDual) (ConvertTo-Canon $ampete)
  }
  if (-not $KeepSandbox) {
    Remove-Item $sandA -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item $sandB -Recurse -Force -ErrorAction SilentlyContinue
  }
}

# --------------------------------------------------------------------------
# Scenario: dark window chrome
#
# The Windows standalone has no menu bar and a dark title bar; Preferences opens
# from Settings > SIGNAL (and from ID_PREFERENCES, which Ctrl+, sends), skinned,
# with only the MIDI input port left of the MIDI rows. Window messages only, so it
# runs the same on a locked desktop.
# --------------------------------------------------------------------------
if (-not ([System.Management.Automation.PSTypeName]'VoLumE2eChrome').Type) {
  Add-Type @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class VoLumE2eChrome {
  delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc f, IntPtr l);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern IntPtr GetMenu(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
  [DllImport("user32.dll", EntryPoint = "GetWindowLongW")] public static extern int GetWindowLong(IntPtr h, int i);
  [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
  [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h, int attr, out int value, int size);
  [DllImport("ntdll.dll")] static extern int RtlGetVersion(ref OSVERSIONINFO info);
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
  struct OSVERSIONINFO {
    public int size, major, minor, build, platform;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string csd;
  }

  public static int Build() {
    var v = new OSVERSIONINFO(); v.size = Marshal.SizeOf(typeof(OSVERSIONINFO));
    return RtlGetVersion(ref v) == 0 ? v.build : 0;
  }
  // Int value of a DWM attribute, or null when this Windows cannot report it.
  public static int? Dwm(IntPtr h, int attr) {
    int v; return DwmGetWindowAttribute(h, attr, out v, 4) == 0 ? (int?)v : null;
  }
  // A visible #32770 of this process with this caption.
  public static IntPtr Dialog(int pid, string caption) {
    IntPtr found = IntPtr.Zero;
    EnumWindows((h, l) => {
      uint p; GetWindowThreadProcessId(h, out p);
      if (p != (uint)pid || !IsWindowVisible(h)) return true;
      var c = new StringBuilder(64); GetClassName(h, c, 64);
      var t = new StringBuilder(128); GetWindowText(h, t, 128);
      if (c.ToString() == "#32770" && t.ToString() == caption) { found = h; return false; }
      return true;
    }, IntPtr.Zero);
    return found;
  }
}
'@
}

function Wait-PrefsDialog {
  param([int]$ProcessId, [bool]$Open, [int]$TimeoutMs = 5000)
  $end = (Get-Date).AddMilliseconds($TimeoutMs)
  do {
    $h = [VoLumE2eChrome]::Dialog($ProcessId, "Preferences")
    if (($h -ne [IntPtr]::Zero) -eq $Open) { return $h }
    Start-Sleep -Milliseconds 100
  } while ((Get-Date) -lt $end)
  return [VoLumE2eChrome]::Dialog($ProcessId, "Preferences")
}

function Test-Chrome {
  Write-Host "`n[chrome] no menu bar, dark caption, Settings opens the skinned Preferences and closes on an outside press" -ForegroundColor Cyan
  $sandbox = New-Sandbox "chrome"
  Write-SandboxAudioConfig $sandbox
  # A fresh install opens on PLAY; the outside press below needs the BUILD sidebar.
  [IO.File]::WriteAllText((Join-Path $sandbox "VoLum\volum-settings.json"), '{"volumUiMode":"build"}', (New-Object Text.UTF8Encoding $false))
  $build = [VoLumE2eChrome]::Build()
  # Mirrors VoLumDarkCaptionAttribute (VoLumWinChromeModel.h).
  $darkAttr = if ($build -ge 18985) { 20 } elseif ($build -ge 17763) { 19 } else { 0 }

  $gear = @(869, 22); $signalTab = @(300, 113); $audioDevices = @(450, 386)
  $atlasAmp = @(455, 107)   # BUILD Sonic Atlas "Diezel Herbert" jewel (arms A/B compare history)
  $outsideCompare = @(391, 16)  # BUILD header A/B Compare pill, under the Settings top dim (panel starts at y 24)
  $logPath = Join-Path $sandbox "VoLum\volum.log"
  $IDCANCEL = 2; $WM_COMMAND = 0x0111; $ID_PREFERENCES = 40006
  $run = Invoke-VoLumRun -SandboxRoot $sandbox -Drive {
    param($proc)
    $main = $proc.MainWindowHandle
    $plug = [VoLumE2eUi]::PlugWindow($main)
    if ($plug -eq [IntPtr]::Zero) { throw "no IPlugWndClass child under the main window" }
    $r = @{ menu = [VoLumE2eChrome]::GetMenu($main); mainDark = $null; mainCaption = $null }
    if ($darkAttr) { $r.mainDark = [VoLumE2eChrome]::Dwm($main, $darkAttr) }
    if ($build -ge 22000) { $r.mainCaption = [VoLumE2eChrome]::Dwm($main, 35) }

    # Reads an open Preferences, then cancels it.
    $inspect = {
      param($prefs)
      Start-Sleep -Milliseconds 300
      $item = { param($id) [VoLumE2eChrome]::GetDlgItem($prefs, $id) }
      $buf = & $item 40012
      $p = @{
        midiInVisible = [VoLumE2eChrome]::IsWindowVisible((& $item 40018))
        midiOutDev = (& $item 40019); midiInChan = (& $item 40020); midiOutChan = (& $item 40021)
        bufCount = [int][VoLumE2eChrome]::SendMessage($buf, 0x0146, [IntPtr]::Zero, [IntPtr]::Zero)   # CB_GETCOUNT
        bufOwnerDrawn = (([VoLumE2eChrome]::GetWindowLong($buf, -16) -band 0x0010) -ne 0)           # CBS_OWNERDRAWFIXED
        okOwnerDrawn = (([VoLumE2eChrome]::GetWindowLong((& $item 1), -16) -band 0x000F) -eq 0x000B) # BS_OWNERDRAW
        dark = $(if ($darkAttr) { [VoLumE2eChrome]::Dwm($prefs, $darkAttr) } else { $null })
      }
      [void][VoLumE2eChrome]::PostMessage($prefs, $WM_COMMAND, [IntPtr]$IDCANCEL, [IntPtr]::Zero)
      $p.closed = ((Wait-PrefsDialog $proc.Id $false) -eq [IntPtr]::Zero)
      return $p
    }

    # Arm A/B compare history by selecting Diezel Herbert on the Sonic Atlas so
    # clicking A/B under the top Settings dim switches back to Ampete One.
    [VoLumE2eUi]::Click($plug, $atlasAmp[0], $atlasAmp[1]); Start-Sleep -Milliseconds 1200

    # Settings > SIGNAL > Audio & MIDI devices...
    [VoLumE2eUi]::Click($plug, $gear[0], $gear[1]); Start-Sleep -Milliseconds 700
    [VoLumE2eUi]::Click($plug, $signalTab[0], $signalTab[1]); Start-Sleep -Milliseconds 300
    [VoLumE2eUi]::Click($plug, $audioDevices[0], $audioDevices[1])
    $prefs = Wait-PrefsDialog $proc.Id $true
    $r.button = if ($prefs -ne [IntPtr]::Zero) { & $inspect $prefs } else { $null }

    # The command Ctrl+, sends through the accelerator table.
    [void][VoLumE2eChrome]::PostMessage($main, $WM_COMMAND, [IntPtr]$ID_PREFERENCES, [IntPtr]::Zero)
    $prefs = Wait-PrefsDialog $proc.Id $true
    $r.command = if ($prefs -ne [IntPtr]::Zero) { & $inspect $prefs } else { $null }

    # Settings is still open. The first press on the top dim over the header A/B
    # Compare pill must close it without triggering A/B; the second then reaches
    # A/B and loads the previous amp, which proves Settings really closed.
    $mainReads = { if (Test-Path $logPath) { ([regex]::Matches((Get-Content $logPath -Raw), "\[model\] MAIN read ")).Count } else { 0 } }
    Start-Sleep -Milliseconds 500
    $r.readsOpen = & $mainReads
    [VoLumE2eUi]::Click($plug, $outsideCompare[0], $outsideCompare[1]); Start-Sleep -Milliseconds 1500
    $r.readsAfterOutside = & $mainReads
    [VoLumE2eUi]::Click($plug, $outsideCompare[0], $outsideCompare[1]); Start-Sleep -Milliseconds 2000
    $r.readsAfterSecond = & $mainReads
    return $r
  }
  Assert-True "app opened a window" $run.started
  Assert-True "app closed gracefully" $run.graceful
  $d = $run.drive
  if (-not $d) { Assert-True "drive step ran" $false; return }

  Assert-True "main window has no menu bar" ($d.menu -eq [IntPtr]::Zero)
  if ($darkAttr -and $null -ne $d.mainDark) {
    Assert-Equal "main title bar is dark (DWM attribute $darkAttr)" 1 $d.mainDark
  }
  elseif ($darkAttr) { Write-Host "  SKIP  this Windows build cannot report DWM attribute $darkAttr" -ForegroundColor Yellow }
  else { Write-Host "  SKIP  Windows build $build has no dark title bar" -ForegroundColor Yellow }
  if ($null -ne $d.mainCaption) {
    Assert-Equal "Windows 11 caption is VoLum's background (0x00181111)" 0x00181111 $d.mainCaption
  }

  Assert-True "Settings > SIGNAL > Audio & MIDI devices... opened Preferences" ($null -ne $d.button)
  Assert-True "ID_PREFERENCES (Ctrl+,) opened Preferences" ($null -ne $d.command)
  foreach ($how in @("button", "command")) {
    $p = $d[$how]
    if (-not $p) { continue }
    Assert-True "[$how] MIDI input device is offered" $p.midiInVisible
    Assert-True "[$how] MIDI output device is gone" ($p.midiOutDev -eq [IntPtr]::Zero)
    Assert-True "[$how] MIDI input channel is gone" ($p.midiInChan -eq [IntPtr]::Zero)
    Assert-True "[$how] MIDI output channel is gone" ($p.midiOutChan -eq [IntPtr]::Zero)
    Assert-Equal "[$how] rebuilt buffer-size combo still holds all 10 sizes" 10 $p.bufCount
    Assert-True "[$how] combos are skinned (owner-drawn)" $p.bufOwnerDrawn
    Assert-True "[$how] buttons are skinned (owner-drawn)" $p.okOwnerDrawn
    if ($darkAttr -and $null -ne $p.dark) { Assert-Equal "[$how] Preferences title bar is dark" 1 $p.dark }
    Assert-True "[$how] Cancel closed Preferences" $p.closed
  }

  Assert-Equal "a press on the Settings dim does not pick the amp under it" $d.readsOpen $d.readsAfterOutside
  Assert-True "that press closed Settings: the next press picks the amp" ($d.readsAfterSecond -gt $d.readsAfterOutside)

  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
}

# --------------------------------------------------------------------------
# Scenario: Program Change and CC 102 through the real Windows MIDI stack
#
# Prerequisite: loopMIDI with a port named $MidiPort. This script writes to the
# port's WinMM output; the standalone listens on its input, so every message
# takes the path a pedalboard's does: RtMidi, the APP's audio callback,
# ProcessMidiMsg, the latest-wins queue, OnIdle. OnIdle writes one [midi] line
# per drained program to volum.log - "recall slot=N amp=.. preset=.." or
# "slot=N has no playable Sound; ignored" - which is what is read back.
# --------------------------------------------------------------------------
if (-not ([System.Management.Automation.PSTypeName]'VoLumE2eMidi').Type) {
  Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class VoLumE2eMidi {
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
  struct MIDIOUTCAPS {
    public ushort wMid, wPid; public uint vDriverVersion;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string szPname;
    public ushort wTechnology, wVoices, wNotes, wChannelMask; public uint dwSupport;
  }
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
  struct MIDIINCAPS {
    public ushort wMid, wPid; public uint vDriverVersion;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string szPname;
    public uint dwSupport;
  }
  [DllImport("winmm.dll")] static extern int midiOutGetNumDevs();
  [DllImport("winmm.dll")] static extern int midiInGetNumDevs();
  [DllImport("winmm.dll", CharSet = CharSet.Unicode)] static extern int midiOutGetDevCapsW(IntPtr id, ref MIDIOUTCAPS c, int size);
  [DllImport("winmm.dll", CharSet = CharSet.Unicode)] static extern int midiInGetDevCapsW(IntPtr id, ref MIDIINCAPS c, int size);
  [DllImport("winmm.dll")] static extern int midiOutOpen(out IntPtr h, IntPtr id, IntPtr cb, IntPtr inst, int flags);
  [DllImport("winmm.dll")] static extern int midiOutShortMsg(IntPtr h, int msg);
  [DllImport("winmm.dll")] static extern int midiOutClose(IntPtr h);

  // Device indices move whenever a device comes or goes, so ports are found by name.
  public static int OutIndex(string name) {
    for (int i = 0; i < midiOutGetNumDevs(); i++) {
      var c = new MIDIOUTCAPS();
      if (midiOutGetDevCapsW((IntPtr)i, ref c, Marshal.SizeOf(typeof(MIDIOUTCAPS))) == 0 && c.szPname == name) return i;
    }
    return -1;
  }
  public static int InIndex(string name) {
    for (int i = 0; i < midiInGetNumDevs(); i++) {
      var c = new MIDIINCAPS();
      if (midiInGetDevCapsW((IntPtr)i, ref c, Marshal.SizeOf(typeof(MIDIINCAPS))) == 0 && c.szPname == name) return i;
    }
    return -1;
  }
  public static IntPtr Open(int index) {
    IntPtr h;
    return midiOutOpen(out h, (IntPtr)index, IntPtr.Zero, IntPtr.Zero, 0) == 0 ? h : IntPtr.Zero;
  }
  public static bool Send(IntPtr h, int status, int data1, int data2) {
    return midiOutShortMsg(h, status | (data1 << 8) | (data2 << 16)) == 0;
  }
  public static void Close(IntPtr h) { if (h != IntPtr.Zero) midiOutClose(h); }
}
'@
}

function Get-MidiLogLines {
  param([string]$LogPath)
  if (-not (Test-Path $LogPath)) { return , @() }
  return , @(Get-Content $LogPath | Where-Object { $_ -match '\[midi\] ' } | ForEach-Object { ($_ -split '\[midi\] ', 2)[1] })
}

# The [midi] lines written after the first $After, once one of them matches
# $Pattern or $TimeoutMs runs out. A pattern of $null just waits $TimeoutMs, for
# messages that must leave no line.
function Wait-MidiLog {
  param([string]$LogPath, [int]$After, [string]$Pattern, [int]$TimeoutMs = 5000)
  $end = (Get-Date).AddMilliseconds($TimeoutMs)
  do {
    Start-Sleep -Milliseconds 100
    $new = @((Get-MidiLogLines $LogPath) | Select-Object -Skip $After)
    if ($Pattern -and @($new | Where-Object { $_ -match $Pattern }).Count -gt 0) { return , $new }
  } while ((Get-Date) -lt $end)
  return , $new
}

function Test-Midi {
  Write-Host ("`n[midi] Program Change and CC 102 recall PLAY Sounds through loopMIDI '{0}'" -f $MidiPort) -ForegroundColor Cyan
  $outIdx = [VoLumE2eMidi]::OutIndex($MidiPort)
  $inIdx = [VoLumE2eMidi]::InIndex($MidiPort)
  if ($outIdx -lt 0 -or $inIdx -lt 0) {
    $why = "no MIDI port named '$MidiPort' (out $outIdx, in $inIdx): start loopMIDI with a port of that name"
    if ($RequireMidi) { Assert-True "loopMIDI port '$MidiPort' is present (-RequireMidi)" $false $why }
    else { Write-Host ("  SKIP  {0}; -RequireMidi makes this a failure" -f $why) -ForegroundColor Yellow }
    return
  }

  $sandbox = New-Sandbox "midi"
  Write-SandboxAudioConfig $sandbox
  $root = Join-Path $sandbox "VoLum"
  $logPath = Join-Path $root "volum.log"
  $iniPath = Join-Path $root "settings.ini"
  $settingsPath = Join-Path $root "volum-settings.json"
  $contentPath = Join-Path $root "content\volum-content.json"

  # Seed the legacy RtMidi spelling. The host migrates a unique WinMM device to
  # its stable base name after opening it, so adding a lower-index port later
  # cannot break the saved selection.
  $indev = "{0} {1}" -f $MidiPort, $inIdx
  $stableIndev = $MidiPort
  Add-Content $iniPath @("[midi]", "indev=$indev", "outdev=off", "inchan=0", "outchan=0") -Encoding ASCII

  # Known Factory Sounds on scattered programs; 7 is left empty on purpose.
  $board = @{
    3   = @("factory:12", "factory:12:v1")  # The bestest Clean
    9   = @("factory:6", "factory:6:v1")    # Modern Rhythm
    42  = @("factory:0", "factory:0:v2")    # Ampete Lead
    100 = @("factory:8", "factory:8:v1")    # Crack the Skye
    101 = @("factory:13", "factory:13:v2")  # SLO Crunch
  }
  $recallOf = { param([int]$slot) "^recall slot={0} amp={1} preset={2}$" -f $slot, [regex]::Escape($board[$slot][0]),
    [regex]::Escape($board[$slot][1]) }
  New-Item -ItemType Directory -Path (Split-Path $contentPath) -Force | Out-Null
  [ordered]@{
    schemaVersion = $script:ContentSchemaVersion
    midiSoundMap  = @($board.Keys | Sort-Object | ForEach-Object {
        [ordered]@{ slot = $_; ampId = $board[$_][0]; presetId = $board[$_][1] } })
  } | ConvertTo-Json -Depth 10 | Set-Content $contentPath -Encoding UTF8
  $seededMap = Get-MapKey (Read-Json $contentPath)

  $out = [VoLumE2eMidi]::Open($outIdx)
  Assert-True "opened the WinMM output of '$MidiPort'" ($out -ne [IntPtr]::Zero)
  if ($out -eq [IntPtr]::Zero) { return }
  $PC1 = 0xC0; $CC1 = 0xB0; $PC2 = 0xC1; $CC2 = 0xB1
  try {
    # Omni (no midiCh stored yet): Program Change, CC 102, an empty program, a burst.
    $run = Invoke-VoLumRun -SandboxRoot $sandbox -Drive {
      param($proc)
      $r = @{}
      $n = (Get-MidiLogLines $logPath).Count
      [void][VoLumE2eMidi]::Send($out, $PC1, 9, 0)
      $r.pc = Wait-MidiLog $logPath $n (& $recallOf 9)
      $n = (Get-MidiLogLines $logPath).Count
      [void][VoLumE2eMidi]::Send($out, $CC1, 102, 42)
      $r.cc = Wait-MidiLog $logPath $n (& $recallOf 42)
      $n = (Get-MidiLogLines $logPath).Count
      1..64 | ForEach-Object { [void][VoLumE2eMidi]::Send($out, 0xFE, 0, 0) }
      [void][VoLumE2eMidi]::Send($out, $PC1, 9, 0)
      $r.flood = Wait-MidiLog $logPath $n (& $recallOf 9)
      $n = (Get-MidiLogLines $logPath).Count
      [void][VoLumE2eMidi]::Send($out, $PC1, 7, 0)
      $r.empty = Wait-MidiLog $logPath $n '^slot=7 has no playable Sound; ignored$' 3000
      $n = (Get-MidiLogLines $logPath).Count
      foreach ($p in @(3, 100, 9, 42, 101)) { [void][VoLumE2eMidi]::Send($out, $PC1, $p, 0) }
      [void](Wait-MidiLog $logPath $n (& $recallOf 101))
      # Anything still queued behind the last one would land now.
      $r.burst = Wait-MidiLog $logPath $n $null 1500
      return $r
    }
    Assert-True "app opened a window" $run.started
    Assert-True "app closed gracefully with the MIDI port open" $run.graceful
    $d = $run.drive
    if (-not $d) { Assert-True "drive step ran" $false; return }
    $log = if (Test-Path $logPath) { Get-Content $logPath -Raw } else { "" }
    Assert-True "the standalone opened '$indev'" ($log -notmatch "could not open the saved MIDI port")
    Assert-True "settings.ini migrated '$indev' to stable '$stableIndev'" (
      (Get-Content $iniPath) -contains "indev2=$stableIndev")
    Assert-True "settings.ini keeps the legacy MIDI spelling for older builds" (
      (Get-Content $iniPath) -contains "indev=$indev")

    Assert-True "Program Change 9 recalls program 9 (Modern Rhythm)" (@($d.pc | Where-Object { $_ -match (& $recallOf 9) }).Count -eq 1) (
      "midi lines: " + ($d.pc -join " / "))
    Assert-True "CC 102 value 42 recalls program 42 (Ampete Lead)" (@($d.cc | Where-Object { $_ -match (& $recallOf 42) }).Count -eq 1) (
      "midi lines: " + ($d.cc -join " / "))
    Assert-True "64 Active Sensing messages cannot crowd out the following Program Change" (
      @($d.flood | Where-Object { $_ -match (& $recallOf 9) }).Count -eq 1) ("midi lines: " + ($d.flood -join " / "))
    Assert-True "Program Change 7 reaches VoLum and is ignored: program 7 is empty" (
      @($d.empty | Where-Object { $_ -match '^slot=7 has no playable Sound; ignored$' }).Count -eq 1) ("midi lines: " + ($d.empty -join " / "))
    Assert-True "the empty program recalls nothing" (@($d.empty | Where-Object { $_ -match '^recall ' }).Count -eq 0) (
      "midi lines: " + ($d.empty -join " / "))
    $burstRecalls = @($d.burst | Where-Object { $_ -match '^recall ' })
    Assert-True "a burst of Program Changes 3, 100, 9, 42, 101 ends on 101 (SLO Crunch)" (
      $burstRecalls.Count -ge 1 -and $burstRecalls[-1] -match (& $recallOf 101)) ("midi lines: " + ($d.burst -join " / "))

    $settings = Read-Json $settingsPath
    Assert-Equal "saved PLAY cursor is the last program played" 101 $(if ($settings) { $settings.lastPlaySlot })
    Assert-Equal "saved active preset is the last Sound recalled" "factory:13:v2" $(if ($settings) { $settings.volumActivePresetId })
    Assert-Equal "MIDI recalls leave the PLAY board as seeded" $seededMap (Get-MapKey (Read-Json $contentPath))

    # One channel = 2: the decoder drops channel-1 messages on the audio thread, so
    # they leave no line at all; channel 2 still recalls.
    if ($settings) {
      $settings | Add-Member -NotePropertyName midiCh -NotePropertyValue 2 -Force
      $settings | ConvertTo-Json -Depth 60 | Set-Content $settingsPath -Encoding UTF8
    }
    $run = Invoke-VoLumRun -SandboxRoot $sandbox -Drive {
      param($proc)
      $r = @{}
      $n = (Get-MidiLogLines $logPath).Count
      [void][VoLumE2eMidi]::Send($out, $PC1, 3, 0)
      [void][VoLumE2eMidi]::Send($out, $CC1, 102, 9)
      $r.ch1 = Wait-MidiLog $logPath $n $null 2000
      $n = (Get-MidiLogLines $logPath).Count
      [void][VoLumE2eMidi]::Send($out, $CC2, 102, 100)
      $r.ccCh2 = Wait-MidiLog $logPath $n (& $recallOf 100)
      $n = (Get-MidiLogLines $logPath).Count
      [void][VoLumE2eMidi]::Send($out, $PC2, 42, 0)
      $r.pcCh2 = Wait-MidiLog $logPath $n (& $recallOf 42)
      return $r
    }
    Assert-True "[one channel 2] app opened a window" $run.started
    Assert-True "[one channel 2] app closed gracefully with the MIDI port open" $run.graceful
    $d = $run.drive
    if (-not $d) { Assert-True "[one channel 2] drive step ran" $false; return }
    Assert-Equal "[one channel 2] channel-1 Program Change 3 and CC 102 value 9 are ignored" "" ($d.ch1 -join " / ")
    Assert-True "[one channel 2] channel-2 CC 102 value 100 recalls program 100 (Crack the Skye)" (
      @($d.ccCh2 | Where-Object { $_ -match (& $recallOf 100) }).Count -eq 1) ("midi lines: " + ($d.ccCh2 -join " / "))
    Assert-True "[one channel 2] channel-2 Program Change 42 recalls program 42 (Ampete Lead)" (
      @($d.pcCh2 | Where-Object { $_ -match (& $recallOf 42) }).Count -eq 1) ("midi lines: " + ($d.pcCh2 -join " / "))
    $settings = Read-Json $settingsPath
    Assert-Equal "[one channel 2] One channel = 2 survives the quit" 2 $(if ($settings) { $settings.midiCh })
    Assert-Equal "[one channel 2] saved PLAY cursor is program 42" 42 $(if ($settings) { $settings.lastPlaySlot })
  }
  finally {
    [VoLumE2eMidi]::Close($out)
  }
  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
}

# --------------------------------------------------------------------------
# Scenario: Manage > Add with long, near-identical filenames
#
# Reported on 1.3.0: IRs named alike up to a trailing number (Cab_..._1,
# Cab_..._2) were cut to the same 24-character name and every one after the
# first was skipped as "already exists". Each Add here picks, in one batch, three
# long files that differ only at the end, a byte-identical copy of the first
# under another name, and a different file with the first one's exact name.
# Expected: four entries with distinct names (the last one numbered), and only
# the identical copy skipped. Runs for IRs and for pedals.
#
# VOLUM_IMPORT_OPEN_PATHS stands in for the native multi-select Open dialog
# (VoLumHarnessEnv.h). Canvas coordinates (900x600, BUILD Round 4): Custom IR cab
# chip (313, 479); its menu's only row on an empty library is Manage (340, 515);
# Signal Board NAM1 capture chip (219, 375) opens the pedal chooser in one click,
# whose last row is Manage (250, 576) with no custom pedals; the Manage panel's
# Import button spans y 161-189 (VoLumCustomOverlay.h PanelRect / DrawManage).
# --------------------------------------------------------------------------
$script:ImportUi = @{
  irCab = @(313, 479); irManage = @(340, 515)
  nam1 = @(219, 375); pedalManage = @(250, 576)
  importBtn = @(450, 175); firstRow = @(300, 216)
}

function New-TestWav {
  param([string]$Path, [int]$Seed)
  $frames = 256
  $data = New-Object byte[] ($frames * 2)
  for ($i = 0; $i -lt $frames; $i++) {
    $v = [int16](([Math]::Exp(-$i / 24.0)) * 12000 * [Math]::Cos(($i + $Seed) * 0.7))
    $data[2 * $i] = [byte]($v -band 0xFF)
    $data[2 * $i + 1] = [byte](($v -shr 8) -band 0xFF)
  }
  $ms = New-Object IO.MemoryStream
  $w = New-Object IO.BinaryWriter($ms)
  $w.Write([Text.Encoding]::ASCII.GetBytes("RIFF")); $w.Write([int](36 + $data.Length))
  $w.Write([Text.Encoding]::ASCII.GetBytes("WAVEfmt ")); $w.Write([int]16)
  $w.Write([int16]1); $w.Write([int16]1); $w.Write([int]48000); $w.Write([int](48000 * 2))
  $w.Write([int16]2); $w.Write([int16]16)
  $w.Write([Text.Encoding]::ASCII.GetBytes("data")); $w.Write([int]$data.Length); $w.Write($data)
  $w.Flush()
  New-Item -ItemType Directory -Path (Split-Path -Parent $Path) -Force | Out-Null
  [IO.File]::WriteAllBytes($Path, $ms.ToArray())
}

function Invoke-ImportBatch {
  param([string]$Kind, [string]$Ext, [scriptblock]$NewFile, [scriptblock]$OpenManage, [scriptblock]$AfterImport)
  Write-Host ("  [import] {0}" -f $Kind) -ForegroundColor Cyan
  $sandbox = New-Sandbox ("import-" + $Kind)
  Write-SandboxAudioConfig $sandbox
  $root = Join-Path $sandbox "VoLum"
  $settingsPath = Join-Path $root "volum-settings.json"
  $contentPath = Join-Path $root "content\volum-content.json"
  $cap = Join-Path $sandbox "capture"
  New-Item -ItemType Directory -Path $cap -Force | Out-Null

  $first = Invoke-VoLumRun -SandboxRoot $sandbox
  Assert-True "[$Kind] first launch opened a window" $first.started
  $settings = Read-Json $settingsPath
  if (-not $settings) { Assert-True "[$Kind] first launch wrote volum-settings.json" $false; return }
  $settings | Add-Member -NotePropertyName volumUiMode -NotePropertyValue "build" -Force
  $settings | Add-Member -NotePropertyName buildTipSeen -NotePropertyValue $true -Force
  $settings | ConvertTo-Json -Depth 60 | Set-Content $settingsPath -Encoding UTF8

  $src = Join-Path $sandbox "picked"
  $stem = "Cab_XY_asdasd_Studio_412_Brit_V30_D57"
  $files = @(
    (Join-Path $src "$($stem)_1.$Ext"),
    (Join-Path $src "$($stem)_2.$Ext"),
    (Join-Path $src "$($stem)_3.$Ext"),
    (Join-Path $src "Copy of take 1.$Ext"),
    (Join-Path $src "other\$($stem)_1.$Ext"))
  & $NewFile $files[0] 1
  & $NewFile $files[1] 2
  & $NewFile $files[2] 3
  Copy-Item -LiteralPath $files[0] -Destination $files[3]
  & $NewFile $files[4] 4

  $run = Invoke-VoLumRun -SandboxRoot $sandbox -SettleSec 7 `
    -Environment @{ VOLUM_IMPORT_OPEN_PATHS = ($files -join "|"); VOLUM_SELF_CAPTURE_DIR = $cap } -Drive {
    param($proc)
    $h = [VoLumE2eUi]::PlugWindow($proc.MainWindowHandle)
    if ($h -eq [IntPtr]::Zero) { throw "no IPlugWndClass child under the main window" }
    & $OpenManage $h
    Save-PackShot $cap "07-import-$Kind-manage"
    $ui = $script:ImportUi
    [VoLumE2eUi]::Click($h, $ui.importBtn[0], $ui.importBtn[1]); Start-Sleep -Milliseconds 1500
    Save-PackShot $cap "07-import-$Kind-done"
    if ($AfterImport) { & $AfterImport $h }
  }
  Assert-True "[$Kind] app opened a window" $run.started
  Assert-True "[$Kind] app closed gracefully" $run.graceful

  $reg = Read-Json $contentPath
  $items = @(if ($reg) { if ($Kind -eq "IR") { $reg.irLibrary } else { $reg.customPedals } })
  $names = @($items | ForEach-Object { $_.name })
  Assert-Equal "[$Kind] four of five picked files imported (only the identical copy skipped)" 4 $items.Count
  Assert-Equal "[$Kind] every imported name is distinct" $items.Count (@($names | Sort-Object -Unique)).Count
  Assert-True "[$Kind] every name fits 24 bytes" (
    @($names | Where-Object { [Text.Encoding]::UTF8.GetByteCount($_) -gt 24 }).Count -eq 0) ($names -join " / ")
  foreach ($n in 1..3) {
    Assert-True "[$Kind] the _$n file keeps its own ending" (
      @($names | Where-Object { $_ -like "*_$n" }).Count -ge 1) ($names -join " / ")
  }
  Assert-True "[$Kind] the same-name different file got a number" (
    @($names | Where-Object { $_ -like "* 2" }).Count -eq 1) ($names -join " / ")
  $shas = @($items | ForEach-Object { Get-FileSha (Get-StoredFile $root $_.path) })
  Assert-Equal "[$Kind] every entry has its own stored file" 4 (@($shas | Where-Object { $_ } | Sort-Object -Unique)).Count
  $wanted = @(0, 1, 2, 4 | ForEach-Object { Get-FileSha $files[$_] }) | Sort-Object
  Assert-Equal "[$Kind] stored bytes are the four distinct picks" ($wanted -join ",") (($shas | Sort-Object) -join ",")
  if ($Kind -eq "IR" -and $items.Count -ge 1) {
    # Positive control: the first imported IR loads on the cab it was double-clicked for.
    $settings = Read-Json $settingsPath
    $lane = $settings.amps.PSObject.Properties.Name[$settings.lastAmpIdx]
    Assert-Equal "[IR] double-clicked import is the active IR" $items[0].id $settings.amps.$lane.activeIrId
  }
  if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
}

function Test-Import {
  Write-Host "`n[import] Manage > Add keeps long near-identical files apart" -ForegroundColor Cyan
  $ui = $script:ImportUi
  Invoke-ImportBatch -Kind "IR" -Ext "wav" -NewFile { param($p, $s) New-TestWav $p $s } -OpenManage {
    param($h)
    [VoLumE2eUi]::Click($h, $ui.irCab[0], $ui.irCab[1]); Start-Sleep -Milliseconds 500
    Save-PackShot $cap "07-import-IR-menu"
    [VoLumE2eUi]::Click($h, $ui.irManage[0], $ui.irManage[1]); Start-Sleep -Milliseconds 600
  } -AfterImport {
    param($h)
    [VoLumE2eUi]::DoubleClick($h, $ui.firstRow[0], $ui.firstRow[1]); Start-Sleep -Milliseconds 1500
    Save-PackShot $cap "07-import-IR-chip"
  }
  $pedalSrc = Join-Path (Split-Path -Parent $slnDir) "rigs\PrePedals\FX-Minotaur-Klon-1.nam"
  Invoke-ImportBatch -Kind "pedal" -Ext "nam" -NewFile {
    param($p, $s)
    New-Item -ItemType Directory -Path (Split-Path -Parent $p) -Force | Out-Null
    [byte[]]$bytes = [IO.File]::ReadAllBytes($pedalSrc) + [byte[]](@(0x20) * $s)
    [IO.File]::WriteAllBytes($p, $bytes)
  } -OpenManage {
    param($h)
    # Signal Board NAM 1 capture chip opens the pedal chooser directly in one click.
    [VoLumE2eUi]::Click($h, $ui.nam1[0], $ui.nam1[1]); Start-Sleep -Milliseconds 600
    Save-PackShot $cap "07-import-pedal-menu"
    [VoLumE2eUi]::Click($h, $ui.pedalManage[0], $ui.pedalManage[1]); Start-Sleep -Milliseconds 600
  }
}

# --------------------------------------------------------------------------
# Scenario: Master Volume fader end-to-end in PLAY and BUILD over DirectSound
#
# Feeds a generated stereo 48 kHz tone on channel 2 (Right) into the default
# Windows playback device (VB-Cable on CI) while VoLum reads channel 2 (in1=2)
# and routes output to channel 1 (out1=1, out2=1) to prevent loopback feedback.
# Drives drag, 0.0 dB double-click snap, MUTE, OFF (-40 dB), live twin stereo
# OUT meter response, restart persistence, and preset isolation. Optional
# -VideoOut encodes the captured OpenGL frames into an H.264 MP4 via ffmpeg.
# --------------------------------------------------------------------------
function New-StereoRightToneWav {
  param([string]$Path, [int]$Seconds = 20, [int]$SampleRate = 48000)
  $numSamples = $Seconds * $SampleRate
  $dataBytes = $numSamples * 4 # stereo 16-bit PCM
  $buf = New-Object byte[] (44 + $dataBytes)
  $ms = New-Object System.IO.MemoryStream (,$buf)
  $bw = New-Object System.IO.BinaryWriter $ms
  try {
    $bw.Write([Text.Encoding]::ASCII.GetBytes("RIFF"))
    $bw.Write([int](36 + $dataBytes))
    $bw.Write([Text.Encoding]::ASCII.GetBytes("WAVEfmt "))
    $bw.Write([int]16)          # PCM chunk size
    $bw.Write([int16]1)         # PCM format
    $bw.Write([int16]2)         # 2 channels (L silent, R tone)
    $bw.Write([int]$SampleRate)
    $bw.Write([int]($SampleRate * 4))
    $bw.Write([int16]4)         # block align
    $bw.Write([int16]16)        # bits per sample
    $bw.Write([Text.Encoding]::ASCII.GetBytes("data"))
    $bw.Write([int]$dataBytes)
    $twoPi = 2.0 * [Math]::PI
    for ($i = 0; $i -lt $numSamples; $i++) {
      $t = $i / [double]$SampleRate
      # Gentle 1.6 Hz breath so the live OUT meters move instead of sitting static.
      $env = 0.65 + 0.35 * [Math]::Sin($twoPi * 1.6 * $t)
      $sig = 0.55 * [Math]::Sin($twoPi * 220.0 * $t) +
             0.30 * [Math]::Sin($twoPi * 330.0 * $t) +
             0.15 * [Math]::Sin($twoPi * 440.0 * $t)
      $sampleR = [int16][Math]::Round([Math]::Max(-1.0, [Math]::Min(1.0, 0.36 * $env * $sig)) * 32767.0)
      $bw.Write([int16]0)       # Ch 1 (Left): silence
      $bw.Write($sampleR)       # Ch 2 (Right): generated tone
    }
  }
  finally {
    $bw.Dispose()
    $ms.Dispose()
  }
  [IO.File]::WriteAllBytes($Path, $buf)
}

function Request-SelfCaptureBmp {
  param([string]$CaptureDir, [string]$Stem, [int]$TimeoutMs = 4000)
  $done = Join-Path $CaptureDir "done.txt"
  $bmp = Join-Path $CaptureDir "$Stem.bmp"
  Remove-Item $done -Force -ErrorAction SilentlyContinue
  Remove-Item $bmp -Force -ErrorAction SilentlyContinue
  [IO.File]::WriteAllText((Join-Path $CaptureDir "request.txt"), $Stem)
  $until = (Get-Date).AddMilliseconds($TimeoutMs)
  while ((Get-Date) -lt $until) {
    if ((Test-Path $done) -and ((Get-Content $done -Raw -ErrorAction SilentlyContinue) -like "$Stem.bmp *") -and (Test-Path $bmp)) {
      return $bmp
    }
    Start-Sleep -Milliseconds 25
  }
  return $null
}

function Measure-LitMeterPixels {
  param([string]$BmpPath, [double]$Cx0, [double]$Cy0, [double]$Cx1, [double]$Cy1)
  if (-not $BmpPath -or -not (Test-Path $BmpPath)) { return -1 }
  Add-Type -AssemblyName System.Drawing
  $bmp = New-Object System.Drawing.Bitmap $BmpPath
  try {
    $sx = $bmp.Width / 900.0
    $sy = $bmp.Height / 600.0
    $x0 = [Math]::Max(0, [Math]::Min($bmp.Width - 1, [int][Math]::Round($Cx0 * $sx)))
    $x1 = [Math]::Max(0, [Math]::Min($bmp.Width - 1, [int][Math]::Round($Cx1 * $sx)))
    $y0 = [Math]::Max(0, [Math]::Min($bmp.Height - 1, [int][Math]::Round($Cy0 * $sy)))
    $y1 = [Math]::Max(0, [Math]::Min($bmp.Height - 1, [int][Math]::Round($Cy1 * $sy)))
    $lit = 0
    for ($y = $y0; $y -le $y1; $y++) {
      for ($x = $x0; $x -le $x1; $x++) {
        $px = $bmp.GetPixel($x, $y)
        # Lit segments are VoLum GOLD (252,222,145), AMBER (232,168,92), or DANGER (228,92,80).
        # Dim unlit segments and the subtle gain-ceiling wash stay well below R=110.
        if (($px.R -ge 140 -and $px.G -ge 105) -or ($px.R -ge 170 -and $px.G -le 95 -and $px.B -le 95)) {
          $lit++
        }
      }
    }
    return $lit
  }
  finally {
    $bmp.Dispose()
  }
}

function Measure-UnityDiamondPixels {
  param([string]$BmpPath, [double]$Cx0, [double]$Cy0, [double]$Cx1, [double]$Cy1)
  if (-not $BmpPath -or -not (Test-Path $BmpPath)) { return -1 }
  Add-Type -AssemblyName System.Drawing
  $bmp = New-Object System.Drawing.Bitmap $BmpPath
  try {
    $sx = $bmp.Width / 900.0
    $sy = $bmp.Height / 600.0
    $x0 = [Math]::Max(0, [Math]::Min($bmp.Width - 1, [int][Math]::Round($Cx0 * $sx)))
    $x1 = [Math]::Max(0, [Math]::Min($bmp.Width - 1, [int][Math]::Round($Cx1 * $sx)))
    $y0 = [Math]::Max(0, [Math]::Min($bmp.Height - 1, [int][Math]::Round($Cy0 * $sy)))
    $y1 = [Math]::Max(0, [Math]::Min($bmp.Height - 1, [int][Math]::Round($Cy1 * $sy)))
    $bright = 0
    for ($y = $y0; $y -le $y1; $y++) {
      for ($x = $x0; $x -le $x1; $x++) {
        $px = $bmp.GetPixel($x, $y)
        # Unity detent diamond is GOLD (252,222,145) only at 0.0 dB unmuted; otherwise CORNER (200,162,78).
        if ($px.R -ge 225 -and $px.G -ge 195) {
          $bright++
        }
      }
    }
    return $bright
  }
  finally {
    $bmp.Dispose()
  }
}

function Test-MasterVolume {
  Write-Host "`n[mastervolume] Master Volume fader end-to-end in PLAY and BUILD (drag, 0 dB snap, MUTE, meters, persistence)" -ForegroundColor Cyan
  if ($Scenario -eq "all" -and -not $RequireAudio) {
    Write-Host "  SKIP  pass -Scenario mastervolume or -RequireAudio to run live audio fader checks (uses default Windows audio devices)" -ForegroundColor Yellow
    return
  }
  $sandbox = New-Sandbox "mastervolume"
  $root = Join-Path $sandbox "VoLum"
  $capDir = Join-Path $sandbox "capture"
  $framesDir = Join-Path $sandbox "frames"
  New-Item -ItemType Directory -Path $capDir, $framesDir -Force | Out-Null

  # DirectSound on Default Device with Ch 2 input (generated tone) and Ch 1 output (zero feedback).
  @("[audio]", "driver=0", "indev=Default Device", "outdev=Default Device", "in1=2", "out1=1", "out2=1",
    "buffer=512", "sr=48000") | Set-Content (Join-Path $root "settings.ini") -Encoding ASCII

  $wavPath = Join-Path $sandbox "tone-right.wav"
  New-StereoRightToneWav -Path $wavPath -Seconds 20 -SampleRate 48000

  $script:mvFrameIdx = 0
  $script:mvLastBmp = $null
  $captureFrame = {
    param([int]$Count = 1, [string]$SaveShot = "")
    $script:mvLastBmp = $null
    for ($i = 0; $i -lt $Count; $i++) {
      $stem = ("frame_{0:D5}" -f $script:mvFrameIdx)
      $bmp = Request-SelfCaptureBmp -CaptureDir $capDir -Stem $stem
      if ($bmp) {
        $dst = Join-Path $framesDir ("frame_{0:D5}.bmp" -f $script:mvFrameIdx)
        Move-Item -LiteralPath $bmp -Destination $dst -Force
        $script:mvLastBmp = $dst
        $script:mvFrameIdx++
        if ($SaveShot -and $i -eq ($Count - 1) -and $ShotsDir) {
          Add-Type -AssemblyName System.Drawing
          New-Item -ItemType Directory -Path $ShotsDir -Force | Out-Null
          $img = [System.Drawing.Image]::FromFile($dst)
          try { $img.Save((Join-Path $ShotsDir "$SaveShot.png"), [System.Drawing.Imaging.ImageFormat]::Png) }
          finally { $img.Dispose() }
        }
      }
    }
  }
  $dragCaptured = {
    param([IntPtr]$Plug, [int]$X, [int]$Y0, [int]$Y1, [int]$Steps = 8, [string]$SaveShot = "")
    [VoLumE2eUi]::MouseDown($Plug, $X, $Y0)
    for ($s = 1; $s -le $Steps; $s++) {
      $y = [int][Math]::Round($Y0 + ($Y1 - $Y0) * ($s / [double]$Steps))
      [VoLumE2eUi]::MouseMove($Plug, $X, $y, $true)
      if ($VideoOut) { & $captureFrame 1 }
      else { Start-Sleep -Milliseconds 35 }
    }
    [VoLumE2eUi]::MouseUp($Plug, $X, $Y1)
    if ($VideoOut) { & $captureFrame 4 $SaveShot }
    else { Start-Sleep -Milliseconds 250; & $captureFrame 1 $SaveShot }
  }

  $metrics = [ordered]@{}
  try {
    $played = [VoLumE2eUi]::PlayWavLoop($wavPath)
    Assert-True "generated stereo-right tone started via WinMM PlaySound" $played
    Start-Sleep -Milliseconds 400

    $run1 = Invoke-VoLumRun -SandboxRoot $sandbox -SettleSec 4 -Environment @{ VOLUM_SELF_CAPTURE_DIR = $capDir } -Drive {
      param($proc)
      $plug = [VoLumE2eUi]::PlugWindow($proc.MainWindowHandle)
      if ($plug -eq [IntPtr]::Zero) { throw "IPlugWndClass not found" }

      # --- PHASE 1: PLAY VIEW (fresh install opens on PLAY) ---
      & $captureFrame ($(if ($VideoOut) { 10 } else { 2 })) "01-play-unity"
      $metrics.playLitUnity = Measure-LitMeterPixels $script:mvLastBmp 834 518 848 552
      $metrics.playDiamondUnity = Measure-UnityDiamondPixels $script:mvLastBmp 821 507 826 512

      # Drag PLAY fader down from 0 dB (510) to ~-20 dB (536)
      & $dragCaptured $plug 841 510 536 8 "02-play-drag-down"
      # Drag PLAY fader up to +6 dB (498)
      & $dragCaptured $plug 841 536 498 8 "03-play-boost"
      # Drag PLAY fader down to -24 dB (538)
      & $dragCaptured $plug 841 498 538 8 ""
      $metrics.playDiamondDragged = Measure-UnityDiamondPixels $script:mvLastBmp 821 507 826 512

      # Double-click PLAY fader -> snap to 0.0 dB unity detent
      [VoLumE2eUi]::DoubleClick($plug, 841, 538)
      Start-Sleep -Milliseconds 650
      & $captureFrame ($(if ($VideoOut) { 8 } else { 1 })) "04-play-snap-unity"
      $metrics.playLitSnapped = Measure-LitMeterPixels $script:mvLastBmp 834 518 848 552
      $metrics.playDiamondSnapped = Measure-UnityDiamondPixels $script:mvLastBmp 821 507 826 512

      # Click PLAY MUTE (850, 580) -> red MUTED + zero meters
      [VoLumE2eUi]::Click($plug, 850, 580)
      Start-Sleep -Milliseconds 500
      & $captureFrame ($(if ($VideoOut) { 10 } else { 1 })) "05-play-muted"
      $metrics.playLitMuted = Measure-LitMeterPixels $script:mvLastBmp 834 518 848 552

      # Click PLAY MUTE again -> unmute, meters return
      [VoLumE2eUi]::Click($plug, 850, 580)
      Start-Sleep -Milliseconds 450
      & $captureFrame ($(if ($VideoOut) { 8 } else { 1 })) "06-play-unmuted"
      $metrics.playLitUnmuted = Measure-LitMeterPixels $script:mvLastBmp 834 518 848 552

      # --- PHASE 2: SWITCH TO BUILD VIEW (ModeToggle at 743, 23) ---
      [VoLumE2eUi]::Click($plug, 743, 23)
      Start-Sleep -Milliseconds 500
      & $captureFrame ($(if ($VideoOut) { 10 } else { 2 })) "07-build-unity"
      $metrics.buildLitUnity = Measure-LitMeterPixels $script:mvLastBmp 827 454 843 511
      $metrics.buildDiamondUnity = Measure-UnityDiamondPixels $script:mvLastBmp 813 442 818 448

      # Drag BUILD fader down from 0 dB (445) to OFF (-40 dB, 507)
      & $dragCaptured $plug 835 445 507 10 ""
      Start-Sleep -Milliseconds 450
      & $captureFrame ($(if ($VideoOut) { 8 } else { 1 })) "08-build-off"
      # Check upper uncovered slot (423..496) while cap sits at OFF (500..514)
      $metrics.buildLitOff = Measure-LitMeterPixels $script:mvLastBmp 827 423 843 496

      # Drag BUILD fader up to +6 dB (428) then down to -12 dB (472)
      & $dragCaptured $plug 835 507 428 10 "09-build-boost"
      & $dragCaptured $plug 835 428 472 8 "10-build-minus12"
      $metrics.buildDiamondDragged = Measure-UnityDiamondPixels $script:mvLastBmp 813 442 818 448

      # Double-click BUILD fader -> snap to 0.0 dB unity detent
      [VoLumE2eUi]::DoubleClick($plug, 835, 472)
      Start-Sleep -Milliseconds 650
      & $captureFrame ($(if ($VideoOut) { 8 } else { 1 })) "11-build-snap-unity"
      $metrics.buildLitSnapped = Measure-LitMeterPixels $script:mvLastBmp 827 454 843 511
      $metrics.buildDiamondSnapped = Measure-UnityDiamondPixels $script:mvLastBmp 813 442 818 448

      # Click BUILD MUTE (846, 544) -> red MUTED + zero meters
      [VoLumE2eUi]::Click($plug, 846, 544)
      Start-Sleep -Milliseconds 500
      & $captureFrame ($(if ($VideoOut) { 10 } else { 1 })) "12-build-muted"
      $metrics.buildLitMuted = Measure-LitMeterPixels $script:mvLastBmp 827 454 843 511

      # Click BUILD MUTE again -> unmute
      [VoLumE2eUi]::Click($plug, 846, 544)
      Start-Sleep -Milliseconds 450
      & $captureFrame ($(if ($VideoOut) { 6 } else { 1 })) "13-build-unmuted"
      $metrics.buildLitUnmuted = Measure-LitMeterPixels $script:mvLastBmp 827 454 843 511

      # Drag BUILD fader to non-unity (~-7.6 dB) so persistence is proven across restart
      & $dragCaptured $plug 835 445 462 6 "14-build-persisted"
      & $captureFrame ($(if ($VideoOut) { 8 } else { 1 }))
      return "ok"
    }

    Assert-True "mastervolume launch 1 opened" $run1.started
    Assert-True "mastervolume launch 1 drive completed" ($run1.drive -eq "ok")
    Assert-True "mastervolume launch 1 closed gracefully" $run1.graceful

    $logPath = Join-Path $root "volum.log"
    if (Test-Path $logPath) {
      Write-Host "  volum.log (audio open):" -ForegroundColor DarkGray
      Get-Content $logPath | Where-Object { $_ -match "audio|stream|device|startup|rigs" } | Select-Object -First 8 |
        ForEach-Object { Write-Host ("    {0}" -f $_) -ForegroundColor DarkGray }
    }

    Write-Host ("  meter lit pixels: PLAY(unity={0}, snap={1}, mute={2}, unmute={3}) BUILD(unity={4}, off={5}, snap={6}, mute={7}, unmute={8})" -f
      $metrics.playLitUnity, $metrics.playLitSnapped, $metrics.playLitMuted, $metrics.playLitUnmuted,
      $metrics.buildLitUnity, $metrics.buildLitOff, $metrics.buildLitSnapped, $metrics.buildLitMuted, $metrics.buildLitUnmuted) -ForegroundColor DarkGray
    Write-Host ("  0 dB diamond gold pixels: PLAY(unity={0}, dragged={1}, snap={2}) BUILD(unity={3}, dragged={4}, snap={5})" -f
      $metrics.playDiamondUnity, $metrics.playDiamondDragged, $metrics.playDiamondSnapped,
      $metrics.buildDiamondUnity, $metrics.buildDiamondDragged, $metrics.buildDiamondSnapped) -ForegroundColor DarkGray

    Assert-True "PLAY live stereo OUT meter lit at 0.0 dB (DirectSound + generated tone)" ($metrics.playLitUnity -gt 0) ("lit=$($metrics.playLitUnity)")
    Assert-True "PLAY 0 dB unity diamond lit at 0.0 dB" ($metrics.playDiamondUnity -gt 0) ("gold=$($metrics.playDiamondUnity)")
    Assert-Equal "PLAY drag moved fader off 0.0 dB unity detent" 0 $metrics.playDiamondDragged
    Assert-True "PLAY double-click snapped back to 0.0 dB unity detent" ($metrics.playDiamondSnapped -gt 0) ("gold=$($metrics.playDiamondSnapped)")
    Assert-True "PLAY double-click snapped back to live 0.0 dB meter" ($metrics.playLitSnapped -gt 0) ("lit=$($metrics.playLitSnapped)")
    Assert-Equal "PLAY MUTE zeroes twin OUT meters" 0 $metrics.playLitMuted
    Assert-True "PLAY unmute restores live OUT meters" ($metrics.playLitUnmuted -gt 0) ("lit=$($metrics.playLitUnmuted)")
    Assert-True "BUILD live stereo OUT meter lit at 0.0 dB" ($metrics.buildLitUnity -gt 0) ("lit=$($metrics.buildLitUnity)")
    Assert-True "BUILD 0 dB unity diamond lit at 0.0 dB" ($metrics.buildDiamondUnity -gt 0) ("gold=$($metrics.buildDiamondUnity)")
    Assert-Equal "BUILD fader dragged to OFF zeroes twin OUT meters" 0 $metrics.buildLitOff
    Assert-Equal "BUILD drag moved fader off 0.0 dB unity detent" 0 $metrics.buildDiamondDragged
    Assert-True "BUILD double-click snapped back to 0.0 dB unity detent" ($metrics.buildDiamondSnapped -gt 0) ("gold=$($metrics.buildDiamondSnapped)")
    Assert-True "BUILD double-click snapped back to live 0.0 dB meter" ($metrics.buildLitSnapped -gt 0) ("lit=$($metrics.buildLitSnapped)")
    Assert-Equal "BUILD MUTE zeroes twin OUT meters" 0 $metrics.buildLitMuted
    Assert-True "BUILD unmute restores live OUT meters" ($metrics.buildLitUnmuted -gt 0) ("lit=$($metrics.buildLitUnmuted)")

    $settings1 = Read-Json (Join-Path $root "volum-settings.json")
    Assert-True "volum-settings.json written after mastervolume pass" ($null -ne $settings1)
    if ($settings1) {
      $mv1 = [double]$settings1.masterVolume
      Assert-True ("persisted non-unity masterVolume after drag ({0:F1} dB)" -f $mv1) ($mv1 -lt -1.5 -and $mv1 -gt -25.0)
      Assert-Equal "persisted masterMute is false after unmute" $false $settings1.masterMute
      Assert-Equal "ended in BUILD view" "build" $settings1.volumUiMode
    }

    # --- PHASE 3: RELAUNCH PERSISTENCE + PRESET/SOUND ISOLATION ---
    $run2 = Invoke-VoLumRun -SandboxRoot $sandbox -SettleSec 3 -Drive {
      param($proc)
      $plug = [VoLumE2eUi]::PlugWindow($proc.MainWindowHandle)
      if ($plug -eq [IntPtr]::Zero) { throw "IPlugWndClass not found on relaunch" }
      # Switch to PLAY and click Sound 01 (SLO Crunch) to prove sound/preset recall keeps masterVolume
      [VoLumE2eUi]::Click($plug, 743, 23)
      Start-Sleep -Milliseconds 400
      [VoLumE2eUi]::Click($plug, 780, 175)
      Start-Sleep -Milliseconds 600
      return "ok"
    }
    Assert-True "mastervolume relaunch opened" $run2.started
    Assert-True "mastervolume relaunch closed gracefully" $run2.graceful
    $settings2 = Read-Json (Join-Path $root "volum-settings.json")
    if ($settings1 -and $settings2) {
      Assert-True ("Sound recall changed active preset ({0} -> {1})" -f $settings1.volumActivePresetId, $settings2.volumActivePresetId) ($settings2.volumActivePresetId -ne $settings1.volumActivePresetId)
      $diffDb = [Math]::Abs([double]$settings2.masterVolume - [double]$settings1.masterVolume)
      Assert-True ("masterVolume survives restart and Sound recall ({0:F1} -> {1:F1} dB)" -f $settings1.masterVolume, $settings2.masterVolume) ($diffDb -lt 0.05)
      Assert-Equal "masterMute survives restart and Sound recall" $settings1.masterMute $settings2.masterMute
    }

    # --- PHASE 4: DOUBLE-CLICK 0.0 dB SNAP PERSISTED IN SETTINGS ---
    # Launch 3 opens in PLAY at the persisted non-unity level (~-7.6 dB); double-clicking
    # the PLAY fader must snap masterVolume to exact 0.0 dB and persist it on close.
    $run3 = Invoke-VoLumRun -SandboxRoot $sandbox -SettleSec 3 -Drive {
      param($proc)
      $plug = [VoLumE2eUi]::PlugWindow($proc.MainWindowHandle)
      if ($plug -eq [IntPtr]::Zero) { throw "IPlugWndClass not found on snap launch" }
      [VoLumE2eUi]::DoubleClick($plug, 841, 520)
      Start-Sleep -Milliseconds 500
      return "ok"
    }
    Assert-True "mastervolume snap launch opened" $run3.started
    Assert-True "mastervolume snap launch closed gracefully" $run3.graceful
    $settings3 = Read-Json (Join-Path $root "volum-settings.json")
    if ($settings3) {
      $mv3 = [double]$settings3.masterVolume
      Assert-True ("double-click snap persisted exact 0.0 dB ({0:F2} dB)" -f $mv3) ([Math]::Abs($mv3) -lt 0.05)
    }

    if ($VideoOut) {
      $vidDir = Split-Path -Parent $VideoOut
      if ($vidDir) { New-Item -ItemType Directory -Path $vidDir -Force | Out-Null }
      $ffmpeg = (Get-Command ffmpeg -ErrorAction SilentlyContinue | Select-Object -First 1).Source
      Assert-True "ffmpeg available to encode video" ([bool]$ffmpeg)
      if ($ffmpeg -and $script:mvFrameIdx -gt 0) {
        $prevEap = $ErrorActionPreference
        $ffExit = 1
        try {
          $ErrorActionPreference = "Continue"
          $ffOut = & $ffmpeg -y -framerate 10 -i (Join-Path $framesDir "frame_%05d.bmp") `
            -vf "scale=trunc(iw/2)*2:trunc(ih/2)*2" -c:v libx264 -pix_fmt yuv420p -crf 20 -movflags +faststart $VideoOut 2>&1
          $ffExit = $LASTEXITCODE
          $ffOut | Select-Object -Last 6 | Out-Host
        }
        finally {
          $ErrorActionPreference = $prevEap
        }
        $vidOk = ($ffExit -eq 0) -and (Test-Path $VideoOut) -and ((Get-Item $VideoOut).Length -gt 1024)
        Assert-True ("encoded video {0} ({1} frames)" -f $VideoOut, $script:mvFrameIdx) $vidOk
      }
    }
  }
  finally {
    try { [VoLumE2eUi]::StopWav() } catch {}
    if (-not $KeepSandbox) { Remove-Item $sandbox -Recurse -Force -ErrorAction SilentlyContinue }
  }
}

# --------------------------------------------------------------------------

Get-Process -Name VoLum, VoLum_x64 -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 300

Write-Host ("VoLum standalone end-to-end scenarios") -ForegroundColor White
Write-Host ("  exe:  {0}" -f $Exe)
Write-Host ("  seed: {0}" -f $SeedFrom)

if ($Scenario -in @("all", "fresh")) { Test-Fresh }
if ($Scenario -in @("all", "roundtrip")) { Test-Roundtrip }
if ($Scenario -in @("all", "custom")) { Test-CustomLane }
if ($Scenario -in @("all", "brokenrefs")) { Test-BrokenRefs }
if ($Scenario -in @("all", "future")) { Test-FutureSchema }
if ($Scenario -in @("all", "upgrade")) { Test-Upgrade }
if ($Scenario -in @("all", "presets")) { Test-PresetMemory }
if ($Scenario -in @("all", "corrupt")) { Test-Corrupt }
if ($Scenario -in @("all", "samplerate")) { Test-SampleRate }
if ($Scenario -in @("all", "savedialog")) { Test-SaveDialog }
if ($Scenario -in @("all", "pack")) { Test-Pack }
if ($Scenario -in @("all", "packrestore")) { Test-PackRestore }
if ($Scenario -in @("all", "chrome")) { Test-Chrome }
if ($Scenario -in @("all", "midi")) { Test-Midi }
if ($Scenario -in @("all", "import")) { Test-Import }
if ($Scenario -in @("all", "mastervolume")) { Test-MasterVolume }

Write-Host ""
if ($script:Failures.Count -eq 0) {
  Write-Host ("ALL PASS  {0} checks" -f $script:Checks) -ForegroundColor Green
  exit 0
}
Write-Host ("FAILED  {0} of {1} checks" -f $script:Failures.Count, $script:Checks) -ForegroundColor Red
$script:Failures | ForEach-Object { Write-Host ("  - {0}" -f $_) -ForegroundColor Red }
exit 1
