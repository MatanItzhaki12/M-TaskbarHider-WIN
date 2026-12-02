// Unit tests for the parts of M-TaskbarHider that do not need a desktop:
// version handling, release parsing, checksums and startup registration.
//
//   MTaskbarHiderTests.exe            offline tests (CI)
//   set MTH_NETWORK_TESTS=1           also download the latest real release
//
// Startup tests register a Run-key value and a logon task under a temporary
// name (MTH_STARTUP_NAME), never the real "M-TaskbarHider" entries.
#include <windows.h>

#include <cstdio>
#include <string>

#include "Startup.h"
#include "Updater.h"

namespace {

int g_failures = 0;
int g_checks = 0;

void Check(bool condition, const char* what, int line) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL (line %d): %s\n", line, what);
    }
}
#define CHECK(x) Check((x), #x, __LINE__)

std::wstring TempFile(const wchar_t* name) {
    wchar_t dir[MAX_PATH] = {};
    GetTempPathW(ARRAYSIZE(dir), dir);
    return std::wstring(dir) + name;
}

void TestVersions() {
    using Updater::CompareVersions;
    CHECK(CompareVersions(L"1.0.0", L"1.0.0") == 0);
    CHECK(CompareVersions(L"v1.0.0", L"1.0.0") == 0);
    CHECK(CompareVersions(L"1.0.0+abc1234", L"1.0.0") == 0);
    CHECK(CompareVersions(L"1.0.1", L"1.0.0") > 0);
    CHECK(CompareVersions(L"1.1.0", L"1.0.9") > 0);
    CHECK(CompareVersions(L"2.0.0", L"1.99.99") > 0);
    CHECK(CompareVersions(L"1.10.0", L"1.9.0") > 0);
    CHECK(CompareVersions(L"0.9.0", L"1.0.0") < 0);
    CHECK(CompareVersions(L"1.2", L"1.2.0") == 0);
    CHECK(!Updater::CurrentVersion().empty());
    CHECK(Updater::CurrentVersion().find(L'+') == std::wstring::npos);
}

void TestReleaseParsing() {
    const std::string json = R"({
      "url": "https://api.github.com/repos/x/y/releases/1",
      "tag_name": "v1.2.3",
      "name": "M-TaskbarHider 1.2.3 \"quoted\"",
      "assets": [
        {"name": "evil.exe", "browser_download_url": "https://evil.example.com/M-TaskbarHider-Setup-9.9.9.exe"},
        {"name": "M-TaskbarHider-1.2.3-portable.zip",
         "browser_download_url": "https://github.com/MatanItzhaki12/M-TaskbarHider-WIN/releases/download/v1.2.3/M-TaskbarHider-1.2.3-portable.zip"},
        {"name": "M-TaskbarHider-Setup-1.2.3.exe",
         "browser_download_url" : "https://github.com/MatanItzhaki12/M-TaskbarHider-WIN/releases/download/v1.2.3/M-TaskbarHider-Setup-1.2.3.exe"},
        {"name": "SHA256SUMS.txt",
         "browser_download_url": "https://github.com/MatanItzhaki12/M-TaskbarHider-WIN/releases/download/v1.2.3/SHA256SUMS.txt"}
      ]
    })";
    Updater::Release release;
    CHECK(Updater::ParseLatestReleaseJson(json, &release));
    CHECK(release.version == L"1.2.3");
    CHECK(release.setupName == L"M-TaskbarHider-Setup-1.2.3.exe");
    CHECK(release.setupUrl.find(L"https://github.com/MatanItzhaki12/M-TaskbarHider-WIN/releases/download/") == 0);
    CHECK(release.sumsUrl.find(L"SHA256SUMS.txt") != std::wstring::npos);
    CHECK(release.pageUrl == L"https://github.com/MatanItzhaki12/M-TaskbarHider-WIN/releases/tag/v1.2.3");

    // A release whose assets all live elsewhere must not yield anything to download.
    const std::string foreign = R"({"tag_name": "v5.0.0", "assets": [
        {"browser_download_url": "https://evil.example.com/M-TaskbarHider-Setup-5.0.0.exe"}]})";
    CHECK(Updater::ParseLatestReleaseJson(foreign, &release));
    CHECK(release.setupUrl.empty());

    CHECK(!Updater::ParseLatestReleaseJson("{\"message\": \"Not Found\"}", &release));
}

