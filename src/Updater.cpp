#include "Updater.h"

#include <bcrypt.h>
#include <shellapi.h>
#include <winhttp.h>

#include <cwchar>
#include <cwctype>
#include <vector>

#include "version.h"

namespace {

constexpr wchar_t kApiLatest[] =
    L"https://api.github.com/repos/MatanItzhaki12/M-TaskbarHider-WIN/releases/latest";
// Downloads are only ever accepted from this repository's own release assets.
constexpr wchar_t kDownloadPrefix[] =
    L"https://github.com/MatanItzhaki12/M-TaskbarHider-WIN/releases/download/";
constexpr wchar_t kReleaseTagPrefix[] =
    L"https://github.com/MatanItzhaki12/M-TaskbarHider-WIN/releases/tag/";
constexpr wchar_t kUninstallKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{B6F3D7A2-5C4E-4E8B-9A1F-3D2C7E6B9A41}_is1";

constexpr size_t kMaxApiBytes = 2 * 1024 * 1024;
constexpr size_t kMaxDownloadBytes = 64 * 1024 * 1024;

std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::wstring UserAgent() { return std::wstring(L"M-TaskbarHider/") + Updater::CurrentVersion(); }

struct HttpHandle {
    HINTERNET h = nullptr;
    explicit HttpHandle(HINTERNET handle) : h(handle) {}
    ~HttpHandle() {
        if (h) WinHttpCloseHandle(h);
    }
    HttpHandle(const HttpHandle&) = delete;
    HttpHandle& operator=(const HttpHandle&) = delete;
};

// GET `url`, appending the body to `body` (if non-null) or writing it to
// `file` (if valid). Follows redirects (GitHub asset downloads redirect to
// its CDN) but never from HTTPS to HTTP.
bool HttpGet(const std::wstring& url, std::string* body, HANDLE file, size_t maxBytes,
             std::wstring* error) {
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    wchar_t host[256] = {}, path[2048] = {};
    parts.lpszHostName = host;
    parts.dwHostNameLength = ARRAYSIZE(host);
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = ARRAYSIZE(path);
    wchar_t extra[1024] = {};
    parts.lpszExtraInfo = extra;
    parts.dwExtraInfoLength = ARRAYSIZE(extra);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) {
        *error = L"Invalid update URL.";
        return false;
    }

    HttpHandle session(WinHttpOpen(UserAgent().c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                   WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.h) {
        // WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY needs Windows 8.1+; fall back.
        session.h = WinHttpOpen(UserAgent().c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!session.h) {
        *error = L"Could not start an internet session.";
        return false;
    }
    WinHttpSetTimeouts(session.h, 10000, 10000, 15000, 30000);
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
    protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
    WinHttpSetOption(session.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));

    HttpHandle connection(WinHttpConnect(session.h, host, parts.nPort, 0));
    const std::wstring object = std::wstring(path) + extra;
    HttpHandle request(connection.h ? WinHttpOpenRequest(connection.h, L"GET", object.c_str(), nullptr,
                                                         WINHTTP_NO_REFERER,
                                                         WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                         WINHTTP_FLAG_SECURE)
                                    : nullptr);
    if (!request.h) {
        *error = L"Could not connect to GitHub.";
        return false;
    }
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    const wchar_t* headers = L"Accept: application/vnd.github+json\r\n";
    if (!WinHttpSendRequest(request.h, headers, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0,
                            0, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr)) {
        *error = L"Could not reach GitHub (offline?).";
        return false;
    }

    DWORD status = 0, size = sizeof(status);
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    if (status != 200) {
        *error = status == 404 ? L"No release found." : L"GitHub answered with HTTP " + std::to_wstring(status) + L".";
        return false;
    }

    size_t total = 0;
    std::vector<char> buffer(64 * 1024);
    for (;;) {
        DWORD read = 0;
        if (!WinHttpReadData(request.h, buffer.data(), static_cast<DWORD>(buffer.size()), &read)) {
            *error = L"The download was interrupted.";
            return false;
        }
        if (read == 0) break;
        total += read;
        if (total > maxBytes) {
            *error = L"The download is unexpectedly large.";
            return false;
        }
        if (body) body->append(buffer.data(), read);
        if (file != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            if (!WriteFile(file, buffer.data(), read, &written, nullptr) || written != read) {
                *error = L"Could not save the download.";
                return false;
            }
        }
    }
    return true;
}

// Value of the first "key": "string" pair at or after `from`.
std::string JsonString(const std::string& json, const std::string& key, size_t from = 0,
                       size_t* foundAt = nullptr) {
    const std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle, from);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = json.find_first_not_of(" \t\r\n", pos + 1);
    if (pos == std::string::npos || json[pos] != '"') return {};
    std::string value;
    for (size_t i = pos + 1; i < json.size(); ++i) {
        const char c = json[i];
        if (c == '"') {
            if (foundAt) *foundAt = i;
            return value;
        }
        if (c == '\\' && i + 1 < json.size()) {
            const char e = json[++i];
            switch (e) {
                case 'n': value += '\n'; break;
                case 't': value += '\t'; break;
                case 'u': value += '?'; i += 4; break;  // not needed for URLs or tags
                default: value += e; break;
            }
            continue;
        }
        value += c;
    }
    return {};
}

