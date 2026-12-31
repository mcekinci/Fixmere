# Releasing Fixmere

Fixmere uses plain versions (0.9.0, 0.9.1, 0.10.0), with a fourth part only for a point release (0.9.3.1, file version 0,9,3,1). There are no build dates in the apps, file names or folders.
Build a release only when the user asks for one.

## 1. Set the version (example: 0.9.1)
- `resources/build_version.hpp`: `FIXMERE_VERSION_TEXT`, `FIXMERE_VERSION_ASCII` ("0.9.1") and `FIXMERE_FILE_VERSION` (0,9,1,0).
- `resources/version.rc2`: `FILEVERSION` and `PRODUCTVERSION` (0,9,1,0), and the two strings "0.9.1". Setup and the uninstaller read these.
- `resources/root.manifest` and `FixmereFiles/resources/fixmere.manifest` (and `fixmere.test.manifest`): `version="0.9.1.0"`.
- `release-notes/0.9.1.txt`: what changed, in plain text for a technician. It ships as `CHANGES.txt`.
  Write it in detail, from `release-notes/unreleased.txt`, which is updated with every finished change:
  - `IN SHORT` with the two to four changes that matter most, then one heading per tool, then `KNOWN LIMITS`.
  - Start each line with New, Changed or Fixed. For a fix say what the technician saw, why it happened and what happens now.
  - Name the exact fix, button, message or file type, and say when something cannot be undone.
  - The GitHub release page gets the same text. After the release, reset `unreleased.txt` to its first line.

`check-version.py` stops the release if any of these disagree.

## 2. Build and verify
```
powershell -ExecutionPolicy Bypass -File tools\release\release.ps1 -Version 0.9.1 -Previous 0.9.0 -Edition Public
```
`-Previous` identifies the last release. A fresh checkout needs the versioned
release notes and both of these local inputs before running the command:

- `build/NativeUnifiedArchiveWorkspace-<Previous>` with its `Runtime` directory
  and `payload-manifest.json`. Staging verifies all retained files against the
  previous manifest and accounts for replacements, additions and retirements.
- `build/NativeUnifiedArchivePacked-<Previous>` with its network cabinet folder
  (`group-2`, or `group-3` for 0.9.7). Packing reuses its cabinet if the
  inputs still match.

### Clean public build (no previous release)

Leave out `-Previous` (public edition only). The build needs the public seed:
the few third-party files that source cannot make, which are the 7-Zip DLLs
(x64, x86) and the PawnIO setup and modules. The seed is not published; make it
once from the pinned upstream downloads:

1. Download the official 7-Zip 26.06 installers `7z2606-x64.exe` and `7z2606.exe`
   (links and SHA-256 in `tools/archive_engine_manifest.json`, `artifacts`).
   Check both hashes, then extract `7z.dll` from each, for example with
   7-Zip: `7z e 7z2606-x64.exe 7z.dll -obuild\ReviewInputs\ArchiveEngine-26.06\runtime\X64`
   and `7z e 7z2606.exe 7z.dll -obuild\ReviewInputs\ArchiveEngine-26.06\runtime\X86`.
2. Run `python tools\release\fetch-pawnio.py`. It downloads the pinned PawnIO
   setup and modules into `build\PawnIO` and checks their hashes.
3. Run `python tools\release\public_seed.py make 2`. It refuses any file whose
   SHA-256 differs from its pin, writes `build\Fixmere-Public-Seed-2.zip`, and
   records the zip in `public-seed-manifest.json`.

Then build:
```
python tools\release\public_seed.py verify
powershell -ExecutionPolicy Bypass -File tools\release\release.ps1 -Version <version> -Edition Public
```

**Contributors:** official releases are signed with the maintainer's update key
(`resources/update_signing_key.private`), which is never published. Add
`-LocalTest` to build the same downloads without it:
```
powershell -ExecutionPolicy Bypass -File tools\release\release.ps1 -Version <version> -Edition Public -LocalTest
```
A throwaway key is made in `build/Release-<version>` and signs `SHA256SUMS.txt`.
Fixmere's built-in update check trusts only the maintainer's key, so these
downloads cannot be offered as updates. The receipt says `local-test`, and the
maintainer-only steps (`scan-release.ps1` for the Defender scan and `upload.ps1`
for the private Drive copy, neither in the public source) refuse it.
Staging checks the seed zip again and unpacks it to `build/PublicSeed-<n>`. It
starts from the guide text in `resources/runtime` and checks the runtime
against the exact expected file list. Packing builds every cabinet fresh.
Toolchain: Visual Studio 2022 with Windows SDK 10.0.22621 or later. Builds are
unsigned. The staged file list and contents are repeatable. The program bytes
can differ between machines (timestamps, toolchain updates).

The old-name scan needs the maintainer's private term list
(`tools/private/legacy_terms.json`, not in the public source). Without it, a
clean `-LocalTest` build skips that scan and says so. Every other build stops.

The maintainer keeps their seed on their own PC. A changed pin (a new 7-Zip or
PawnIO version) gets a new seed number: `public_seed.py make <new number>`.

The previous runtime must be eligible for the chosen release. The staging
gate rejects any retained prohibited wording. For release staging, provide the pinned 7-Zip DLLs under
`build/ReviewInputs/ArchiveEngine-26.06/runtime/<architecture>/`. The promoted
Fixmere Files source tree provides the SDK headers and notices.

