# Builds and verifies one Fixmere release; stops at the first failure.
# Usage: powershell -ExecutionPolicy Bypass -File tools\release\release.ps1 -Version 0.9.0 -Previous 2026.11.18.1 -Edition Public
#   -Version   the new version; resources\build_version.hpp, version.rc2, both manifests and release-notes\<Version>.txt must already say it.
#   -Previous  the release whose build\NativeUnifiedArchiveWorkspace-<Previous> and ...Packed-<Previous> folders are reused.
#              Leave it out for a clean public build from the verified public seed (see README.md).
#   -LocalTest  public edition without the maintainer's update key: a throwaway key signs SHA256SUMS and the
#               receipt says local-test, so scan-release.ps1 and upload.ps1 refuse it. For contributors.
param([Parameter(Mandatory)][ValidatePattern('^\d+\.\d+\.\d+(\.[1-9]\d*)?$')][string]$Version,
      [ValidatePattern('^\d+\.\d+\.\d+(\.\d+)?$')][string]$Previous,
      [ValidateSet('Public', 'Private')][string]$Edition,
      [switch]$LocalTest)
if (-not $Edition) { throw 'Specify -Edition Public or -Edition Private' }
$Edition = if ($Edition -ieq 'Public') { 'Public' } else { 'Private' }
if ($LocalTest -and $Edition -cne 'Public') { throw '-LocalTest is for the Public edition' }
if ($Edition -ceq 'Public' -and $Version -ceq '0.9.9.6' -and $Previous -ceq '0.9.9.5') { $Previous = '' }
if (-not $Previous -and $Edition -cne 'Public') { throw 'The Private edition needs -Previous' }
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\release-scan-common.ps1"
Assert-ReleasePythonEnvironment
Set-ReleaseEdition $Edition
$here = $PSScriptRoot
$suite = (Resolve-Path "$here\..\..").Path
$work = Join-Path $suite "build\Release-$Version"
$keyFile = ''; $sourceTree = $null
$publicTree = Join-Path $suite "build\pub-$Version" # short: unit fixtures under it come close to the 260-character path limit
$published = Join-Path $suite "build\Fixmere-Release-$Version"
$out = Join-Path $work 'Downloads'
if ($Edition -ceq 'Private' -and -not (Test-Path "$suite\resources\publisher_private.hpp" -PathType Leaf)) {
  throw 'The Private edition requires the local publisher header'
}
$updateKey = "$suite\resources\update_signing_key.private"
if ($Edition -ceq 'Public' -and -not $LocalTest -and (!(Test-Path -LiteralPath $updateKey -PathType Leaf) -or
    !(Test-Path -LiteralPath "$suite\resources\update_public_key.inc" -PathType Leaf))) {
  throw 'Missing update key pair. Restore it or, for first use only, run update_sign.exe make-key resources\update_signing_key.private resources\update_public_key.inc'
}
$env:FIXMERE_RELEASE_VERSION = $Version
$env:FIXMERE_RELEASE_PREVIOUS = $Previous
$env:FIXMERE_LOCAL_TEST = if ($LocalTest) { '1' } else { '' } # only then may the old-name scan be skipped
Set-Location $suite
# No test may reach the settings, logs or reports of the person who builds.
$env:LOCALAPPDATA = "$work\LocalAppData"
$buildClock = [Diagnostics.Stopwatch]::StartNew()
$passedSteps = [Collections.Generic.List[string]]::new() # recorded in BUILD-RESULT.json
# Each step prints its minutes, so a slow step shows in the log.
function Step($name, [scriptblock]$body) { $clock = [Diagnostics.Stopwatch]::StartNew(); "== $name"; & $body; $passedSteps.Add($name); "   ok: $name ({0:N1} min)" -f $clock.Elapsed.TotalMinutes }
function Py($script, [string[]]$more, $log) { Run python (@("`"$here\$script`"") + $more) $log }
# PowerShell 5.1 breaks quoted paths passed to "cmd /c" directly; Start-Process hands cmd /s the line unchanged.
# Wait for cmd itself, not its whole process tree: Start-Process -Wait also waits for Visual Studio's lingering vctip.exe.
# ($p.Handle is read first so ExitCode stays available after the wait.)
function BatchStart($script, [string[]]$arguments, $log) { $line = '/s /c ""' + $script + '" ' + (($arguments | ForEach-Object { '"' + $_ + '"' }) -join ' ') + '"'; $p = Start-Process cmd.exe -ArgumentList $line -NoNewWindow -PassThru -RedirectStandardOutput $log -RedirectStandardError "$log.err"; $null = $p.Handle; $p }
function Batch($script, [string[]]$arguments, $log) { $p = BatchStart $script $arguments $log; $p.WaitForExit(); $p.ExitCode }
function CmdStep($script, [string[]]$arguments, $log) { $code = Batch $script $arguments $log; if ($code -ne 0) { Get-Content $log, "$log.err" -Tail 5; throw "failed ($code): $script $arguments" } }

python "$here\check-7zip.py"; if ($LASTEXITCODE -ne 0) { throw '7-Zip version check failed' }
python "$here\check-version.py"; if ($LASTEXITCODE -ne 0) { throw 'version check failed' }
foreach ($folder in $work, $published, $publicTree, (Join-Path $suite "build\NativeUnifiedArchiveWorkspace-$Version"), (Join-Path $suite "build\NativeUnifiedArchivePacked-$Version")) { if (Test-Path $folder) { throw "$folder already exists; remove it or choose another version" } }
New-Item -ItemType Directory -Path $work, $env:LOCALAPPDATA | Out-Null
New-Item -ItemType Directory -Path $out, "$out\Tests" | Out-Null

# Fixmere Monitor (Apps\startup-process\process-ui) builds into its own build-<arch> folders, so it runs alongside the native build:
# both environment workers first (the app embeds their hashes), then the apps and their 18 suites. One cmd runs the chain.
$fixmere_monitorUi = (Resolve-Path "$suite\Apps\startup-process\process-ui").Path
$fixmere_monitorSteps = @(@('amd64 worker', 'fixmere_monitor-worker-amd64'), @('x86 worker', 'fixmere_monitor-worker-x86'), @('amd64', 'fixmere_monitor-amd64'), @('x86', 'fixmere_monitor-x86'))
# run.cmd uses %1 inside quoted paths, so its plain arguments go unquoted.
$fixmere_monitorChain = ($fixmere_monitorSteps | ForEach-Object { 'call "' + "$fixmere_monitorUi\run.cmd" + '" ' + $_[0] + ' >"' + "$work\$($_[1]).log" + '" 2>&1' }) -join ' && '
$fixmere_monitor = Start-Process cmd.exe -ArgumentList ('/s /c "' + $fixmere_monitorChain + '"') -NoNewWindow -PassThru -RedirectStandardOutput "$work\fixmere_monitor.log" -RedirectStandardError "$work\fixmere_monitor.log.err"; $null = $fixmere_monitor.Handle
# x64 and x86 build side by side: separate output folders, nothing shared. The suites below stay one architecture
# at a time, because some fixtures use fixed registry test keys.
Step 'native build X64 and X86' {
  $builds = foreach ($a in 'X64', 'X86') { [pscustomobject]@{ Arch = $a; Log = "$work\native-$a.log"; Process = BatchStart "$here\build-native.cmd" @($a, $work) "$work\native-$a.log" } }
  foreach ($b in $builds) { $b.Process.WaitForExit() }
  foreach ($b in $builds) { if ($b.Process.ExitCode -ne 0) { Get-Content $b.Log, "$($b.Log).err" -Tail 5; throw "failed ($($b.Process.ExitCode)): native build $($b.Arch)" } }
}
foreach ($a in 'X64', 'X86') {
  Step "native suites $a" { Py 'safe-suites.py' @($a) "$work\suite-$a.log" }
  Step "Home UI test $a" { $p = Start-Process "$work\Review\Native\$a\FixmereHome-preview.exe" -ArgumentList '--ui-test', "`"$work\home-ui-$a.log`"" -Wait -PassThru; Get-Content "$work\home-ui-$a.log" | Select-Object -First 1; if ($p.ExitCode -ne 0) { throw "Home UI test $a failed" } }
  Step "Fixmere Files build $a" { CmdStep "$here\build-files.cmd" @($a, "$work\Files\$a") "$work\files-$a.log" }
}
Step 'rebuilt programs carry the version' {
  $exes = Get-ChildItem "$work\Review\Native\X64", "$work\Review\Native\X86" -Filter 'Fixmere*.exe' | Where-Object Name -notlike '*-tests.exe' # unit-test programs carry no version
  $exes += Get-ChildItem "$work\Files\X64", "$work\Files\X86" -Filter '*.exe'
  $wrong = $exes | Where-Object { $_.VersionInfo.ProductVersion -ne $Version }
  if ($wrong) { $wrong | ForEach-Object { "   $($_.FullName): $($_.VersionInfo.ProductVersion)" }; throw 'programs with another version' }
  "   $($exes.Count) programs say $Version"
}
Step 'Fixmere Monitor build (started with the native build)' {
  $fixmere_monitor.WaitForExit()
  if ($fixmere_monitor.ExitCode -ne 0) { $last = $fixmere_monitorSteps | Where-Object { Test-Path "$work\$($_[1]).log" } | Select-Object -Last 1; Get-Content "$work\$($last[1]).log" -Tail 5; throw "failed ($($fixmere_monitor.ExitCode)): Fixmere Monitor run.cmd $($last[0])" }
  foreach ($a in 'amd64', 'x86') { if ((Select-String -Path "$work\fixmere_monitor-$a.log" -Pattern '^PASS').Count -lt 18) { throw "Fixmere Monitor suites $a incomplete (see $work\fixmere_monitor-$a.log)" } }
}
# Fixmere Startup (Startup Manager until 0.9.7) is rebuilt from its sources each release (until 0.9.6 the 13 Nov binary was carried forward).
foreach ($a in 'X64', 'X86') { Step "Fixmere Startup build $a" { CmdStep "$here\build-startup.cmd" @($a, "$work\Startup\$a") "$work\startup-$a.log" } }
foreach ($a in 'X64', 'X86') { Step "Fixmere Startup tests $a" { Py 'startup-suites.py' @($a, "`"$work\StartupTests\$a`"") "$work\startup-tests-$a.log" } }
Step 'Fixmere Files self-tests' { Py 'fixmere_files-selftest.py' @() "$work\fixmere_files-selftest.log" }
foreach ($a in 'X64', 'X86') { Step "review unit tests $a" { CmdStep "$suite\build-review-unit-tests.cmd" @($a, "$work\Unit\$a") "$work\unit-$a.log" } }
# Public tests the native suites do not cover. test_update_release.py signs and installs with throwaway keys.
Step 'Python release tests' {
  $tests = 'network_catalog_test', 'stage_home_workspace_test', 'test_portable_paths', 'test_public_drivers', 'test_public_seed', 'test_pe_payload', 'test_stage_archive_engine', 'test_legacy_scan', 'test_bridge', 'test_source_inputs', 'test_legacy_retirement', 'test_build_evidence', 'test_candidate_restricted', 'test_release_gates', 'test_load_flags' | ForEach-Object { "tests\$_.py" }
  $tests += 'tools\private\test_public_tree_scans.py', 'tools\private\test_legacy_terms.py', 'tests\test_release_scan.ps1'
  foreach ($test in $tests) {
    $log = "$work\py-$([IO.Path]::GetFileNameWithoutExtension($test)).log"
    if (-not (Test-Path -LiteralPath "$suite\$test")) {
      if (-not $LocalTest) { throw "release test missing: $test" } # a contributor's clone has no tests for private tools
      "   not in this source: $test"
    } elseif ($test -like '*.ps1') { Run powershell @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$suite\$test`"") $log }
    else { Run python @('-B', "`"$suite\$test`"") $log }
  }
  CmdStep "$here\build-update-sign.cmd" @($work) "$work\update-sign.log"
  Run python @('-B', "`"$suite\tests\test_update_release.py`"", "`"$work\update_sign.exe`"", "`"$work\update_install-tests.exe`"") "$work\py-update-release.log"
}
# The exported public source must build and pass on its own: in 0.9.9.4 it had been missing 23 files for several releases.
if ($Edition -ceq 'Public' -and -not $LocalTest) { # a contributor's clone already is the public source
  Step 'public source builds on its own' {
    $tree = $publicTree
    Run python @('-B', "`"$here\make-public-tree.py`"", "`"$tree`"") "$work\public-tree.log"
    # Hash the exported source before anything builds inside it.
    $lines = Get-ChildItem -LiteralPath $tree -Recurse -File | Where-Object { $_.FullName -notlike "$tree\.git\*" } |
      Sort-Object { $_.FullName.Substring($tree.Length).ToLowerInvariant() } |
      ForEach-Object { $_.FullName.Substring($tree.Length + 1).Replace('\', '/') + ' ' + (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash }
    $script:sourceTree = (Get-FileHash -InputStream ([IO.MemoryStream]::new([Text.Encoding]::UTF8.GetBytes(($lines -join "`n")))) -Algorithm SHA256).Hash
    $builds = foreach ($a in 'X64', 'X86') { [pscustomobject]@{ Arch = $a; Log = "$work\public-native-$a.log"; Process = BatchStart "$tree\build-review-native.cmd" @($a, "$tree\out\$a") "$work\public-native-$a.log" } }
    foreach ($b in $builds) { $b.Process.WaitForExit() }
    foreach ($b in $builds) { if ($b.Process.ExitCode -ne 0) { Get-Content $b.Log, "$($b.Log).err" -Tail 5; throw "failed ($($b.Process.ExitCode)): public source build $($b.Arch)" } }
    CmdStep "$tree\build-review-unit-tests.cmd" @('X64', "$tree\out\Unit") "$work\public-unit.log"
  }
}
# Fixmere PE (0.9.8.5): the hub and the PE Builder ship inside the runtime, so both are built before staging.
Step 'PE hub build' {
  CmdStep "$suite\tools\pe\build-hub.cmd" @($work, "$work\FixmerePE.exe") "$work\pe-hub.log"
  if ((Get-Item -LiteralPath "$work\FixmerePE.exe").VersionInfo.ProductVersion -ne $Version) { throw 'PE hub has another version' }
}
Step 'PE Builder build' {
  CmdStep "$suite\tools\pe\build-pe-builder.cmd" @($work, "$work\FixmerePEBuilder.exe") "$work\pe-builder.log"
  if ((Get-Item -LiteralPath "$work\FixmerePEBuilder.exe").VersionInfo.ProductVersion -ne $Version) { throw 'PE Builder has another version' }
}
Step 'stage' { Py 'stage.py' @() "$work\stage.log" }
# After staging, because the archive tests need the verified 7z.dll.
foreach ($a in 'X64', 'X86') { Step "Fixmere Files window and archive tests $a" { Py 'files-tests.py' @($a, "`"$work\Files\$a`"", "`"$work\FilesTests\$a`"", "`"$work\ArchiveEngine\Apps\Files\$a\Archive\7z.dll`"") "$work\files-tests-$a.log" } }
Step 'plain portable starter' { CmdStep "$here\build-plain.cmd" @($work) "$work\plain-build.log" }
Step 'staged publisher' {
  $stageRoot = Join-Path $suite "build\NativeUnifiedArchiveWorkspace-$Version\Runtime"
  $starter = Join-Path $work 'Plain-Fixmere.exe'
  $script:publisher = (Get-Item -LiteralPath $starter).VersionInfo.CompanyName
  if ([string]::IsNullOrWhiteSpace($publisher) -or (($publisher -ceq 'mcekinci') -ne ($Edition -ceq 'Public'))) {
    throw 'The starter publisher does not match the selected edition'
  }
  foreach ($arch in 'X64', 'X86') {
    $homeExe = Get-Item -LiteralPath (Join-Path $stageRoot "Apps\Legacy\$arch\FixmereHome.exe")
    if ($homeExe.VersionInfo.CompanyName -cne $publisher) { throw "Staged Home publisher differs for $arch" }
  }
}
Step 'stage release notes' { Copy-Item -LiteralPath "$suite\release-notes\$Version.txt" -Destination "$work\CHANGES.txt" }
Step 'public Windows privacy' { if ($Edition -ceq 'Public') { Py 'privacy_scan.py' @() "$work\windows-privacy.log" } }
Step 'sign plain portable starter' { Run python @('tools/sign_files.py', ('"{0}"' -f (Join-Path $work 'Plain-Fixmere.exe'))) "$work\plain-sign.log" }
Step 'pack' { Py 'pack-windows.py' @() "$work\pack.log" }
Step 'packed publisher' {
  foreach ($name in 'Fixmere.exe', 'File Manager.exe') {
    $launcher = Get-Item -LiteralPath (Join-Path $suite "build\NativeUnifiedArchivePacked-$Version\$name")
    if ($launcher.VersionInfo.CompanyName -cne $publisher) {
      throw "Packed launcher publisher differs for $name"
    }
  }
}
# setup-build.cmd passes the payload folder to cl unquoted, so it gets the path relative to the suite (no spaces).
Step 'setup' { CmdStep "$here\setup-build.cmd" @("$out\Tests", "build\NativeUnifiedArchivePacked-$Version") "$work\setup-build.log"; Get-Content "$work\setup-build.log" -Tail 1 }
# Every shipped program must take Windows DLLs from System32 only, never from the folder it lies in.
Step 'DLL folder of the shipped programs' { Py 'check-load-flags.py' @() "$work\load-flags.log" }
Step 'verify setup' { Py 'verify-setup.py' @() "$work\verify-setup.log" }
Step 'setup publisher' {
  foreach ($name in 'Fixmere-Setup.exe', 'Uninstall Fixmere.exe') {
    $setupProgram = Get-Item -LiteralPath (Join-Path "$out\Tests" $name)
    if ($setupProgram.VersionInfo.CompanyName -cne $publisher) { throw "Setup publisher differs for $name" }
  }
}
Step 'verify packed' { Py 'verify-packed.py' @() "$work\verify-packed.log" }
Step 'assemble' { Py 'assemble.py' @() "$work\assemble.log" }
if ($Edition -ceq 'Public') {
  Step 'sign download checksums' {
    CmdStep "$here\build-update-sign.cmd" @($work) "$work\update-sign.log"
    if ($LocalTest) {
      $script:updateKey = "$work\local-test.private"; $script:keyFile = "$work\local-test-public.inc"
      & "$work\update_sign.exe" make-key $updateKey $keyFile
      if ($LASTEXITCODE -ne 0) { throw 'Local test key failed' }
    }
    & "$work\update_sign.exe" sign $updateKey "$out\SHA256SUMS.txt" "$out\SHA256SUMS.txt.sig"
    if ($LASTEXITCODE -ne 0) { throw 'Update signing failed' }
  }
}
if ($Edition -ceq 'Public' -and $Version -ceq '0.9.9.6') {
  Step 'package and verify previous-channel downloads' {
    $bridge = Join-Path $suite "build\Waymark-Bridge-$Version"
    if (-not $LocalTest -and (Test-Path -LiteralPath $bridge)) { throw "Bridge output already exists: $bridge" }
    $pendingBridge = Join-Path $work 'Bridge'
    # A local test must never sign with the release key: the variable is set in another step's script block.
    if ($LocalTest -and -not $updateKey.StartsWith("$work\", [StringComparison]::OrdinalIgnoreCase)) { throw 'Local test bridge would use the release key' }
    Py 'bridge.py' @("`"$out`"", "`"$pendingBridge`"", $Version) "$work\bridge.log"
    & "$work\update_sign.exe" sign $updateKey "$pendingBridge\SHA256SUMS.txt" "$pendingBridge\SHA256SUMS.txt.sig"
    if ($LASTEXITCODE -ne 0) { throw 'Bridge update signing failed' }
    Assert-UpdateSignature $pendingBridge $suite $keyFile
    if (-not $LocalTest) { [IO.Directory]::Move($pendingBridge, $bridge) }
  }
}
Step 'publish verified downloads' {
  $expected = Get-ShippedFiles $here $out
  $streams = [Collections.ArrayList]::new()
  try {
    $hashes = Get-LockedReleaseHashes $out $expected $streams $suite $keyFile
    Step 'verify downloads' { Py 'verify-packed.py' @('--downloads') "$work\verify-downloads.log" }
    $files = foreach ($name in $expected) { [ordered]@{ name = $name; sha256 = $hashes[$name] } }
    $pending = Join-Path $work 'BUILD-RESULT.json.new'
    CmdStep "$here\toolchain.cmd" @() "$work\toolchain.log"
    $cl = Get-Content "$work\toolchain.log" | Where-Object { $_ -like 'Microsoft*' } | Select-Object -First 1
    $sdk = (Get-Content "$work\toolchain.log" | Where-Object { $_ -like 'SDK *' } | Select-Object -First 1) -replace '^SDK ', ''
    # Staging verified the seed zip against this manifest hash.
    $seed = if (-not $Previous) { $m = Get-Content -LiteralPath "$here\public-seed-manifest.json" -Raw | ConvertFrom-Json; [ordered]@{ name = "Fixmere-Public-Seed-$($m.seed).zip"; sha256 = $m.asset_sha256 } }
    $keyHash = (Get-FileHash -LiteralPath $(if ($keyFile) { $keyFile } else { "$suite\resources\update_public_key.inc" }) -Algorithm SHA256).Hash
    $built = [ordered]@{ compiler = "$cl".Trim(); windowsSdk = "$sdk".Trim().TrimEnd('\'); python = "$(python --version)".Trim(); previous = $Previous
                         seed = $seed; publicSourceSha256 = $sourceTree; updatePublicKeySha256 = $keyHash; steps = @($passedSteps) }
    [ordered]@{ schema = 1; version = $Version; edition = $Edition; status = $(if ($LocalTest) { 'local-test' } else { 'passed' }); files = @($files); build = $built } |
      ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $pending -Encoding UTF8
    [IO.File]::Move($pending, (Join-Path $work 'BUILD-RESULT.json'))
  } finally {
    foreach ($stream in $streams) { $stream.Dispose() }
  }
  [IO.Directory]::Move($out, $published)
}
"RELEASE BUILD PASS: $Version ($Edition) in {0:N0} min" -f $buildClock.Elapsed.TotalMinutes
Get-ChildItem $published -File | Select-Object Name, Length | Format-Table -AutoSize | Out-String
