// Automatic updates from the project's GitHub releases.
//
// Flow: ask the GitHub API for the latest release, compare its version with
// ours, download the installer from that release, verify it against the
// release's SHA256SUMS.txt, then run it silently with /UPDATE=1 (the
// installer closes this app, upgrades it in place and starts it again).
#pragma once

#include <windows.h>

#include <string>

namespace Updater {

constexpr wchar_t kReleasesPage[] = L"https://github.com/MatanItzhaki12/M-TaskbarHider-WIN/releases/latest";

struct Release {
    std::wstring version;    // "1.2.0" (tag without the leading "v")
    std::wstring pageUrl;    // release page on github.com
    std::wstring setupName;  // M-TaskbarHider-Setup-1.2.0.exe
    std::wstring setupUrl;
    std::wstring sumsUrl;    // SHA256SUMS.txt
};

struct Installation {
    bool installed = false;  // running from the folder the installer put us in
    bool perUser = true;     // per-user (HKCU) or all-users (HKLM) installation
    std::wstring directory;  // where the running executable lives
};

// "1.2.3", "v1.2.3" or "1.2.3+abc1234" -> compares major.minor.patch only.
// Returns <0, 0 or >0 like strcmp.
int CompareVersions(const std::wstring& a, const std::wstring& b);

std::wstring CurrentVersion();  // version of this build, without any "+commit" suffix

// Network calls - blocking, call from a worker thread.
bool FetchLatest(Release* release, std::wstring* error);
bool DownloadVerifiedInstaller(const Release& release, std::wstring* path, std::wstring* error);

// Parsing helpers (exposed for tests).
bool ParseLatestReleaseJson(const std::string& json, Release* release);
bool FindChecksum(const std::string& sums, const std::wstring& fileName, std::wstring* sha256);
bool Sha256File(const std::wstring& path, std::wstring* hexLower);

Installation DetectInstallation();
// Starts the installer silently; it will close and relaunch the app.
bool LaunchInstaller(const std::wstring& installerPath, const Installation& installation);

}  // namespace Updater