Before release, check the [official 7-Zip download page](https://www.7-zip.org/download.html)
and refresh the `latest_known_version` entry in `tools/archive_engine_manifest.json`.
Run `python tools/release/check-7zip.py` offline. The release entry point runs
the same gate and stops if the bundled SDK and DLL manifest disagree or
the bundled version is older than the pin.
The release refuses to overwrite `build/Release-<Version>`, `build/Fixmere-Release-<Version>`, `build/NativeUnifiedArchiveWorkspace-<Version>`, `build/NativeUnifiedArchivePacked-<Version>` or `build/pub-<Version>` (the public source build check). After a failed run, delete those folders before trying again.

Steps, all on both X64 and X86 where it applies: native build, native suites, Home UI test, Fixmere Files build, version check of every rebuilt program, Fixmere Files self-tests, review unit tests, the Python release tests (including the updater integration test with throwaway keys and, on the maintainer's PC, the tests of the release scans), a build of the exported public source on its own (public edition, not with `-LocalTest`), stage, pack, Setup, a check that every shipped program loads Windows DLLs from System32 only, Setup verification, packed extraction checks, assembly, and download layout verification. It ends with `RELEASE BUILD PASS: <version>`.

`BUILD-RESULT.json` also records how the release was built: the compiler and
Windows SDK versions, Python, the public seed zip and its SHA-256 (clean builds),
a SHA-256 over the exported public source (path and hash of every file), the
SHA-256 of the update public key, and every step that passed. Repeatable
staging is not the same as identical program bytes; these fields say what to
match when rebuilding.

`build/Fixmere-Release-<Version>` then holds `Fixmere-Setup-<v>.exe`, `Fixmere-Suite-<v>.zip`,
`Fixmere-File-Manager-<v>.zip`, `Fixmere-Portable-Plain-<v>.zip`, `CHANGES.txt`, `SHA256SUMS.txt` and the
unshipped `Tests` folder. The PE Builder ships inside the runtime (Home > Fixmere PE).
The checksum file covers every shipped download
and `CHANGES.txt`. Plain Portable includes the complete unpacked runtime.
Extract the whole ZIP and keep `Fixmere.exe` next to `Apps` and `Drivers`.
Restore files by extracting the ZIP again.

Downloads are assembled under `build/Release-<Version>/Downloads`. After
verification, the exact file hashes are recorded in `BUILD-RESULT.json`
under `build/Release-<Version>`, and the Downloads folder is moved into
place. Scan and upload require that receipt. Upload also requires a
matching `SCAN-RESULT.json` from the Defender scan.

## 3. Public source and release staging

Run `python tools/release/make-public-tree.py` from the maintainer workspace
to generate the local allow-listed repository and run its source checks.
The output is `build/public-repo` (the release passes its own fresh folder
inside `build`). The generator requires a fresh destination, and stops if
`release-notes/<current version>.txt` is not in the allow-list. Add every new
source, header and test to `public-allowlist.txt` with the change that adds it.

Set `FIXMERE_PUBLIC_RELEASE=1` in the maintainer workspace to select the
public build identity and the public Windows driver policy in the root README.
Pass the same explicit `-Edition Public` or `-Edition Private` to `release.ps1`,
`scan-release.ps1` and `upload.ps1`. Private requires the local publisher
input. Run `python tools/release/fetch-pawnio.py` to obtain the pinned
PawnIO inputs before public staging. No driver downloads are needed with the
empty approval list.

Staging from a previous release requires the maintainer's local vocabulary file at
`tools/private/legacy_terms.json` (a clean `-LocalTest` build skips that scan without it, see above). Supply it separately when validating a
release from the export. The scanner rejects requests when this required
input is missing. To scan an input runtime directly, run
`python tools/release/legacy-scan.py <runtime>`. Add `--public` for the public
policy. Private runtime exceptions for unchanged third-party files are
pinned by exact path, term and SHA-256. For direct private runtime scans, use
`FIXMERE_SCAN_POLICY` to point the scanner at the approved local policy file.

For 0.9.9.6, the public build starts with the verified seed and produces a
second download set in `build/Waymark-Bridge-0.9.9.6`. The bridge uses the signed
Fixmere programs, the filenames expected by older Home versions and a separate
signed checksum list. Keep the previous repository available for its update
check. Only the main Fixmere release uses the ordinary upload command.

## 4. Fixmere PE media

The PE Builder (`Apps/Support/X64/FixmerePEBuilder.exe`) and the PE hub
(`Apps/Support/X64/FixmerePE.exe`) ship inside the runtime and are opened from
Home > Fixmere PE; see [tools/pe/README.md](../pe/README.md). `release.ps1` builds
both before staging. Staging writes `Apps/Support/X64/FixmerePE-payload.json`
with the version and SHA-256 of every runtime file the Builder copies into
the image, including the pinned PawnIO files. Hashes of catalog-bearing
executables exclude their reserved catalog slots. Staging pins the
manifest's SHA-256 in the Builder before sealing the runtime. The lists come from `src/pe_builder_core.hpp` through
`tools/release/pe_payload.py`, so the builder and the release cannot disagree.
Windows files and driver packs stay on the technician's PC.

`tools/pe/build-hub.cmd <work-folder> <output-exe>` builds the x64 hub. The
first argument is an existing directory for the intermediate object and
resource files. The second is the full executable path in an existing
output directory.

`python tools/pe/repack-pe.py <version> <base.iso>` requires
`build/NativeUnifiedArchiveWorkspace-<version>/Runtime` and an x64 base ISO
with a `Programs/Fixmere` payload, `sources/boot.wim`,
`boot/etfsboot.com` (BIOS) and `efi/microsoft/boot/efisys.bin` (UEFI).
Install 7-Zip or set `FIXMERE_7ZIP` to the full path to `7z.exe`. The script
checks PATH and the standard 7-Zip installation directory when the variable
is unset. Install the ADK's Oscdimg on PATH or set `FIXMERE_OSCDIMG` to its
full path. The repacker preserves the boot WIM and rebuilds the ISO boot
catalog from the BIOS and UEFI boot files.