bool StartsWith(const std::wstring& s, const wchar_t* prefix) {
    return s.compare(0, wcslen(prefix), prefix) == 0;
}

bool EndsWithNoCase(const std::wstring& s, const std::wstring& suffix) {
    return s.size() >= suffix.size() &&
           _wcsicmp(s.c_str() + s.size() - suffix.size(), suffix.c_str()) == 0;
}

std::wstring FileNameOf(const std::wstring& url) {
    const size_t slash = url.find_last_of(L'/');
    return slash == std::wstring::npos ? url : url.substr(slash + 1);
}

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

std::wstring ExeDirectory() {
    wchar_t path[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    std::wstring dir = path;
    const size_t slash = dir.find_last_of(L'\\');
    return slash == std::wstring::npos ? dir : dir.substr(0, slash);
}

std::wstring InstallLocation(HKEY root) {
    wchar_t value[MAX_PATH * 2] = {};
    DWORD size = sizeof(value);
    if (RegGetValueW(root, kUninstallKey, L"InstallLocation", RRF_RT_REG_SZ, nullptr, value, &size) !=
        ERROR_SUCCESS) {
        return {};
    }
    std::wstring dir = value;
    while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'/')) dir.pop_back();
    return dir;
}

}  // namespace

namespace Updater {

int CompareVersions(const std::wstring& a, const std::wstring& b) {
    auto parse = [](const std::wstring& text, int out[3]) {
        out[0] = out[1] = out[2] = 0;
        size_t i = (!text.empty() && (text[0] == L'v' || text[0] == L'V')) ? 1 : 0;
        for (int part = 0; part < 3 && i < text.size(); ++part) {
            int value = 0;
            while (i < text.size() && iswdigit(text[i])) value = value * 10 + (text[i++] - L'0');
            out[part] = value;
            if (i < text.size() && text[i] == L'.') {
                ++i;
            } else {
                break;  // "+commit" or "-pre" suffixes are ignored
            }
        }
    };
    int va[3], vb[3];
    parse(a, va);
    parse(b, vb);
    for (int i = 0; i < 3; ++i) {
        if (va[i] != vb[i]) return va[i] < vb[i] ? -1 : 1;
    }
    return 0;
}

std::wstring CurrentVersion() {
    std::wstring v = Widen(APP_VERSION_STR);
    const size_t plus = v.find(L'+');
    return plus == std::wstring::npos ? v : v.substr(0, plus);
}

bool ParseLatestReleaseJson(const std::string& json, Release* release) {
    const std::wstring tag = Widen(JsonString(json, "tag_name"));
    if (tag.empty()) return false;
    *release = Release{};
    release->version = (tag[0] == L'v' || tag[0] == L'V') ? tag.substr(1) : tag;
    release->pageUrl = kReleaseTagPrefix + tag;

    size_t pos = 0, end = 0;
    for (;;) {
        const std::wstring url = Widen(JsonString(json, "browser_download_url", pos, &end));
        if (url.empty()) break;
        pos = end + 1;
        if (!StartsWith(url, kDownloadPrefix)) continue;  // never trust foreign hosts
        const std::wstring name = FileNameOf(url);
        if (_wcsicmp(name.c_str(), L"SHA256SUMS.txt") == 0) {
            release->sumsUrl = url;
        } else if (_wcsnicmp(name.c_str(), L"M-TaskbarHider-Setup-", 21) == 0 &&
                   EndsWithNoCase(name, L".exe")) {
            release->setupUrl = url;
            release->setupName = name;
        }
    }
    return true;
}

bool FindChecksum(const std::string& sums, const std::wstring& fileName, std::wstring* sha256) {
    size_t start = 0;
    while (start < sums.size()) {
        size_t end = sums.find('\n', start);
        if (end == std::string::npos) end = sums.size();
        std::string line = sums.substr(start, end - start);
        start = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        // Skip a UTF-8 byte order mark if present.
        if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF) line.erase(0, 3);
        const size_t space = line.find(' ');
        if (space != 64) continue;
        std::string name = line.substr(space);
        name.erase(0, name.find_first_not_of(" *"));
        if (_wcsicmp(Widen(name).c_str(), fileName.c_str()) == 0) {
            *sha256 = Lower(Widen(line.substr(0, 64)));
            return true;
        }
    }
    return false;
}

