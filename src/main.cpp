// Claude Usage Monitor: shows how much of Claude's 5-hour and weekly limits is used, on the taskbar.
// The taskbar strip is BatteryHub's widget (widget.cpp, GPLv3, only the icon glyph changed).
//
//   ClaudeUsage.exe               runs the taskbar strip (and updates itself from GitHub Releases)
//   ClaudeUsage.exe --statusline  Claude Code status line command: saves stdin to usage.json, prints one line
//   ClaudeUsage.exe --selftest    checks the parsers
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <atomic>
#include <mutex>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>
#include "widget.h"
#include "i18n.h"

#ifndef APP_VERSION
#define APP_VERSION "0.0.0"  // set by build.bat / release.ps1
#endif

namespace {

constexpr const wchar_t* kLatestRelease = L"https://api.github.com/repos/luanwolf/ClaudeUsageMonitor/releases/latest";
constexpr UINT WM_WIDGET_CLICK = WM_APP + 3;
constexpr UINT_PTR TIMER_READ = 1, TIMER_POS = 2;

HINSTANCE g_inst;
HWND g_hwnd;
UINT g_taskbarCreated;
bool g_alive;

struct Window { double used = -1; long long resetsAt = 0; };  // used = -1: not reported
struct Usage { Window fiveHour, sevenDay; };

// Number after "key": inside [from, to) of the text, or -1. The rate_limits objects hold only plain numbers.
double NumberAfter(const std::string& s, const char* key, size_t from, size_t to) {
    size_t k = s.find(std::string("\"") + key + "\"", from);
    if (k == std::string::npos || k >= to) return -1;
    size_t c = s.find(':', k);
    if (c == std::string::npos || c >= to) return -1;
    char* end = nullptr;
    double v = strtod(s.c_str() + c + 1, &end);
    return end == s.c_str() + c + 1 ? -1 : v;
}

Window ReadWindow(const std::string& s, const char* name) {
    Window w;
    size_t rl = s.find("\"rate_limits\"");
    if (rl == std::string::npos) return w;
    size_t k = s.find(std::string("\"") + name + "\"", rl);
    if (k == std::string::npos) return w;
    size_t open = s.find('{', k), close = s.find('}', open);
    if (open == std::string::npos || close == std::string::npos) return w;
    w.used = NumberAfter(s, "used_percentage", open, close);
    w.resetsAt = (long long)NumberAfter(s, "resets_at", open, close);
    return w;
}

Usage Parse(const std::string& s) { return { ReadWindow(s, "five_hour"), ReadWindow(s, "seven_day") }; }

// Percent used now; a window whose reset time has passed starts again at 0.
int Used(const Window& w, long long now) {
    if (w.used < 0) return -1;
    if (w.resetsAt > 0 && now >= w.resetsAt) return 0;
    int used = (int)(w.used + 0.5);
    return used < 0 ? 0 : used > 100 ? 100 : used;
}

std::wstring DataPath() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    if (!n || n >= MAX_PATH) return L"";
    std::wstring dir = std::wstring(buf) + L"\\ClaudeUsage";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\usage.json";
}

std::string ReadFileAll(const std::wstring& path) {
    std::string out;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return out;
    char buf[4096]; DWORD n;
    while (ReadFile(h, buf, sizeof buf, &n, nullptr) && n) out.append(buf, n);
    CloseHandle(h);
    return out;
}

// ---- Polling Anthropic directly (the desktop app does not run the status line command) ----
// shortcut: uses the undocumented endpoint behind Claude Code's /usage and the CLI's saved login;
// if Anthropic changes either, the strip falls back to dimmed last values.

std::atomic<bool> g_stale;  // the last poll failed: show the last values dimmed

