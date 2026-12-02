# Changelog

All notable changes to this project are documented here.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[Semantic Versioning](https://semver.org/). Add new entries under **Unreleased**; the Release
workflow moves them under the new version number.

## [Unreleased]

## [1.1.0] - 2026-12-02

### Added
- Automatic updates from GitHub releases: a daily check, SHA-256 verified download and a silent
  in-place upgrade that restarts the app (postponed while a fullscreen app runs). New *Updates*
  section in the settings window and *Check for updates* in the tray menu. Portable copies only
  notify.
- Installer option `/UPDATE=1` used by the updater: keeps the startup choice and restarts the app.
- Unit tests (`ctest`) for version handling, release parsing, checksums and startup registration.

### Fixed
- The settings window now shows the startup option that is actually registered with Windows
  (it could show *Start with Windows* off while the fast-boot task existed).
- Choosing *Fast boot* no longer claims it will ask for admin rights: Windows normally allows the
  logon task without them, and only asks when it refuses.
- `--startup` no longer records a startup option that failed to apply.

## [1.0.0] - 2026-12-02

### Added
- Per-monitor taskbar modes: Visible, Auto-hide and Hidden.
- Monitor identification by hardware ID (device path, falling back to EDID model when the monitor
  moves to another port).
- Settings window and notification-area icon with a per-monitor quick menu.
- Start with Windows using either a Run-key entry or a Task Scheduler logon task (fast boot).
- Global shortcuts to pause/restore every taskbar and to toggle the monitor under the mouse.
- "Identify" overlay showing each monitor's number.
- Failsafes: watchdog process, crash handler, boot-loop safe mode, conflict circuit breaker,
  `--restore` command line, automatic recovery after Explorer restarts.
- Installer (Inno Setup): per-user install without admin rights, optional start at sign-in,
  Start-menu and emergency "Restore all taskbars" shortcuts, clean upgrades and uninstall.
- Command line `--exit` and `--startup standard|fast|on|off` for scripting and the installer.
