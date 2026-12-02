# Changelog

All notable changes to this project are documented here.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[Semantic Versioning](https://semver.org/). Add new entries under **Unreleased**; the Release
workflow moves them under the new version number.

## [Unreleased]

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