// Text value of "key":"..." (no escapes expected in tokens or dates), or "".
std::string StringAfter(const std::string& s, const char* key, size_t from = 0) {
    size_t k = s.find(std::string("\"") + key + "\"", from);
    if (k == std::string::npos) return "";
    size_t q1 = s.find('"', s.find(':', k) + 1);
    size_t q2 = q1 == std::string::npos ? q1 : s.find('"', q1 + 1);
    return q2 == std::string::npos ? "" : s.substr(q1 + 1, q2 - q1 - 1);
}

// "2026-12-03T17:00:00.123+00:00" (UTC) -> epoch seconds, 0 if unreadable.
long long IsoToEpoch(const std::string& iso) {
    tm t = {};
    if (sscanf(iso.c_str(), "%d-%d-%dT%d:%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec) != 6)
        return 0;
    t.tm_year -= 1900; t.tm_mon -= 1;
    long long e = _mkgmtime(&t);
    return e < 0 ? 0 : e;
}

// The /api/oauth/usage answer: {"five_hour":{"utilization":23.0,"resets_at":"..."},"seven_day":{...}}
Window ReadApiWindow(const std::string& s, const char* name) {
    Window w;
    size_t k = s.find(std::string("\"") + name + "\"");
    if (k == std::string::npos) return w;
    size_t open = s.find('{', k), close = s.find('}', open);
    if (open == std::string::npos || close == std::string::npos) return w;
    w.used = NumberAfter(s, "utilization", open, close);
    std::string r = StringAfter(s, "resets_at", open);
    if (s.find("\"resets_at\"", open) < close) w.resetsAt = IsoToEpoch(r);
    return w;
}

// HTTPS request (redirects followed); the answer's body on status 200, else "".
std::string Https(const std::wstring& url, const wchar_t* verb, const std::wstring& hdr, const std::string& data = "") {
    std::string body;
    wchar_t host[256], path[4096];
    URL_COMPONENTS u = { sizeof u };
    u.lpszHostName = host; u.dwHostNameLength = 256;
    u.lpszUrlPath = path; u.dwUrlPathLength = 4096;  // the query stays in the path here
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u) || u.nScheme != INTERNET_SCHEME_HTTPS) return body;
    HINTERNET ses = WinHttpOpen(L"ClaudeUsageMonitor/" APP_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!ses) return body;
    WinHttpSetTimeouts(ses, 10000, 10000, 10000, 30000);
    HINTERNET con = WinHttpConnect(ses, host, u.nPort, 0);
    HINTERNET req = con ? WinHttpOpenRequest(con, verb, path, nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr;
    DWORD status = 0, sz = sizeof status;
    if (req && WinHttpSendRequest(req, hdr.c_str(), (DWORD)-1L, (void*)data.data(), (DWORD)data.size(), (DWORD)data.size(), 0) &&
        WinHttpReceiveResponse(req, nullptr) &&
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &sz, nullptr) &&
        status == 200) {
        char buf[4096]; DWORD n;
        while (WinHttpReadData(req, buf, sizeof buf, &n) && n) body.append(buf, n);
    }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return body;
}