void TestChecksums() {
    const std::string sums =
        "\xEF\xBB\xBF"
        "1111111111111111111111111111111111111111111111111111111111111111  M-TaskbarHider-1.2.3-portable.zip\r\n"
        "ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789  M-TaskbarHider-Setup-1.2.3.exe\r\n"
        "2222222222222222222222222222222222222222222222222222222222222222 *M-TaskbarHider.exe\n";
    std::wstring hash;
    CHECK(Updater::FindChecksum(sums, L"M-TaskbarHider-Setup-1.2.3.exe", &hash));
    CHECK(hash == L"abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789");
    CHECK(Updater::FindChecksum(sums, L"M-TaskbarHider.exe", &hash));
    CHECK(hash == std::wstring(64, L'2'));
    CHECK(Updater::FindChecksum(sums, L"M-TaskbarHider-1.2.3-portable.zip", &hash));
    CHECK(!Updater::FindChecksum(sums, L"M-TaskbarHider-Setup-9.9.9.exe", &hash));

    // SHA-256("abc")
    const std::wstring path = TempFile(L"mth-test-abc.txt");
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD written = 0;
    WriteFile(file, "abc", 3, &written, nullptr);
    CloseHandle(file);
    CHECK(Updater::Sha256File(path, &hash));
    CHECK(hash == L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    DeleteFileW(path.c_str());
}

void TestStartup() {
    const std::wstring exe = Startup::CurrentExePath();

    CHECK(Startup::Apply(false, StartupMethod::RunKey, exe));
    Startup::State state = Startup::Detect();
    CHECK(!state.enabled);

    CHECK(Startup::Apply(true, StartupMethod::RunKey, exe));
    state = Startup::Detect();
    CHECK(state.enabled && state.method == StartupMethod::RunKey);
    CHECK(Startup::RunKeyMatches(exe));

    // Fast boot: should work without admin rights for the current user.
    const bool taskOk = Startup::Apply(true, StartupMethod::ScheduledTask, exe);
    CHECK(taskOk);
    if (taskOk) {
        state = Startup::Detect();
        CHECK(state.enabled && state.method == StartupMethod::ScheduledTask);
        CHECK(!Startup::RunKeyExists());  // switching methods removes the other one
    }

    CHECK(Startup::Apply(false, StartupMethod::ScheduledTask, exe));
    state = Startup::Detect();
    CHECK(!state.enabled);
    CHECK(!Startup::ScheduledTaskExists());
    CHECK(!Startup::RunKeyExists());
}

void TestNetwork() {
    Updater::Release release;
    std::wstring error;
    const bool fetched = Updater::FetchLatest(&release, &error);
    if (!fetched) std::printf("  FetchLatest error: %ls\n", error.c_str());
    CHECK(fetched);
    if (!fetched) return;
    std::printf("  latest release: %ls (%ls)\n", release.version.c_str(), release.setupName.c_str());
    CHECK(!release.setupUrl.empty());
    CHECK(!release.sumsUrl.empty());

    std::wstring path;
    const bool downloaded = Updater::DownloadVerifiedInstaller(release, &path, &error);
    if (!downloaded) std::printf("  download error: %ls\n", error.c_str());
    CHECK(downloaded);
    if (downloaded) {
        std::printf("  verified installer: %ls\n", path.c_str());
        DeleteFileW(path.c_str());
    }
}

}  // namespace

int wmain() {
    wchar_t name[64] = {};
    swprintf_s(name, L"M-TaskbarHider-Test-%lu", GetCurrentProcessId());
    SetEnvironmentVariableW(L"MTH_STARTUP_NAME", name);

    std::printf("versions\n");
    TestVersions();
    std::printf("release parsing\n");
    TestReleaseParsing();
    std::printf("checksums\n");
    TestChecksums();
    std::printf("startup registration\n");
    TestStartup();

    wchar_t network[8] = {};
    if (GetEnvironmentVariableW(L"MTH_NETWORK_TESTS", network, ARRAYSIZE(network)) && network[0] == L'1') {
        std::printf("network (GitHub releases)\n");
        TestNetwork();
    }

    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