bool Sha256File(const std::wstring& path, std::wstring* hexLower) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    bool ok = false;
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) &&
        BCRYPT_SUCCESS(BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0))) {
        std::vector<UCHAR> buffer(64 * 1024);
        DWORD read = 0;
        ok = true;
        while (ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr) && read > 0) {
            if (!BCRYPT_SUCCESS(BCryptHashData(hash, buffer.data(), read, 0))) {
                ok = false;
                break;
            }
        }
        UCHAR digest[32] = {};
        if (ok && BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0))) {
            static const wchar_t hex[] = L"0123456789abcdef";
            hexLower->clear();
            for (UCHAR b : digest) {
                *hexLower += hex[b >> 4];
                *hexLower += hex[b & 0xF];
            }
        } else {
            ok = false;
        }
    }
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(file);
    return ok;
}

bool FetchLatest(Release* release, std::wstring* error) {
    std::string json;
    if (!HttpGet(kApiLatest, &json, INVALID_HANDLE_VALUE, kMaxApiBytes, error)) return false;
    if (!ParseLatestReleaseJson(json, release)) {
        *error = L"Unexpected answer from GitHub.";
        return false;
    }
    return true;
}

bool DownloadVerifiedInstaller(const Release& release, std::wstring* path, std::wstring* error) {
    if (release.setupUrl.empty() || release.sumsUrl.empty()) {
        *error = L"The latest release has no installer.";
        return false;
    }

    std::string sums;
    std::wstring expected;
    if (!HttpGet(release.sumsUrl, &sums, INVALID_HANDLE_VALUE, kMaxApiBytes, error)) return false;
    if (!FindChecksum(sums, release.setupName, &expected)) {
        *error = L"The release has no checksum for its installer.";
        return false;
    }

    wchar_t temp[MAX_PATH] = {};
    GetTempPathW(ARRAYSIZE(temp), temp);
    const std::wstring dir = std::wstring(temp) + L"M-TaskbarHider-Update";
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring target = dir + L"\\" + release.setupName;

    HANDLE file = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        *error = L"Could not save the update.";
        return false;
    }
    const bool downloaded = HttpGet(release.setupUrl, nullptr, file, kMaxDownloadBytes, error);
    CloseHandle(file);

    std::wstring actual;
    if (!downloaded || !Sha256File(target, &actual) || actual != expected) {
        if (downloaded) *error = L"The downloaded update failed its integrity check.";
        DeleteFileW(target.c_str());
        return false;
    }
    *path = target;
    return true;
}

Installation DetectInstallation() {
    Installation result;
    result.directory = ExeDirectory();
    const std::wstring& exeDir = result.directory;

    const std::wstring userDir = InstallLocation(HKEY_CURRENT_USER);
    if (!userDir.empty() && _wcsicmp(userDir.c_str(), exeDir.c_str()) == 0) {
        result.installed = true;
        result.perUser = true;
        return result;
    }
    const std::wstring machineDir = InstallLocation(HKEY_LOCAL_MACHINE);
    if (!machineDir.empty() && _wcsicmp(machineDir.c_str(), exeDir.c_str()) == 0) {
        result.installed = true;
        result.perUser = false;
        return result;
    }

    // No (matching) uninstall entry, but the setup program's uninstaller sits
    // next to us: still an installed copy. Whether it is per-user follows from
    // whether we can write to the folder without admin rights.
    if (GetFileAttributesW((exeDir + L"\\unins000.dat").c_str()) != INVALID_FILE_ATTRIBUTES &&
        GetFileAttributesW((exeDir + L"\\unins000.exe").c_str()) != INVALID_FILE_ATTRIBUTES) {
        result.installed = true;
        const std::wstring probe = exeDir + L"\\.write-test-" + std::to_wstring(GetCurrentProcessId());
        HANDLE file = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        result.perUser = file != INVALID_HANDLE_VALUE;
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    }
    return result;
}

bool LaunchInstaller(const std::wstring& installerPath, const Installation& installation) {
    // /UPDATE=1 tells our setup script to keep the startup choice untouched and
    // to start the app again when it is done.
    std::wstring args = L"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /UPDATE=1 ";
    args += installation.perUser ? L"/CURRENTUSER" : L"/ALLUSERS";
    // Always upgrade the copy that is running, wherever it was installed.
    args += L" /DIR=\"" + installation.directory + L"\"";
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOASYNC;
    sei.lpVerb = installation.perUser ? L"open" : L"runas";
    sei.lpFile = installerPath.c_str();
    sei.lpParameters = args.c_str();
    sei.nShow = SW_HIDE;
    return ShellExecuteExW(&sei) != FALSE;
}

}  // namespace Updater