bool WriteAtomic(const std::wstring& path, const std::string& data) {
    std::wstring tmp = path + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD w; BOOL ok = WriteFile(h, data.data(), (DWORD)data.size(), &w, nullptr) && w == data.size();
    CloseHandle(h);
    return ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

// Replaces the value of "key" (a string or a number) in place, keeping the rest of the JSON as it is.
bool SetValue(std::string& s, const char* key, const std::string& raw) {
    size_t k = s.find(std::string("\"") + key + "\"");
    if (k == std::string::npos) return false;
    size_t v = s.find_first_not_of(" \t\r\n", s.find(':', k) + 1);
    if (v == std::string::npos) return false;
    size_t end = s[v] == '"' ? s.find('"', v + 1) + 1 : s.find_first_of(",}", v);
    if (end == std::string::npos || end == 0) return false;
    s.replace(v, end - v, raw);
    return true;
}

// The access token lasts a few hours and only the CLI renews it while you use it, so the monitor renews it
// the same way Claude Code does and saves the new tokens back where the CLI reads them.
bool RenewLogin(std::string& cred, const std::wstring& credPath) {
    std::string refresh = StringAfter(cred, "refreshToken");
    if (refresh.empty()) return false;
    std::string scope;
    size_t a = cred.find("\"scopes\""), b = a == std::string::npos ? a : cred.find(']', a);
    if (b != std::string::npos)
        for (size_t q = cred.find('"', cred.find('[', a)); q < b; q = cred.find('"', q + 1)) {
            size_t e = cred.find('"', q + 1);
            scope += (scope.empty() ? "" : " ") + cred.substr(q + 1, e - q - 1);
            q = e;
        }
    std::string req = "{\"grant_type\":\"refresh_token\",\"refresh_token\":\"" + refresh +
                      "\",\"client_id\":\"9d1c250a-e61b-44d9-88ed-5944d1962f5e\",\"scope\":\"" + scope + "\"}";
    std::string res = Https(L"https://platform.claude.com/v1/oauth/token", L"POST", L"Content-Type: application/json\r\n", req);
    std::string access = StringAfter(res, "access_token"), newRefresh = StringAfter(res, "refresh_token");
    double expiresIn = NumberAfter(res, "expires_in", 0, std::string::npos);
    if (access.empty() || expiresIn <= 0) return false;
    std::string next = cred;
    char ms[32]; snprintf(ms, sizeof ms, "%lld", (long long)time(nullptr) * 1000 + (long long)expiresIn * 1000);
    if (!SetValue(next, "accessToken", "\"" + access + "\"") || !SetValue(next, "expiresAt", ms) ||
        (!newRefresh.empty() && !SetValue(next, "refreshToken", "\"" + newRefresh + "\"")))
        return false;
    if (!WriteAtomic(credPath, next)) return false;
    cred = next;
    return true;
}

// Polls the usage and saves it in the status line's format, so Refresh() reads one file either way.
void Poll() {
    static std::mutex one;  // the timer and "Atualizar agora" must not renew the login at the same time
    std::lock_guard<std::mutex> lock(one);
    wchar_t home[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    std::wstring credPath = n && n < MAX_PATH ? std::wstring(home) + L"\\.claude\\.credentials.json" : L"";
    std::string cred = credPath.empty() ? "" : ReadFileAll(credPath);
    double expiresAt = NumberAfter(cred, "expiresAt", 0, std::string::npos);  // ms
    if (expiresAt > 0 && expiresAt / 1000 < time(nullptr) + 300) RenewLogin(cred, credPath);
    std::string tok = StringAfter(cred, "accessToken");
    std::wstring hdr = L"Authorization: Bearer " + std::wstring(tok.begin(), tok.end()) + L"\r\nanthropic-beta: oauth-2025-04-20\r\n";
    std::string body = tok.empty() ? "" : Https(L"https://api.anthropic.com/api/oauth/usage", L"GET", hdr);
    Window a = ReadApiWindow(body, "five_hour"), b = ReadApiWindow(body, "seven_day");
    g_stale = a.used < 0 && b.used < 0;
    if (g_stale) return;
    char out[256];
    snprintf(out, sizeof out, "{\"rate_limits\":{\"five_hour\":{\"used_percentage\":%g,\"resets_at\":%lld},"
             "\"seven_day\":{\"used_percentage\":%g,\"resets_at\":%lld}}}", a.used, a.resetsAt, b.used, b.resetsAt);
    WriteAtomic(DataPath(), out);
}

DWORD WINAPI PollThread(void*) {
    for (;;) {
        Poll();
        PostMessageW(g_hwnd, WM_TIMER, TIMER_READ, 0);  // redraw now
        Sleep(g_stale ? 30 * 1000 : 5 * 60 * 1000);  // retry soon after a failure (no network yet at startup)
    }
}

DWORD WINAPI PollOnce(void*) { Poll(); PostMessageW(g_hwnd, WM_TIMER, TIMER_READ, 0); return 0; }

// ---- Self-update from GitHub Releases ----

// True when tag "v1.2.10" is a later version than "1.2.9".
bool Newer(const std::string& tag, const char* current) {
    int a[3] = {}, b[3] = {};
    if (sscanf(tag.c_str() + (tag.size() && (tag[0] == 'v' || tag[0] == 'V')), "%d.%d.%d", &a[0], &a[1], &a[2]) < 1) return false;
    sscanf(current, "%d.%d.%d", &b[0], &b[1], &b[2]);
    for (int i = 0; i < 3; i++) if (a[i] != b[i]) return a[i] > b[i];
    return false;
}

std::string Sha256Hex(const std::string& data) {
    unsigned char h[32];
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, (PUCHAR)data.data(), (ULONG)data.size(), h, 32) != 0) return "";
    std::string hex; char b[3];
    for (unsigned char c : h) { snprintf(b, 3, "%02x", c); hex += b; }
    return hex;
}

