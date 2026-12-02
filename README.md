<p align="center">
  <img src="res/icons/icon-256.png" width="96" alt="M-TaskbarHider icon">
</p>

<h1 align="center">M-TaskbarHider</h1>

<p align="center">
  Hide or auto-hide the Windows taskbar <b>on the monitors you choose</b> &mdash; and leave the others alone.<br>
  A tiny native app (~400&nbsp;KB, ~1&nbsp;MB of RAM) that lives in the notification area.
</p>

<p align="center">
  <a href="https://github.com/MatanItzhaki12/M-TaskbarHider-WIN/actions/workflows/ci.yml"><img src="https://github.com/MatanItzhaki12/M-TaskbarHider-WIN/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="https://github.com/MatanItzhaki12/M-TaskbarHider-WIN/releases/latest"><img src="https://img.shields.io/github/v/release/MatanItzhaki12/M-TaskbarHider-WIN" alt="Latest release"></a>
  <img src="https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-0078D6" alt="Windows 10 | 11">
  <img src="https://img.shields.io/badge/language-C%2B%2B17%20%2F%20Win32-00599C" alt="C++17 / Win32">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-green" alt="MIT License"></a>
</p>

---

Windows only lets you auto-hide the taskbar on **all** monitors at once. M-TaskbarHider gives every
monitor its own setting, so you can keep the taskbar on your main screen while a second screen used
for video, games, streaming or a dashboard stays completely clean.

<p align="center"><img src="docs/settings-window.png" width="560" alt="Settings window"></p>

## Features

- **Per-monitor modes**
  - **Visible** &mdash; Windows behaves as usual.
  - **Auto-hide** &mdash; the taskbar slides in when the mouse touches that screen's edge, then hides
    again. It stays out of the way of full-screen games and videos.
  - **Hidden** &mdash; the taskbar is gone for good and maximized windows use the whole screen.
- **Remembers monitors by hardware ID**: rules follow the physical monitor, even if you rearrange
  displays or plug it into a different port.
- **Lives in the notification area**: minimizing or closing the window keeps it running in the tray.
  Right-click the icon for quick per-monitor switching.
- **Starts with Windows, two ways** (your choice):
  - *Standard*: a normal startup app, no admin rights needed.
  - *Fast boot*: a Task Scheduler logon task that starts the instant you sign in, skipping the
    delay Windows applies to startup apps. Usually no admin rights are needed; if Windows refuses,
    it asks for administrator approval once.
- **Global shortcuts**
  - `Ctrl` + `Alt` + `Shift` + `R`: **pause / restore every taskbar** (panic button).
  - `Ctrl` + `Alt` + `Shift` + `T`: toggle the taskbar on the monitor under the mouse.
  - Both can be changed in the settings window.
- **Automatic updates** from this repository's GitHub releases: checked once a day, downloaded,
  verified against the release's `SHA256SUMS.txt` and installed silently (never while a fullscreen
  game or video is running). The app restarts by itself and keeps your settings. Can be turned off,
  and *Check now* / *Check for updates* in the tray menu check on demand.
- **Identify** button that flashes a big number on every screen.
- **Light**: native C++ with no runtime or installer. It uses no CPU while idle and trims its
  memory when it is in the tray.

## Failsafes

Hiding parts of the Windows shell should never leave you stuck. M-TaskbarHider has several
independent layers of protection:

| Situation | What happens |
|---|---|
| The app crashes or is killed from Task Manager | A tiny **watchdog** process (~0.2&nbsp;MB) notices immediately and shows every taskbar again. |
| An unexpected error inside the app | A crash handler restores all taskbars before the process exits. |
| The app fails to start properly 3 times in a row | It starts in **safe mode**: paused, all taskbars visible, and tells you why. |
| Windows keeps fighting a change (e.g. after an update) | A **circuit breaker** stops after 6 conflicts in 10&nbsp;s, leaves that taskbar visible (no flicker, no CPU use) and retries a minute later. |
| You need everything back right now | Press the panic shortcut, or run `M-TaskbarHider.exe --restore`. |
| You hid the taskbar that holds the tray icon | Start M-TaskbarHider again: the running copy opens its settings window. You will also be warned before hiding it. |
| Explorer restarts or crashes | Detected automatically; the tray icon and your rules come back. |
| You exit the app | Every taskbar it hid is restored. |
| Monitors are plugged or unplugged | Rules are re-matched and re-applied automatically. |

