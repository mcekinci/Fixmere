# Fixmere Suite

![Fixmere: Windows diagnostics, repair and disk recovery for technicians](docs/images/fixmere-banner.png)

Fixmere Home brings together Windows diagnostics, maintenance and recovery tools for x64 and x86. Open Fixmere.exe from the complete portable package, or start Fixmere after installing it with Setup.

- **Fixmere Files** copies and compares files in two panes.
- **Fixmere Disk** captures, verifies and restores disk images, clones disks, manages partitions, and reports drive health.
- **Windows Recovery** inspects offline Windows installations and offers reviewed repairs.
- **Fixmere Network** (formerly Network Rescue) scans adapters and matches Windows drivers and technician-built packs. A scan installs nothing.
- **WDIAG**, **Fixmere Sensors**, **Fixmere Crash Analyzer**, **Fixmere Latency** and **Fixmere Monitor** cover hardware diagnostics, live sensors, crash dumps, latency and running processes.
- **Fixmere Startup**, **Fixmere Cleaner**, **Fixmere Uninstaller**, **Fixmere Apps**, **Fixmere Repair** and **Fixmere Privacy** cover startup, temporary files, uninstall review, installing common programs, Windows repairs and privacy settings.

> **Before you start.** Try Fixmere on a test PC
> first, and keep a backup before you capture, restore or clone a disk or repair
> boot files. Please report problems and ideas in
> [Issues](https://github.com/mcekinci/Fixmere/issues).

Use **Preferences** to repair portable files or remove the unpacked copy from this PC. Use Setup or the installed uninstaller for the installed edition.

## Downloads

Get the files from the [latest release](https://github.com/mcekinci/Fixmere/releases/latest).

| Download | Best for |
|---|---|
| **Portable**: `Fixmere-Suite-<version>.zip` | **Recommended for a USB stick.** One `Fixmere.exe` that unpacks its tools to `%LOCALAPPDATA%\Fixmere` on the PC you are working on. |
| **Setup**: `Fixmere-Setup-<version>.exe` | **Recommended for the technician's own computer.** Installs Fixmere like any Windows program, with Start menu shortcuts and an uninstaller. |
| **Portable Plain**: `Fixmere-Portable-Plain-<version>.zip` | The same programs as ordinary files; unpacks nothing. Extract the entire ZIP and start `Fixmere.exe` from that folder. Choose it if your antivirus blocks the self-unpacking `Fixmere.exe`. |
| **File Manager**: `Fixmere-File-Manager-<version>.zip` | Fixmere Files on its own, with Fixmere Uninstaller. |

Check each download against `SHA256SUMS.txt` in the release. The programs are not
code-signed yet, so Windows SmartScreen may warn on first start, and some cloud
storage scanners flag the downloads.

## Updates

Fixmere Home checks for a new release each time it starts online. Copies started
together share one check, and after a failed check the next one waits five minutes.
It sends an anonymous request to GitHub's API with the Fixmere version in the request
header, and no cookies, identifiers or machine data.

When a newer release is found, Home shows it with its release notes. **Download and
install** downloads the package for your edition from the GitHub release, checks it
against the release's signed verification files, installs it and asks you to restart
Fixmere. **Skip this version** hides that release, and **Open release page** opens
GitHub in your browser instead. Fixmere never downloads or installs an update without
your click.

To turn off automatic checks, open **Preferences** and switch off **Check for updates
automatically**. To check by hand, use the update button next to **Find a tool**.
Checks are off in Fixmere PE.

## Network drivers

Public releases ship no bundled drivers. Fixmere Network uses the drivers already in Windows
and driver packs you build or add yourself:

- **Driver pack**, then **Update pack**, downloads signed drivers directly from the
  Microsoft Update Catalog. Home can offer this on first start. A later update reuses
  unchanged packages.
- For a single adapter, Fixmere Network can show exact matches in the Catalog and download the
  one you choose.
- **Add drivers...** imports an extracted package folder. A scan validates the
  signature and matches the hardware; installing is a separate confirmation.

Portable copies save packs in the Fixmere-Data folder next to `Fixmere.exe` when it is
writable. Setup installs and read-only media use the local Fixmere driver folder.

## Fixmere PE

Fixmere makes a bootable Fixmere PE ISO or USB stick with its own x64 tools:
open **Home > Fixmere PE** on Windows 10 22H2 or Windows 11 x64. It builds the image
from this PC's own Windows Recovery image, your own Windows media or an installed
ADK, with no Python. Fixmere never ships Windows files; the image is for your own
use and must not be shared or redistributed.

Network drivers come from Fixmere Network packs in `Fixmere-Data\Drivers\Network\X64` next
to a portable Fixmere and in `%LOCALAPPDATA%\Fixmere\Drivers\Network\X64`, or from
a folder you choose, for example a pack on another USB stick.

See the [PE Builder instructions](tools/pe/README.md) for the steps, driver packs,
PawnIO temperatures, building from your own Windows Recovery image and Secure Boot.

## Feedback and contributing

Bug reports, ideas and pull requests are welcome. Share ideas and questions in
[Discussions](https://github.com/mcekinci/Fixmere/discussions). For a bug, open an
[issue](https://github.com/mcekinci/Fixmere/issues) with the Fixmere version, the
Windows version, what you did and what happened. Leave out personal data such as
user names, serial numbers and Wi-Fi names. For a security problem, especially one
involving administrator access or disk writes, see [SECURITY.md](SECURITY.md) and
report it privately instead of in a public issue.

See [CONTRIBUTING.md](CONTRIBUTING.md) before opening a pull request.

## Build from source

Use Visual Studio 2022 (Build Tools or any edition) with the Desktop development with
C++ workload and a Windows SDK, plus Python 3.11 or later for the test and release
scripts. The build scripts find Visual Studio through `vswhere`, so any install folder
works. From this directory in Command Prompt:

```cmd
.\build-review-native.cmd X64 "%CD%\build\Review"
.\build-review-native.cmd X86 "%CD%\build\Review"
python tools/release/safe-suites.py X64 --review build/Review
python tools/release/safe-suites.py X86 --review build/Review
tools\release\build-files.cmd X64 "%CD%\build\Review\Fixmere Files\X64"
tools\release\build-startup.cmd X64 "%CD%\build\Review\Fixmere Startup\X64"
```

The review build does not need vendor binaries. Fixmere Monitor source lives in
`Apps/startup-process/process-ui`. Build both workers first, because each UI checks
both workers, then build and test each UI:

```cmd
cd Apps\startup-process\process-ui
run.cmd amd64 worker
run.cmd x86 worker
run.cmd amd64
run.cmd x86
```

See [release staging](tools/release/README.md) for optional inputs.

### Public driver policy (maintainers)

Set `FIXMERE_PUBLIC_RELEASE=1` when staging a public release. To approve a driver
package after confirming its redistribution terms, add its exact folder and a
filename-to-SHA-256 mapping for every approved file to `APPROVED_PACKAGES` in
`tools/release/public_drivers.py`. Verify those hashes against the actual package and
match them in the staging provenance.

The catalog script lists packages and verifies and extracts a CAB downloaded from the
Catalog:

```cmd
python tools/prepare_network_driver_catalog.py --list
python tools/prepare_network_driver_catalog.py --cab path\to\driver.cab --output build\driver-pack
```

## License

Free and open source (MIT); third-party components under their own licences, see
[NOTICE](NOTICE) (it ships as THIRD-PARTY-NOTICES.txt). Copyright (c) 2026 [mcekinci](https://github.com/mcekinci).
See [LICENSE](LICENSE).