std::wstring ExePath() {
    wchar_t p[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, p, MAX_PATH);
    return n && n < MAX_PATH ? p : L"";
}

// Checks the latest release; when it is newer, downloads ClaudeUsage.exe, checks its SHA-256 against the digest
// GitHub publishes for the asset, swaps it in and restarts. Returns a message for the "check" menu item.
std::wstring CheckForUpdate() {
    static std::mutex one;
    std::lock_guard<std::mutex> lock(one);
    std::string rel = Https(kLatestRelease, L"GET", L"Accept: application/vnd.github+json\r\n");
    std::string tag = StringAfter(rel, "tag_name");
    if (tag.empty()) return L"Não foi possível verificar atualizações agora. Verifique a internet.";
    std::wstring wtag(tag.begin(), tag.end());
    if (!Newer(tag, APP_VERSION)) return L"Você já está na versão mais recente (" + wtag + L").";
    size_t a = rel.find("\"name\":\"ClaudeUsage.exe\"");
    size_t urlAt = a == std::string::npos ? a : rel.find("\"browser_download_url\"", a);
    size_t digestAt = a == std::string::npos ? a : rel.find("\"digest\"", a);
    if (urlAt == std::string::npos || digestAt > urlAt) return L"A versão " + wtag + L" não tem o ClaudeUsage.exe verificável.";
    std::string url = StringAfter(rel, "browser_download_url", a), digest = StringAfter(rel, "digest", a);
    if (digest.rfind("sha256:", 0) != 0) return L"A versão " + wtag + L" não tem o ClaudeUsage.exe verificável.";
    std::string bin = Https(std::wstring(url.begin(), url.end()), L"GET", L"");
    if (bin.empty() || Sha256Hex(bin) != digest.substr(7)) return L"O download da versão " + wtag + L" falhou ou não confere.";
    std::wstring exe = ExePath(), old = exe + L".old", fresh = exe + L".new";
    if (exe.empty() || !WriteAtomic(fresh, bin)) return L"Não foi possível gravar a atualização.";
    if (!MoveFileExW(exe.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(fresh.c_str()); return L"Não foi possível trocar o executável."; }
    if (!MoveFileExW(fresh.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(old.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING);
        return L"Não foi possível trocar o executável.";
    }
    ShellExecuteW(nullptr, L"open", exe.c_str(), L"--updated", nullptr, SW_SHOWNORMAL);
    PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
    return L"";
}

DWORD WINAPI UpdateThread(void* manual) {
    if (manual) {
        std::wstring msg = CheckForUpdate();
        if (!msg.empty()) MessageBoxW(nullptr, msg.c_str(), L"Claude Usage Monitor", MB_OK | MB_ICONINFORMATION | MB_TOPMOST);
        return 0;
    }
    Sleep(60 * 1000);  // let the network come up after logon
    for (;;) { CheckForUpdate(); Sleep(6 * 60 * 60 * 1000); }
}

// ---- Per-user install, as GlowBar and LED Controller do: the exe lives in its own folder, starts with
// Windows, has a Start menu shortcut and is listed in Installed apps (publisher Heyash Softwares). ----

constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kUninstallKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\ClaudeUsageMonitor";
constexpr const wchar_t* kRunName = L"ClaudeUsageMonitor";

// %LOCALAPPDATA%\ClaudeUsage: next to usage.json, where Claude Code's status line command already points.
std::wstring InstallDir() {
    std::wstring data = DataPath();
    return data.empty() ? L"" : data.substr(0, data.rfind(L'\\'));
}
std::wstring InstalledExe() { std::wstring d = InstallDir(); return d.empty() ? L"" : d + L"\\ClaudeUsage.exe"; }

std::wstring StartMenuLink() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
    return n && n < MAX_PATH ? std::wstring(buf) + L"\\Microsoft\\Windows\\Start Menu\\Programs\\Claude Usage Monitor.lnk" : L"";
}

// "1.2.3" of an exe's version resource, or "".
std::string FileVersion(const std::wstring& path) {
    DWORD size = GetFileVersionInfoSizeW(path.c_str(), nullptr);
    std::vector<char> data(size);
    VS_FIXEDFILEINFO* fi = nullptr;
    UINT len = 0;
    if (!size || !GetFileVersionInfoW(path.c_str(), 0, size, data.data()) ||
        !VerQueryValueW(data.data(), L"\\", (void**)&fi, &len) || !fi)
        return "";
    char v[48];
    snprintf(v, sizeof v, "%u.%u.%u", HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS), HIWORD(fi->dwFileVersionLS));
    return v;
}