## Installation

### Installer (recommended)

1. Download **`M-TaskbarHider-Setup-x.y.z.exe`** from the
   [latest release](https://github.com/MatanItzhaki12/M-TaskbarHider-WIN/releases/latest).
2. Run it. By default it installs **just for you, with no admin rights**, to
   `%LOCALAPPDATA%\Programs\M-TaskbarHider`. You can also choose to install for all users.
3. Leave **Start automatically when I sign in** ticked if you want it at every sign-in, then launch it.

The installer adds a Start-menu entry, an emergency **"M-TaskbarHider - Restore all taskbars"**
shortcut and an entry in *Settings → Apps*. Installed copies update themselves (see *Automatic
updates* above); running a newer setup by hand works too. Either way the running copy is closed
cleanly (restoring its taskbars) and your settings are kept.

**Uninstall** from *Settings → Apps → M-TaskbarHider*. It closes the app, restores every taskbar,
removes the startup entry and asks whether to delete your settings.

> Windows SmartScreen may warn about an unrecognised app because the installer is not code-signed.
> Choose *More info → Run anyway*.

### Portable

Download **`M-TaskbarHider.exe`**, put it in any folder on this PC and run it. It writes nothing
outside `%APPDATA%\M-TaskbarHider` and your user's startup entry. If you enable *Start with Windows*
while running it from a network or USB drive, it offers to copy itself to a local folder first.
A portable copy cannot replace itself: it tells you when a new version is out and opens the
download page.

## Command line

| Argument | Meaning |
|---|---|
| *(none)* | Start and open the settings window (or open the window of the copy that is already running). |
| `--autostart` | Start silently in the notification area. This is what the startup entry uses. |
| `--restore` | Show every taskbar again. If the app is running it pauses instead of exiting. |
| `--exit` | Close the running copy cleanly (it restores every taskbar it hid). |
| `--startup standard\|fast\|on\|off` | Set *Start with Windows*. `on` keeps the method already chosen (Standard if none). Used by the installer. |

## How it works

Windows draws a separate taskbar window on each monitor: `Shell_TrayWnd` on the main display and
`Shell_SecondaryTrayWnd` on the others. M-TaskbarHider:

1. Identifies each monitor through the Windows display-configuration API (`QueryDisplayConfig`),
   which provides the monitor's device path and EDID manufacturer/product IDs.
2. Hides the taskbar windows of the monitors you chose. It then sets that monitor's **work area** to
   the full screen, so maximized windows grow into the freed space.
3. Watches Explorer with a `WinEvent` hook and re-applies your rules the moment a taskbar is shown
   or recreated. A light periodic check (every 2&nbsp;s) acts as a safety net.
4. For **Auto-hide**, it polls the cursor position (only while an auto-hide monitor exists). It shows
   the taskbar when the cursor rests on that monitor's edge, and keeps it up while you use the
   taskbar, its menus, Start, search or the tray flyouts.

The work area is changed *without* broadcasting `WM_SETTINGCHANGE`. On current Windows 11 builds
that broadcast makes Explorer immediately re-show its taskbar, which would cause a hide/show fight.
Instead, only the maximized windows on the affected monitor are resized directly.

Settings are stored in a human-readable UTF-16 INI file at `%APPDATA%\M-TaskbarHider\settings.ini`.

## Building from source

Requirements: Windows 10/11 and **either** Visual Studio 2022 or newer (with *Desktop development with C++*)
**or** MinGW-w64 GCC. You also need CMake ≥ 3.20.

```powershell
# Visual Studio (CMake picks the newest installed version)
cmake -S . -B build -A x64
cmake --build build --config Release
# -> build\Release\M-TaskbarHider.exe
```

```powershell
# MinGW-w64 (e.g. winget install BrechtSanders.WinLibs.POSIX.UCRT)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
# -> build\M-TaskbarHider.exe
```

> Ninja cannot handle non-ASCII characters in the source path. If your checkout lives in such a
> folder, build from a copy in an ASCII-only path or use the Visual Studio generator.

To build the installer, install [Inno Setup 6](https://jrsoftware.org/isinfo.php)
(`winget install JRSoftware.InnoSetup`) and run:

```powershell
./tools/build-installer.ps1 -Exe build\Release\M-TaskbarHider.exe   # -> dist\M-TaskbarHider-Setup-x.y.z.exe
```

The icons and installer artwork are generated from code. To regenerate them, run
`powershell -File tools/make-icons.ps1`.

## CI/CD and versioning

The project follows [Semantic Versioning](https://semver.org/). The version is defined in one
place, `project(MTaskbarHider VERSION x.y.z)` in `CMakeLists.txt`, and flows into the EXE's version
resource and the settings window.

| Workflow | Trigger | What it does |
|---|---|---|
| [`ci.yml`](.github/workflows/ci.yml) | every push to `main` or `test`, and every pull request | Builds with **MSVC** and **MinGW-w64 GCC**, smoke-tests the version resource, builds the installer and test-runs a silent install and uninstall, then uploads the EXEs and the installer as artifacts. CI builds show the commit in their version, e.g. `1.0.0+a1b2c3d`. |
| [`release.yml`](.github/workflows/release.yml) | *Actions → Release → Run workflow* (pick `patch`, `minor` or `major`) | Bumps the version, moves the `Unreleased` changelog entries under it, commits, tags `vX.Y.Z`, builds and publishes a GitHub Release with the **installer**, the portable EXE, a zip and `SHA256SUMS.txt`. |
| [`release.yml`](.github/workflows/release.yml) | pushing a `vX.Y.Z` tag | Same build and publish, after checking the tag matches `CMakeLists.txt`. |

Dependabot keeps the GitHub Actions themselves up to date.

**To ship a release:** add your changes under `## [Unreleased]` in `CHANGELOG.md`, push, then run the
*Release* workflow. You can preview a bump locally with `./tools/bump-version.ps1 -Bump minor`.

> If you protect the `main` branch, allow GitHub Actions to push to it (or release by pushing a tag
> instead).

### Project layout

```
src/
  main.cpp            entry point, command line, single instance, crash handler
  Application.*       hidden main window, timers, hotkeys, tray menu, rule matching
  TaskbarEngine.*     hides/shows taskbars, work areas, auto-hide, circuit breaker
  Monitors.*          monitor enumeration with hardware IDs
  SettingsDialog.*    the settings window
  IdentifyOverlay.*   big on-screen monitor numbers
  TrayIcon.*          notification-area icon
  Startup.*           Run-key and Task Scheduler startup registration
  Updater.*           GitHub release check, verified download, silent upgrade
  Watchdog.*          crash-failsafe companion process
  Config.*            settings file
tests/                unit tests (ctest)
res/                  dialog layout, manifest, version info, icons
installer/            Inno Setup script and wizard artwork
tools/                icon generator and release scripts (version bump, release notes)
.github/workflows/    CI and release pipelines
```

## Known limitations

- The notification area (tray icons, clock) only exists on the main monitor's taskbar. Hiding that
  taskbar hides them too.
- With Windows' own *Automatically hide the taskbar* setting turned on, Windows already auto-hides
  every taskbar, so the per-monitor **Auto-hide** mode has nothing to add. **Hidden** still works.
- Windows' own shell may change between updates. If a future update fights the app, the circuit
  breaker keeps the system usable and the problem shows up as a notification.

## License

[MIT](LICENSE) © 2026 Matan Itzhaki