bool AutoStart() {
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunName, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}
void SetAutoStart(bool on) {
    if (!on) { RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunName); return; }
    std::wstring v = L"\"" + ExePath() + L"\"";
    RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunName, REG_SZ, v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
}

// A copy opened from anywhere else (a download, the build folder) installs itself, unless the installed copy
// is newer, and opens the installed one. False: keep running from here.
bool InstallAndOpen() {
    std::wstring exe = ExePath(), inst = InstalledExe();
    if (exe.empty() || inst.empty() || !lstrcmpiW(exe.c_str(), inst.c_str())) return false;
    if (!Newer(FileVersion(inst), APP_VERSION)) CopyFileW(exe.c_str(), inst.c_str(), FALSE);  // fails while it runs: fine
    return GetFileAttributesW(inst.c_str()) != INVALID_FILE_ATTRIBUTES &&
           (INT_PTR)ShellExecuteW(nullptr, L"open", inst.c_str(), nullptr, InstallDir().c_str(), SW_SHOWNORMAL) > 32;
}

void SetString(HKEY k, const wchar_t* name, const std::wstring& v) {
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
}

// Runs at every start of the installed copy, so the listed version and the autostart path stay current.
void Register() {
    std::wstring exe = ExePath();
    HKEY k;
    bool first = RegOpenKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, KEY_READ, &k) != ERROR_SUCCESS;
    if (!first) RegCloseKey(k);
    if (first || AutoStart()) SetAutoStart(true);  // on by default; the menu can turn it off
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
        WIN32_FILE_ATTRIBUTE_DATA fa{};
        DWORD kb = GetFileAttributesExW(exe.c_str(), GetFileExInfoStandard, &fa) ? fa.nFileSizeLow / 1024 : 0, one = 1;
        SetString(k, L"DisplayName", L"Claude Usage Monitor");
        SetString(k, L"DisplayVersion", L"" APP_VERSION);
        SetString(k, L"Publisher", L"Heyash Softwares");
        SetString(k, L"DisplayIcon", exe);
        SetString(k, L"InstallLocation", InstallDir());
        SetString(k, L"UninstallString", L"\"" + exe + L"\" --uninstall");
        RegSetValueExW(k, L"EstimatedSize", 0, REG_DWORD, (const BYTE*)&kb, sizeof kb);
        RegSetValueExW(k, L"NoModify", 0, REG_DWORD, (const BYTE*)&one, sizeof one);
        RegSetValueExW(k, L"NoRepair", 0, REG_DWORD, (const BYTE*)&one, sizeof one);
        RegCloseKey(k);
    }
    std::wstring link = StartMenuLink();
    if (link.empty() || GetFileAttributesW(link.c_str()) != INVALID_FILE_ATTRIBUTES) return;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW* sl = nullptr;
    IPersistFile* pf = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl)))) {
        sl->SetPath(exe.c_str());
        sl->SetWorkingDirectory(InstallDir().c_str());
        sl->SetDescription(L"Uso dos limites do Claude na barra de tarefas");
        if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf)))) { pf->Save(link.c_str(), TRUE); pf->Release(); }
        sl->Release();
    }
    CoUninitialize();
}

// --uninstall (from Installed apps): closes the running copy and removes everything it added.
int Uninstall() {
    if (MessageBoxW(nullptr, L"Remover o Claude Usage Monitor?\n\nO app será fechado e apagado, junto com o atalho e o início com o Windows.",
                    L"Claude Usage Monitor", MB_YESNO | MB_ICONQUESTION | MB_TOPMOST) != IDYES)
        return 0;
    if (HWND running = FindWindowW(L"ClaudeUsageMonitor", nullptr)) PostMessageW(running, WM_CLOSE, 0, 0);
    SetAutoStart(false);
    DeleteFileW(StartMenuLink().c_str());
    RegDeleteKeyW(HKEY_CURRENT_USER, kUninstallKey);
    // The exe cannot delete itself while it runs: a hidden cmd waits for it to exit.
    std::wstring cmd = L"cmd.exe /c ping 127.0.0.1 -n 3 >nul & rmdir /s /q \"" + InstallDir() + L"\"";
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    STARTUPINFOW si{ sizeof si };
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, tmp, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return 0;
}

// Popup menus follow the Windows light / dark mode (uxtheme's unnamed SetPreferredAppMode and FlushMenuThemes).
void ApplyMenuTheme(bool light) {
    static HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux) return;
    auto setMode = (int(WINAPI*)(int))GetProcAddress(ux, MAKEINTRESOURCEA(135));
    auto flush = (void(WINAPI*)())GetProcAddress(ux, MAKEINTRESOURCEA(136));
    if (setMode) setMode(light ? 3 : 2);  // ForceLight / ForceDark
    if (flush) flush();
}

std::wstring Until(long long resetsAt, long long now) {
    if (resetsAt <= now) return L"";
    long long m = (resetsAt - now + 59) / 60;
    wchar_t b[64];
    if (m >= 24 * 60) swprintf(b, 64, L"renova em %lld d %lld h", m / 1440, m % 1440 / 60);
    else swprintf(b, 64, L"renova em %lld h %02lld min", m / 60, m % 60);
    return b;
}

// --statusline: Claude Code passes its session JSON on stdin. Keep only sessions that report rate limits,
// so a session without them (API key) does not wipe the last known values.
int StatusLine() {
    std::string in; char buf[4096]; DWORD n;
    HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
    while (ReadFile(hin, buf, sizeof buf, &n, nullptr) && n) in.append(buf, n);
    Usage u = Parse(in);
    long long now = time(nullptr);
    std::wstring path = DataPath();
    if (!path.empty() && (u.fiveHour.used >= 0 || u.sevenDay.used >= 0)) {
        std::wstring tmp = path + L".tmp";
        HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD w; BOOL ok = WriteFile(h, in.data(), (DWORD)in.size(), &w, nullptr);
            CloseHandle(h);
            if (ok) MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
    }
    char line[96] = "";
    int a = Used(u.fiveHour, now), b = Used(u.sevenDay, now);
    if (a >= 0 || b >= 0) snprintf(line, sizeof line, "5h: %d%% usado | semana: %d%% usado", a, b);
    DWORD w; WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), line, (DWORD)strlen(line), &w, nullptr);
    return 0;
}

WidgetItem Item(const wchar_t* label, const wchar_t* name, const Window& w, long long now) {
    WidgetItem it;
    it.percent = Used(w, now);
    it.label = label;
    it.name = name;
    it.low = it.percent >= 85;  // red when almost used up
    it.accent = Accent::Claude;
    it.status = it.percent < 0 ? L"sem dados ainda" : std::to_wstring(it.percent) + L"% usado";
    std::wstring until = Until(w.resetsAt, now);
    if (!until.empty() && it.percent > 0) it.info.push_back(until);
    return it;
}

void Refresh() {
    if (!g_alive) return;
    Usage u = Parse(ReadFileAll(DataPath()));
    long long now = time(nullptr);
    std::vector<WidgetItem> items = { Item(L"5h", L"Claude: janela de 5 horas", u.fiveHour, now),
                                      Item(L"7d", L"Claude: limite semanal", u.sevenDay, now) };
    items[1].low = false;  // the weekly level stays in the normal color, only the 5 h window turns red
    for (auto& it : items) it.dim = g_stale;
    std::wstring tip = L"Claude: 5h " + items[0].status + L", semana " + items[1].status;
    if (items[0].percent < 0 && items[1].percent < 0)
        tip = L"Claude: sem dados. Faça login no Claude Code de terminal (claude, depois /login).";
    else if (g_stale) tip += L" (desatualizado: faça login de novo no Claude Code de terminal)";
    widget::SetItems(items, tip);
}

bool LightTaskbar() {
    DWORD v = 0, sz = sizeof v;
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                        L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &sz) == ERROR_SUCCESS && v;
}

void EnsureWidget() {
    if (!g_alive) g_alive = widget::Create(g_inst, g_hwnd, WM_WIDGET_CLICK, LightTaskbar());
    Refresh();
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == g_taskbarCreated && m) { widget::Destroy(); g_alive = false; EnsureWidget(); return 0; }
    switch (m) {
    case WM_TIMER:
        if (wp == TIMER_READ) Refresh();
        else if (g_alive && !widget::Reposition()) { widget::Destroy(); g_alive = false; EnsureWidget(); }
        return 0;
    case WM_SETTINGCHANGE:
        if (g_alive) widget::SetLightTheme(LightTaskbar());
        ApplyMenuTheme(LightTaskbar());
        return 0;
    case WM_WIDGET_CLICK: {
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, L"Claude Usage Monitor v" APP_VERSION);
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 1, L"Atualizar agora");
        AppendMenuW(menu, MF_STRING, 3, L"Verificar atualização");
        AppendMenuW(menu, MF_STRING | (AutoStart() ? MF_CHECKED : 0), 4, L"Iniciar com o Windows");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 2, L"Sair");
        POINT pt; GetCursorPos(&pt);
        SetForegroundWindow(h);
        int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, h, nullptr);
        DestroyMenu(menu);
        if (cmd == 1) CloseHandle(CreateThread(nullptr, 0, PollOnce, nullptr, 0, nullptr));
        if (cmd == 2) DestroyWindow(h);
        if (cmd == 3) CloseHandle(CreateThread(nullptr, 0, UpdateThread, (void*)1, 0, nullptr));
        if (cmd == 4) SetAutoStart(!AutoStart());
        return 0;
    }
    case WM_DESTROY:
        widget::Destroy();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

void SelfTest() {
    std::string j = R"({"model":{"id":"x"},"rate_limits":{"five_hour":{"used_percentage":23.5,"resets_at":2000},)"
                    R"("seven_day":{"resets_at":1000,"used_percentage":41}}})";
    Usage u = Parse(j);
    assert(u.fiveHour.used == 23.5 && u.fiveHour.resetsAt == 2000);
    assert(u.sevenDay.used == 41 && u.sevenDay.resetsAt == 1000);
    assert(Used(u.fiveHour, 1500) == 24);   // 23.5, rounded
    assert(Used(u.sevenDay, 1500) == 0);    // reset already passed
    assert(Parse(R"({"rate_limits":{"seven_day":{"used_percentage":5,"resets_at":9}}})").fiveHour.used == -1);
    assert(Parse("{}").sevenDay.used == -1);
    assert(Parse(R"({"rate_limits":{"five_hour":{"used_percentage":130}}})").fiveHour.used == 130);
    assert(Used(Window{130, 0}, 0) == 100);
    assert(IsoToEpoch("1970-01-02T00:00:00.5+00:00") == 86400);
    std::string api = R"({"five_hour":{"utilization":42.0,"resets_at":"1970-01-01T01:00:00+00:00"},"seven_day":{"utilization":7,"resets_at":null}})";
    assert(ReadApiWindow(api, "five_hour").used == 42 && ReadApiWindow(api, "five_hour").resetsAt == 3600);
    assert(ReadApiWindow(api, "seven_day").used == 7 && ReadApiWindow(api, "seven_day").resetsAt == 0);
    assert(ReadApiWindow("", "five_hour").used == -1);
    assert(StringAfter(R"({"claudeAiOauth":{"accessToken":"abc","x":1}})", "accessToken") == "abc");
    std::string c = R"({"claudeAiOauth":{"accessToken":"old","refreshToken":"r1","expiresAt":123,"scopes":["a","b"]}})";
    assert(SetValue(c, "accessToken", "\"new\"") && SetValue(c, "expiresAt", "456") && SetValue(c, "refreshToken", "\"r2\""));
    assert(c == R"({"claudeAiOauth":{"accessToken":"new","refreshToken":"r2","expiresAt":456,"scopes":["a","b"]}})");
    assert(!SetValue(c, "missing", "1"));
    assert(Newer("v1.0.1", "1.0.0") && Newer("v1.10.0", "1.9.9") && Newer("2.0.0", "1.99.99"));
    assert(!Newer("v1.0.0", "1.0.0") && !Newer("v0.9.9", "1.0.0") && !Newer("", "1.0.0") && !Newer("vX", "1.0.0"));
    assert(Sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    puts("selftest ok");
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmd, int) {
    if (wcsstr(cmd, L"--statusline")) return StatusLine();
    if (wcsstr(cmd, L"--selftest")) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) freopen("CONOUT$", "w", stdout);
        SelfTest();
        return 0;
    }
    if (wcsstr(cmd, L"--uninstall")) return Uninstall();
    if (!wcsstr(cmd, L"--updated") && InstallAndOpen()) return 0;
    HANDLE once = CreateMutexW(nullptr, TRUE, L"ClaudeUsageMonitor.single");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // Restarted by the updater: wait for the old copy to exit; otherwise another copy is already running.
        if (!wcsstr(cmd, L"--updated") || WaitForSingleObject(once, 15000) == WAIT_TIMEOUT) return 0;
    }
    DeleteFileW((ExePath() + L".old").c_str());  // left by the last update
    if (!lstrcmpiW(ExePath().c_str(), InstalledExe().c_str())) Register();
    ApplyMenuTheme(LightTaskbar());

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    i18n::Init();
    g_inst = inst;
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"ClaudeUsageMonitor";
    RegisterClassW(&wc);
    // Hidden top-level window (not message-only) so it receives the TaskbarCreated broadcast.
    g_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    EnsureWidget();
    SetTimer(g_hwnd, TIMER_READ, 15000, nullptr);
    SetTimer(g_hwnd, TIMER_POS, 250, nullptr);  // keeps up with GlowBar's widget showing and hiding
    CloseHandle(CreateThread(nullptr, 0, PollThread, nullptr, 0, nullptr));
    CloseHandle(CreateThread(nullptr, 0, UpdateThread, nullptr, 0, nullptr));

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    CloseHandle(once);
    return 0;
}
