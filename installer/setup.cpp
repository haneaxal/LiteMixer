// =============================================================================
//  setup.cpp — LiteMixer installer AND uninstaller (one small exe)
//  Made by Hane Axal
// =============================================================================
//  LiteMixer.exe is stored INSIDE this exe as a resource (see setup.rc).
//
//  The installer is one small window drawn in LiteMixer's own soft style
//  (same colours, raised cards, pressed-in fields, round switches). It follows
//  Windows' light / dark app mode.
//
//  Install (double-click):
//    * choose the folder (default %LOCALAPPDATA%\Programs\LiteMixer). The files
//      always go in a folder called "LiteMixer", so uninstalling never touches
//      anything else.
//    * installs for the current user only, so no admin prompt
//        <folder>\LiteMixer.exe
//        <folder>\uninstall.exe   (a copy of this exe)
//    * Start Menu shortcut, optional desktop shortcut
//    * entry in Settings > Apps > Installed apps (so it can be uninstalled normally)
//    * optional: start with Windows (the same registry value the app's own switch uses)
//    * installing over an existing copy replaces it (settings are kept); if the
//      new folder is different, the old copy is removed
//
//  Uninstall (uninstall.exe /uninstall, which Windows runs from "Installed apps"):
//    removes all of the above; optionally also the user's settings and themes.
//
//  Command-line options:  /S = silent (no window)   /DIR=<folder>   /uninstall
//
//  Contents
//    1. Constants, paths, registry helpers
//    2. Install / uninstall work
//    3. Look: colours, fonts, drawing helpers (copied from the app's style)
//    4. Pages (install, progress, done, error, uninstall, removed)
//    5. Window: messages, mouse, keyboard
//    6. Entry point
// =============================================================================
#define UNICODE
#define _UNICODE
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
using namespace Gdiplus;

// =============================================================================
// 1. Constants, paths, registry helpers
// =============================================================================
static const wchar_t* VERSION = L"1.4";
static const wchar_t* MAKER = L"Hane Axal";
static const wchar_t* UNINST_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\LiteMixer";
static const wchar_t* RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const int RES_APP_EXE = 100;     // LiteMixer.exe inside this exe

static HINSTANCE gInst;

static std::wstring Known(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr; std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) r = p;
    CoTaskMemFree(p);
    return r;
}
static std::wstring DefaultDir()   { return Known(FOLDERID_UserProgramFiles) + L"\\LiteMixer"; } // %LOCALAPPDATA%\Programs
static std::wstring StartMenuLnk() { return Known(FOLDERID_Programs) + L"\\LiteMixer.lnk"; }
static std::wstring DesktopLnk()   { return Known(FOLDERID_Desktop) + L"\\LiteMixer.lnk"; }
static std::wstring SettingsDir()  { return Known(FOLDERID_RoamingAppData) + L"\\LiteMixer"; }   // %APPDATA%\LiteMixer
static std::wstring SelfPath() { wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH); return p; }
static std::wstring Parent(const std::wstring& p) { size_t i = p.find_last_of(L'\\'); return i == std::wstring::npos ? p : p.substr(0, i); }
static std::wstring Leaf(const std::wstring& p) { size_t i = p.find_last_of(L'\\'); return i == std::wstring::npos ? p : p.substr(i + 1); }
static bool Exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
static std::wstring Trim(std::wstring s) {
    while (!s.empty() && (s.back() == L'\\' || s.back() == L'/' || s.back() == L' ' || s.back() == L'"')) s.pop_back();
    while (!s.empty() && (s[0] == L' ' || s[0] == L'"')) s.erase(0, 1);
    return s;
}
// Files always live in a folder named "LiteMixer" (picking D:\Apps gives D:\Apps\LiteMixer).
static std::wstring Normalize(std::wstring d) {
    d = Trim(d);                                           // "D:\" -> "D:" -> "D:\LiteMixer"
    if (_wcsicmp(Leaf(d).c_str(), L"LiteMixer")) d += L"\\LiteMixer";
    return d;
}

static std::wstring RegStr(HKEY root, const wchar_t* key, const wchar_t* name) {
    wchar_t buf[1024]; DWORD sz = sizeof buf;
    if (RegGetValueW(root, key, name, RRF_RT_REG_SZ, nullptr, buf, &sz) == ERROR_SUCCESS) return buf;
    return L"";
}
static void SetStr(HKEY k, const wchar_t* name, const std::wstring& v) {
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
}
static void SetDword(HKEY k, const wchar_t* name, DWORD v) { RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof v); }
static std::wstring InstalledDir() { return Trim(RegStr(HKEY_CURRENT_USER, UNINST_KEY, L"InstallLocation")); }

// =============================================================================
// 2. Install / uninstall work
// =============================================================================
// Closes any running LiteMixer so its exe can be replaced or deleted.
// The app has no "quit" message, so: remove its tray icon, then end the process.
static void StopRunning() {
    for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, L"LiteMixerWnd", nullptr)) != nullptr;) {
        NOTIFYICONDATAW n{ sizeof n }; n.hWnd = w; n.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &n);
    }
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe{ sizeof pe };
    if (Process32FirstW(snap, &pe)) do {
        if (!_wcsicmp(pe.szExeFile, L"LiteMixer.exe")) {
            HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
            if (h) { TerminateProcess(h, 0); WaitForSingleObject(h, 3000); CloseHandle(h); }
        }
    } while (Process32NextW(snap, &pe));
    CloseHandle(snap);
}
// Writes the LiteMixer.exe stored inside this installer to `path`.
static bool ExtractApp(const std::wstring& path, DWORD* size) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(RES_APP_EXE), RT_RCDATA);
    if (!r) return false;
    HGLOBAL g = LoadResource(nullptr, r);
    const void* data = g ? LockResource(g) : nullptr;
    *size = SizeofResource(nullptr, r);
    if (!data || !*size) return false;
    for (int attempt = 0; attempt < 15; attempt++) {         // the old exe may take a moment to unlock
        HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            BOOL ok = WriteFile(f, data, *size, &written, nullptr);
            CloseHandle(f);
            return ok && written == *size;
        }
        Sleep(200);
    }
    return false;
}
static bool MakeShortcut(const std::wstring& target, const std::wstring& dir, const std::wstring& lnk) {
    IShellLinkW* sl = nullptr; IPersistFile* pf = nullptr; bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl)))) {
        sl->SetPath(target.c_str());
        sl->SetWorkingDirectory(dir.c_str());
        sl->SetDescription(L"Per-app volume mixer by Hane Axal");
        sl->SetIconLocation(target.c_str(), 0);
        if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf)))) { ok = SUCCEEDED(pf->Save(lnk.c_str(), TRUE)); pf->Release(); }
        sl->Release();
    }
    return ok;
}
// Can we create files in `dir`? (Program Files, for example, needs admin rights.)
static bool CanWrite(const std::wstring& dir) {
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    std::wstring t = dir + L"\\.litemixer-write-test";
    HANDLE f = CreateFileW(t.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    CloseHandle(f);
    return true;
}
// Removes our two files from an old install folder, then the folder if it is empty.
static void RemoveOldCopy(const std::wstring& dir) {
    if (dir.empty() || _wcsicmp(Leaf(dir).c_str(), L"LiteMixer")) return;    // only ever a "LiteMixer" folder
    DeleteFileW((dir + L"\\LiteMixer.exe").c_str());
    DeleteFileW((dir + L"\\uninstall.exe").c_str());
    RemoveDirectoryW(dir.c_str());
}

struct Options { std::wstring dir; bool startup = false, desktop = false; };

static bool Install(const Options& o, std::wstring& err) {
    std::wstring dir = o.dir, exe = dir + L"\\LiteMixer.exe", uninst = dir + L"\\uninstall.exe";
    std::wstring old = InstalledDir();
    if (!CanWrite(dir)) {
        err = L"Windows won't let LiteMixer write to\n" + dir + L"\nwithout admin rights. Pick a folder inside your user folder (or another drive), or use the default.";
        return false;
    }
    StopRunning();

    DWORD size = 0;
    if (!ExtractApp(exe, &size)) { err = L"Could not write " + exe + L"."; return false; }
    if (_wcsicmp(SelfPath().c_str(), uninst.c_str()) && !CopyFileW(SelfPath().c_str(), uninst.c_str(), FALSE)) {
        err = L"Could not write " + uninst + L"."; return false;
    }
    if (!MakeShortcut(exe, dir, StartMenuLnk())) { err = L"Could not create the Start Menu shortcut."; return false; }
    if (o.desktop) MakeShortcut(exe, dir, DesktopLnk());
    else DeleteFileW(DesktopLnk().c_str());

    // "Installed apps" entry
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, UNINST_KEY, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
        SetStr(k, L"DisplayName", L"LiteMixer");
        SetStr(k, L"DisplayVersion", VERSION);
        SetStr(k, L"Publisher", MAKER);
        SetStr(k, L"DisplayIcon", exe);
        SetStr(k, L"InstallLocation", dir);
        SetStr(k, L"UninstallString", L"\"" + uninst + L"\" /uninstall");
        SetStr(k, L"QuietUninstallString", L"\"" + uninst + L"\" /uninstall /S");
        SetDword(k, L"NoModify", 1);
        SetDword(k, L"NoRepair", 1);
        SetDword(k, L"EstimatedSize", (size * 2) / 1024 + 1);   // KB: app + uninstaller
        RegCloseKey(k);
    }
    // Start with Windows: follows the switch (it starts in the state it was in before)
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS) {
        if (o.startup) SetStr(k, L"LiteMixer", L"\"" + exe + L"\"");
        else RegDeleteValueW(k, L"LiteMixer");
        RegCloseKey(k);
    }
    // Moved to a new folder? Take the old copy away.
    if (!old.empty() && _wcsicmp(old.c_str(), dir.c_str())) RemoveOldCopy(old);
    return true;
}
static void Launch(const std::wstring& dir) {
    ShellExecuteW(nullptr, L"open", (dir + L"\\LiteMixer.exe").c_str(), nullptr, dir.c_str(), SW_SHOWNORMAL);
}

// Where is the copy we are uninstalling? The registry knows; otherwise the
// folder this uninstall.exe runs from.
static std::wstring UninstallDir() {
    std::wstring d = InstalledDir();
    if (d.empty() && !_wcsicmp(Leaf(SelfPath()).c_str(), L"uninstall.exe")) d = Parent(SelfPath());
    return d;
}
static std::wstring gCleanupDir;           // folder to delete once this exe has exited
static void Uninstall(bool deleteSettings) {
    std::wstring dir = UninstallDir();
    StopRunning();
    if (!dir.empty()) DeleteFileW((dir + L"\\LiteMixer.exe").c_str());
    DeleteFileW(StartMenuLnk().c_str());
    DeleteFileW(DesktopLnk().c_str());
    RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"LiteMixer");
    RegDeleteTreeW(HKEY_CURRENT_USER, UNINST_KEY);
    if (deleteSettings) {          // %APPDATA%\LiteMixer: settings.ini + imported themes
        std::wstring s = SettingsDir() + L'\0';      // double-null for SHFileOperation
        SHFILEOPSTRUCTW op{}; op.wFunc = FO_DELETE; op.pFrom = s.c_str();
        op.fFlags = FOF_NO_UI;
        SHFileOperationW(&op);
    }
    if (!dir.empty() && !_wcsicmp(Leaf(dir).c_str(), L"LiteMixer")) gCleanupDir = dir;
}
// uninstall.exe can't delete itself while running, so just before we exit a
// hidden command prompt waits ~2 seconds, then deletes it and the folder.
// "rmdir" without /s only removes the folder if nothing else is in it.
static void CleanupAfterExit() {
    if (gCleanupDir.empty()) return;
    std::wstring dir = gCleanupDir;
    std::wstring cmd = L"cmd.exe /c ping 127.0.0.1 -n 3 > nul & del /f /q \"" + dir + L"\\uninstall.exe\" & rmdir \"" + dir + L"\"";
    std::wstring tmp = Known(FOLDERID_LocalAppData);
    STARTUPINFOW si{ sizeof si }; PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, tmp.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
}

// =============================================================================
// 3. Look: colours, fonts, drawing helpers (the same maths as the app)
// =============================================================================
static float S = 1;                                    // DPI scale (1 = 96 DPI)
static float Px(float v) { return v * S; }
static bool gDark;
static Color C_BG, C_PANEL, C_ACCENT, C_TEXT, C_MUTED, C_WARN, C_HILITE, C_SEP, C_LINE, C_INSET,
             C_ACTIVE, C_SH, C_SH2, C_ACCENT_HI, C_TEXT2, C_KNOB_T, C_KNOB_B;
static const Color C_WHITE(255, 255, 255, 255);

static Color RGBc(DWORD v) { return Color(255, (BYTE)((v >> 16) & 255), (BYTE)((v >> 8) & 255), (BYTE)(v & 255)); }
static Color Mix(Color a, Color b, float t) {
    auto m = [t](BYTE x, BYTE y) { return (BYTE)lroundf(x + (y - x) * t); };
    return Color(255, m(a.GetR(), b.GetR()), m(a.GetG(), b.GetG()), m(a.GetB(), b.GetB()));
}
static Color A(Color c, int a) { return Color((BYTE)a, c.GetR(), c.GetG(), c.GetB()); }

// The app's "Light" and "Dark" presets (palette.cpp), chosen by Windows' app mode.
static void MakePalette() {
    DWORD v = 1, sz = sizeof v;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &sz);
    gDark = v == 0;
    static const DWORD L_[8] = { 0xE7ECF4, 0xE0E6F0, 0xD92B13, 0xF28B3C, 0x2C3850, 0x56627A, 0x178A46, 0xA85200 };
    static const DWORD D_[8] = { 0x272B34, 0x1F2229, 0xFF5A3D, 0xF28B3C, 0xE8ECF4, 0x9AA3B5, 0x2FBF71, 0xF0A04B };
    const DWORD* c = gDark ? D_ : L_;
    C_BG = RGBc(c[0]); C_PANEL = RGBc(c[1]); C_ACCENT = RGBc(c[2]); C_TEXT = RGBc(c[4]); C_MUTED = RGBc(c[5]); C_WARN = RGBc(c[7]);
    bool light = !gDark;
    Color black(255, 0, 0, 0), sh = light ? C_TEXT : black;
    C_HILITE = light ? C_WHITE : Mix(C_BG, C_WHITE, 0.09f);
    C_SEP = light ? Mix(C_BG, sh, 0.12f) : Mix(C_BG, C_WHITE, 0.08f);
    C_LINE = light ? Mix(C_PANEL, sh, 0.08f) : Mix(C_PANEL, C_WHITE, 0.07f);
    C_INSET = Mix(C_BG, sh, light ? 0.055f : 0.16f);
    C_ACTIVE = Mix(C_BG, sh, light ? 0.05f : 0.12f);
    C_SH = Mix(C_BG, sh, light ? 0.17f : 0.42f);
    C_SH2 = Mix(C_BG, sh, light ? 0.22f : 0.5f);
    C_KNOB_T = light ? Mix(C_BG, C_WHITE, 0.6f) : Mix(C_BG, C_WHITE, 0.2f);
    C_KNOB_B = light ? Mix(C_BG, sh, 0.08f) : Mix(C_BG, C_WHITE, 0.05f);
    C_ACCENT_HI = Mix(C_ACCENT, C_WHITE, 0.2f);
    C_TEXT2 = Mix(C_TEXT, C_MUTED, 0.35f);
}

// Fonts: Inter + Space Mono like the app, else Segoe UI + Cascadia Mono / Consolas.
static FontFamily *gSans, *gMono;
static Font *fHero, *fBody, *fSub, *fBtn, *fLabel, *fTitle, *fSmall, *fSmallB, *fBig;
static FontFamily* Pick(std::initializer_list<const wchar_t*> names) {
    for (auto n : names) { FontFamily* f = new FontFamily(n); if (f->IsAvailable()) return f; delete f; }
    return FontFamily::GenericSansSerif()->Clone();
}
static void MakeFonts() {
    if (!gSans) { gSans = Pick({ L"Inter", L"Segoe UI Variable Text", L"Segoe UI" }); gMono = Pick({ L"Space Mono", L"Cascadia Mono", L"Consolas" }); }
    for (Font* f : { fHero, fBody, fSub, fBtn, fLabel, fTitle, fSmall, fSmallB, fBig }) delete f;
    fHero = new Font(gSans, Px(26), FontStyleBold, UnitPixel);
    fBig = new Font(gSans, Px(21), FontStyleBold, UnitPixel);
    fBody = new Font(gSans, Px(15), FontStyleRegular, UnitPixel);
    fSub = new Font(gSans, Px(13), FontStyleRegular, UnitPixel);
    fBtn = new Font(gSans, Px(14), FontStyleBold, UnitPixel);
    fLabel = new Font(gMono, Px(12), FontStyleBold, UnitPixel);
    fTitle = new Font(gMono, Px(12), FontStyleBold, UnitPixel);
    fSmall = new Font(gSans, Px(12), FontStyleRegular, UnitPixel);
    fSmallB = new Font(gSans, Px(12), FontStyleBold, UnitPixel);
}
static Graphics* gMG;           // for measuring text
static float FH(Font* f) { return f->GetHeight(gMG); }

static void RoundPath(GraphicsPath& p, RectF r, float rad) {
    float d = std::min({ rad * 2, r.Width, r.Height });
    p.Reset();
    if (d < 1) { p.AddRectangle(r); return; }
    p.AddArc(r.X, r.Y, d, d, 180, 90); p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90); p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    p.CloseFigure();
}
static void FillRound(Graphics& g, RectF r, float rad, const Brush& b) { GraphicsPath p; RoundPath(p, r, rad); g.FillPath(&b, &p); }
static void FillRound(Graphics& g, RectF r, float rad, Color c) { SolidBrush b(c); FillRound(g, r, rad, b); }
// Fake blurred shadow: 7 see-through rounded rectangles (like CSS box-shadow).
static void SoftShadow(Graphics& g, RectF r, float rad, float off, float blur, Color c, float strength = 1) {
    for (int i = 0; i < 7; i++) {
        float t = i / 6.f, grow = blur * 0.5f - blur * 0.9f * t;
        RectF q(r.X + off - grow, r.Y + off - grow, r.Width + 2 * grow, r.Height + 2 * grow);
        if (q.Width < 1 || q.Height < 1) continue;
        FillRound(g, q, std::max(1.f, rad + grow), Color((BYTE)std::min(255.f, c.GetA() * 0.17f * strength), c.GetR(), c.GetG(), c.GetB()));
    }
}
static void Raised(Graphics& g, RectF r, float rad, float off, float blur, Color fill) {
    SoftShadow(g, r, rad, -off, blur, C_HILITE);
    SoftShadow(g, r, rad, off, blur, C_SH);
    FillRound(g, r, rad, fill);
}
static void Inset(Graphics& g, RectF r, float rad, Color fill, float d) {
    GraphicsPath p; RoundPath(p, r, rad);
    SolidBrush b(fill); g.FillPath(&b, &p);
    Region old; g.GetClip(&old);
    g.SetClip(&p, CombineModeIntersect);
    for (int i = 0; i < 3; i++) {
        float o = d * (0.5f + 0.5f * i), w = d * (1.0f + 0.8f * i);
        BYTE a = (BYTE)(150 - 45 * i);
        { GraphicsPath q; RoundPath(q, RectF(r.X + o, r.Y + o, r.Width, r.Height), rad); Pen pn(A(C_SH2, a), w); g.DrawPath(&pn, &q); }
        { GraphicsPath q; RoundPath(q, RectF(r.X - o, r.Y - o, r.Width, r.Height), rad); Pen pn(A(C_HILITE, std::min(255, a + 60)), w); g.DrawPath(&pn, &q); }
    }
    g.SetClip(&old, CombineModeReplace);
}
// One line of text; maxW > 0 cuts it with "…". align: 0 left, 1 right (x = right edge), 2 centre.
static void Text(Graphics& g, const std::wstring& s, Font* f, Color c, float x, float y, float maxW = 0, int align = 0) {
    SolidBrush b(c);
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
    sf.SetTrimming(StringTrimmingEllipsisPath);
    float w = maxW > 0 ? maxW : 10000.f;
    RectF r(x, y, w, FH(f) + 2);
    if (align == 1) { r.X = x - w; sf.SetAlignment(StringAlignmentFar); }
    if (align == 2) { r.X = x - w / 2; sf.SetAlignment(StringAlignmentCenter); }
    g.DrawString(s.c_str(), -1, f, r, &sf, &b);
}
// Wrapped paragraph; returns its height.
static float Para(Graphics* g, const std::wstring& s, Font* f, Color c, float x, float y, float w, bool center = false) {
    StringFormat sf; if (center) sf.SetAlignment(StringAlignmentCenter);
    RectF bb; gMG->MeasureString(s.c_str(), -1, f, RectF(0, 0, w, 2000), &sf, &bb);
    if (g) { SolidBrush b(c); g->DrawString(s.c_str(), -1, f, RectF(x, y, w, bb.Height + 4), &sf, &b); }
    return bb.Height;
}
static float Measure(const std::wstring& s, Font* f) {
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces);
    RectF bb; gMG->MeasureString(s.c_str(), -1, f, PointF(0, 0), &sf, &bb);
    return bb.Width;
}
// Letter-spaced label ("INSTALL TO"), like the app's section labels. Returns end x.
static float Spaced(Graphics& g, const std::wstring& s, Font* f, Color c, float x, float y, float sp) {
    SolidBrush b(c);
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces);
    for (wchar_t ch : s) {
        wchar_t t[2] = { ch, 0 };
        g.DrawString(t, 1, f, PointF(x, y), &sf, &b);
        RectF bb; gMG->MeasureString(t, 1, f, PointF(0, 0), &sf, &bb);
        x += bb.Width + sp;
    }
    return x;
}
// The LiteMixer icon: accent rounded square with three white sliders (same as the app's tray icon).
static void AppIcon(Graphics& g, float x, float y, float sz, bool shadow) {
    float k = sz / 16.f;
    RectF r(x + 0.5f * k, y + 0.5f * k, 15 * k, 15 * k);
    if (shadow) { SoftShadow(g, r, 4 * k, Px(4), Px(14), C_ACCENT, 0.55f); SoftShadow(g, r, 4 * k, -Px(3), Px(10), C_HILITE); }
    LinearGradientBrush lb(PointF(0, y - 1), PointF(0, y + sz + 1), C_ACCENT_HI, C_ACCENT);
    FillRound(g, r, 4 * k, lb);
    Pen p(C_WHITE, std::max(1.f, 1.3f * k)); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound);
    SolidBrush w(C_WHITE);
    float xs[3] = { 4.6f, 8.f, 11.4f }, ks[3] = { 10.f, 6.f, 8.6f };
    for (int i = 0; i < 3; i++) {
        g.DrawLine(&p, x + xs[i] * k, y + 3.5f * k, x + xs[i] * k, y + 12.5f * k);
        g.FillEllipse(&w, x + (xs[i] - 1.8f) * k, y + (ks[i] - 1.8f) * k, 3.6f * k, 3.6f * k);
    }
}

// =============================================================================
// 4. Pages
// =============================================================================
enum Page { P_INSTALL, P_PROGRESS, P_DONE, P_ERROR, P_UNINSTALL, P_REMOVING, P_REMOVED };
enum Hit { X_NONE, X_CLOSE, X_MIN, X_BROWSE, X_DEFAULT, X_STARTUP, X_DESKTOP, X_CANCEL, X_INSTALL,
           X_FINISH, X_OPENNOW, X_BACK, X_UNINSTALL, X_DELSET };
static const float WIN_W = 460, WIN_H = 640;

static HWND gWnd;
static Page gPage = P_INSTALL;
static Options gOpt;
static bool gOpenNow = true, gDelSettings = false, gUpgrade = false;
static std::wstring gErr;
static float gProg = 0;                    // progress bar 0..1 (animated)
static bool gWorkDone = false;
static DWORD gWorkStart;
static int gHover = X_NONE, gDown = X_NONE;
struct HitRect { RectF r; int id; };
static std::vector<HitRect> gHits;
static void AddHit(RectF r, int id) { gHits.push_back({ r, id }); }

// ---- widgets ------------------------------------------------------------------
static void Section(Graphics& g, const wchar_t* label, float x, float y) { Spaced(g, label, fLabel, C_MUTED, x + Px(4), y, Px(1.3f)); }
static void Card(Graphics& g, RectF r) { Raised(g, r, Px(16), Px(6), Px(14), C_BG); }
static void Sep(Graphics& g, float x, float y, float w) { Pen p(C_SEP, 1); g.DrawLine(&p, x, y + 0.5f, x + w, y + 0.5f); }
// On/off switch (58 x 32), exactly like the app's.
static void Switch(Graphics& g, float x, float y, bool on) {
    RectF r(x, y, Px(58), Px(32));
    Inset(g, r, Px(10), C_INSET, Px(2));
    RectF k(x + Px(on ? 30.f : 4.f), y + Px(4), Px(24), Px(24));
    if (on) {
        SoftShadow(g, k, Px(7), 0, Px(8), C_ACCENT, 0.45f);
        LinearGradientBrush b(PointF(0, k.Y - 1), PointF(0, k.Y + k.Height + 1), C_ACCENT_HI, C_ACCENT);
        FillRound(g, k, Px(7), b);
    } else {
        SoftShadow(g, k, Px(7), Px(2), Px(5), C_SH2, 1.5f);
        LinearGradientBrush b(PointF(0, k.Y - 1), PointF(0, k.Y + k.Height + 1), C_KNOB_T, C_KNOB_B);
        FillRound(g, k, Px(7), b);
    }
}
// A card row: title + grey line on the left, switch on the right. The whole row is clickable.
static void ToggleRow(Graphics& g, float x, float y, float w, const wchar_t* title, const wchar_t* sub, bool on, int id) {
    float h = Px(62);
    RectF row(x + Px(6), y + Px(4), w - Px(12), h - Px(8));
    AddHit(row, id);
    if (gHover == id) FillRound(g, row, Px(12), C_ACTIVE);
    Text(g, title, fBody, C_TEXT, x + Px(18), y + Px(12), w - Px(110));
    Text(g, sub, fSub, C_MUTED, x + Px(18), y + Px(33), w - Px(110));
    Switch(g, x + w - Px(18) - Px(58), y + h / 2 - Px(16), on);
}
// Plain raised button ("Cancel", "Browse…"). Returns its width.
static float Ghost(Graphics& g, const wchar_t* label, float x, float y, int id, bool alignRight = false) {
    float bh = Px(40), bw = Measure(label, fBtn) + Px(36);
    if (alignRight) x -= bw;
    RectF r(x, y, bw, bh); AddHit(r, id);
    if (gDown == id && gHover == id) Inset(g, r, Px(12), C_ACTIVE, Px(2));
    else Raised(g, r, Px(12), Px(4), Px(10), gHover == id ? C_ACTIVE : C_BG);
    Text(g, label, fBtn, C_TEXT, x + bw / 2, y + bh / 2 - FH(fBtn) / 2, bw, 2);
    return bw;
}
// The main action ("Install", "Finish"): an accent button with a soft coloured glow.
static float Primary(Graphics& g, const wchar_t* label, float right, float y, int id) {
    float bh = Px(40), bw = std::max(Px(120), Measure(label, fBtn) + Px(48)), x = right - bw;
    RectF r(x, y, bw, bh); AddHit(r, id);
    bool hot = gHover == id, down = hot && gDown == id;
    if (!down) SoftShadow(g, r, Px(12), Px(4), Px(14), C_ACCENT, hot ? 0.75f : 0.5f);
    Color top = down ? C_ACCENT : hot ? Mix(C_ACCENT_HI, C_WHITE, 0.08f) : C_ACCENT_HI, bot = down ? Mix(C_ACCENT, Color(255, 0, 0, 0), 0.12f) : C_ACCENT;
    LinearGradientBrush b(PointF(0, r.Y - 1), PointF(0, r.Y + r.Height + 1), top, bot);
    FillRound(g, r, Px(12), b);
    Text(g, label, fBtn, C_WHITE, x + bw / 2, y + bh / 2 - FH(fBtn) / 2 + (down ? Px(1) : 0), bw, 2);
    return bw;
}
// Folder icon for the path field.
static void FolderIcon(Graphics& g, float x, float y, float s, Color c) {
    Pen p(c, Px(1.6f)); p.SetLineJoin(LineJoinRound);
    GraphicsPath f;
    f.AddLine(x, y + s * 0.2f, x + s * 0.38f, y + s * 0.2f);
    f.AddLine(x + s * 0.38f, y + s * 0.2f, x + s * 0.5f, y + s * 0.33f);
    f.AddLine(x + s * 0.5f, y + s * 0.33f, x + s, y + s * 0.33f);
    f.AddLine(x + s, y + s * 0.33f, x + s, y + s * 0.88f);
    f.AddLine(x + s, y + s * 0.88f, x, y + s * 0.88f);
    f.CloseFigure();
    g.DrawPath(&p, &f);
}
// Big round badge on the last page: a raised disc with an accent tick (or a warning sign).
static void Badge(Graphics& g, float cx, float cy, bool ok) {
    float R = Px(46);
    RectF r(cx - R, cy - R, 2 * R, 2 * R);
    Raised(g, r, R, Px(7), Px(18), C_BG);
    float r2 = Px(32);
    RectF in(cx - r2, cy - r2, 2 * r2, 2 * r2);
    Color c = ok ? C_ACCENT : C_WARN;
    SoftShadow(g, in, r2, 0, Px(16), c, 0.5f);
    LinearGradientBrush b(PointF(0, in.Y - 1), PointF(0, in.Y + in.Height + 1), Mix(c, C_WHITE, 0.2f), c);
    g.FillEllipse(&b, in);
    Pen p(C_WHITE, Px(4.5f)); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound); p.SetLineJoin(LineJoinRound);
    if (ok) { PointF t[3] = { {cx - Px(13), cy + Px(1)}, {cx - Px(4), cy + Px(10)}, {cx + Px(14), cy - Px(9)} }; g.DrawLines(&p, t, 3); }
    else { g.DrawLine(&p, cx, cy - Px(13), cx, cy + Px(3)); SolidBrush w(C_WHITE); g.FillEllipse(&w, cx - Px(3), cy + Px(9), Px(6), Px(6)); }
}

// ---- frame: title bar, header and footer shared by every page -----------------
static void TitleBar(Graphics& g, float W, const wchar_t* title) {
    float th = Px(46);
    SolidBrush pb(C_PANEL); g.FillRectangle(&pb, 0.f, 0.f, W, th);
    Pen lp(C_LINE, 1); g.DrawLine(&lp, 0.f, th - 0.5f, W, th - 0.5f);
    AppIcon(g, Px(16), th / 2 - Px(9), Px(18), false);
    Spaced(g, title, fTitle, C_MUTED, Px(44), th / 2 - FH(fTitle) / 2, Px(2));
    // minimise and close
    float bw = Px(44);
    RectF rc(W - bw, 0, bw, th - 1), rm(W - 2 * bw, 0, bw, th - 1);
    AddHit(rc, X_CLOSE); AddHit(rm, X_MIN);
    if (gHover == X_CLOSE) { SolidBrush b(Color(255, 0xE8, 0x11, 0x23)); g.FillRectangle(&b, rc); }
    if (gHover == X_MIN) { SolidBrush b(gDark ? Mix(C_PANEL, C_WHITE, 0.06f) : Mix(C_PANEL, C_TEXT, 0.06f)); g.FillRectangle(&b, rm); }
    Pen x(gHover == X_CLOSE ? C_WHITE : C_TEXT2, Px(1.4f)); x.SetStartCap(LineCapRound); x.SetEndCap(LineCapRound);
    float cx = rc.X + bw / 2, cy = th / 2, s = Px(5.5f);
    g.DrawLine(&x, cx - s, cy - s, cx + s, cy + s); g.DrawLine(&x, cx - s, cy + s, cx + s, cy - s);
    Pen m(C_TEXT2, Px(1.4f)); m.SetStartCap(LineCapRound); m.SetEndCap(LineCapRound);
    g.DrawLine(&m, rm.X + bw / 2 - s, cy, rm.X + bw / 2 + s, cy);
}
// App icon + big name + version line
static float Header(Graphics& g, float x, float y, const wchar_t* name, const std::wstring& line) {
    AppIcon(g, x + Px(4), y, Px(60), true);
    Text(g, name, fHero, C_TEXT, x + Px(84), y + Px(2));
    Text(g, line, fSub, C_MUTED, x + Px(85), y + Px(38));
    return y + Px(60);
}
// "Made by Hane Axal" at the bottom of every page
static void Footer(Graphics& g, float W, float H) {
    std::wstring a = L"Made by ", b = MAKER;
    float wa = Measure(a, fSmall), wb = Measure(b, fSmallB), x = W / 2 - (wa + wb) / 2, y = H - Px(30);
    Text(g, a, fSmall, C_MUTED, x, y);
    Text(g, b, fSmallB, C_TEXT2, x + wa, y);
}

// ---- the pages ----------------------------------------------------------------
static void DrawInstall(Graphics& g, float W, float H) {
    float x = Px(24), w = W - Px(48), y = Px(46) + Px(26);
    y = Header(g, x, y, L"LiteMixer", std::wstring(L"Version ") + VERSION + (gUpgrade ? L"  ·  update" : L""));
    y += Px(16);
    y += Para(&g, L"A tiny volume mixer with its own slider for every app. It waits in the tray and pops up with a keyboard shortcut.",
              fSub, C_TEXT2, x + Px(4), y, w - Px(8));
    y += Px(22);

    Section(g, L"INSTALL TO", x, y); y += Px(24);
    RectF card(x, y, w, Px(102)); Card(g, card);
    {
        float bwid = Measure(L"Browse…", fBtn) + Px(36);
        RectF field(x + Px(16), y + Px(16), w - Px(32) - bwid - Px(10), Px(40));
        Inset(g, field, Px(12), C_INSET, Px(1.5f));
        FolderIcon(g, field.X + Px(12), field.Y + Px(12), Px(16), C_ACCENT);
        Text(g, gOpt.dir, fSub, C_TEXT, field.X + Px(38), field.Y + field.Height / 2 - FH(fSub) / 2, field.Width - Px(48));
        AddHit(field, X_BROWSE);
        Ghost(g, L"Browse…", x + w - Px(16), y + Px(16), X_BROWSE, true);
        float ny = y + Px(72);
        bool isDefault = !_wcsicmp(gOpt.dir.c_str(), DefaultDir().c_str());
        Text(g, L"For your account only. No admin rights needed.", fSmall, C_MUTED, x + Px(20), ny, w - Px(140));
        if (!isDefault) {
            float lw = Measure(L"Use default", fSmallB);
            RectF lr(x + w - Px(20) - lw - Px(6), ny - Px(4), lw + Px(12), FH(fSmallB) + Px(8));
            AddHit(lr, X_DEFAULT);
            Text(g, L"Use default", fSmallB, gHover == X_DEFAULT ? C_ACCENT_HI : C_ACCENT, x + w - Px(20), ny, 0, 1);
        }
    }
    y += card.Height + Px(24);

    Section(g, L"OPTIONS", x, y); y += Px(24);
    RectF c2(x, y, w, Px(124)); Card(g, c2);
    ToggleRow(g, x, y, w, L"Start with Windows", L"Wait quietly in the tray", gOpt.startup, X_STARTUP);
    Sep(g, x + Px(16), y + Px(62), w - Px(32));
    ToggleRow(g, x, y + Px(62), w, L"Desktop shortcut", L"A LiteMixer icon on your desktop", gOpt.desktop, X_DESKTOP);
    y += c2.Height + Px(28);

    float by = H - Px(46) - Px(40);
    Primary(g, gUpgrade ? L"Update" : L"Install", x + w, by, X_INSTALL);
    Ghost(g, L"Cancel", x, by, X_CANCEL);
    Footer(g, W, H);
}
static void DrawProgress(Graphics& g, float W, float H, bool removing) {
    float x = Px(24), w = W - Px(48), y = Px(46) + Px(26);
    y = Header(g, x, y, L"LiteMixer", std::wstring(L"Version ") + VERSION);
    float cy = H * 0.47f;
    Text(g, removing ? L"Removing LiteMixer…" : L"Installing LiteMixer…", fBig, C_TEXT, W / 2, cy - Px(64), w, 2);
    const wchar_t* step = gProg < 0.3f ? L"Closing LiteMixer if it's running" : gProg < 0.65f ? (removing ? L"Removing files" : L"Copying files")
                        : gProg < 0.9f ? L"Shortcuts and Start Menu" : L"Almost done";
    Text(g, step, fSub, C_MUTED, W / 2, cy - Px(28), w, 2);
    RectF track(x + Px(20), cy + Px(8), w - Px(40), Px(10));
    Inset(g, track, Px(5), C_INSET, Px(1));
    if (gProg > 0.01f) {
        RectF f(track.X, track.Y, std::max(track.Height, track.Width * gProg), track.Height);
        SoftShadow(g, f, Px(5), 0, Px(8), C_ACCENT, 0.4f);
        LinearGradientBrush b(PointF(f.X, 0), PointF(f.X + f.Width + 1, 0), C_ACCENT_HI, C_ACCENT);
        FillRound(g, f, Px(5), b);
    }
    Text(g, std::to_wstring((int)lroundf(gProg * 100)) + L"%", fLabel, C_TEXT2, W / 2, cy + Px(34), w, 2);
    Footer(g, W, H);
}
static void DrawDone(Graphics& g, float W, float H) {
    float x = Px(24), w = W - Px(48);
    float cy = Px(46) + Px(100);
    Badge(g, W / 2, cy, true);
    float y = cy + Px(70);
    Text(g, gUpgrade ? L"LiteMixer is up to date" : L"LiteMixer is installed", fBig, C_TEXT, W / 2, y, w, 2);
    y += Px(40);
    y += Para(&g, L"Open it any time with Ctrl + Alt + M, or click its icon in the tray next to the clock (it may be hidden under the ^ arrow).",
              fSub, C_TEXT2, x + Px(12), y, w - Px(24), true);
    y += Px(10);
    y += Para(&g, L"Change the shortcut, layout, colours and themes with the gear icon.", fSub, C_MUTED, x + Px(12), y, w - Px(24), true);
    y += Px(22);
    RectF c(x, y, w, Px(62)); Card(g, c);
    ToggleRow(g, x, y, w, L"Open LiteMixer now", gOpt.dir.c_str(), gOpenNow, X_OPENNOW);
    Primary(g, L"Finish", x + w, H - Px(46) - Px(40), X_FINISH);
    Footer(g, W, H);
}
static void DrawError(Graphics& g, float W, float H) {
    float x = Px(24), w = W - Px(48);
    float cy = Px(46) + Px(100);
    Badge(g, W / 2, cy, false);
    float y = cy + Px(70);
    Text(g, L"That didn't work", fBig, C_TEXT, W / 2, y, w, 2);
    y += Px(40);
    Para(&g, gErr, fSub, C_TEXT2, x + Px(12), y, w - Px(24), true);
    float by = H - Px(46) - Px(40);
    Primary(g, L"Back", x + w, by, X_BACK);
    Ghost(g, L"Close", x, by, X_CANCEL);
    Footer(g, W, H);
}
static void DrawUninstall(Graphics& g, float W, float H) {
    float x = Px(24), w = W - Px(48), y = Px(46) + Px(26);
    y = Header(g, x, y, L"Uninstall", std::wstring(L"LiteMixer ") + VERSION);
    y += Px(16);
    y += Para(&g, L"This removes LiteMixer, its shortcuts and its entry in Installed apps from this PC.", fSub, C_TEXT2, x + Px(4), y, w - Px(8));
    y += Px(22);
    std::wstring dir = UninstallDir();
    if (!dir.empty()) {
        Section(g, L"INSTALLED IN", x, y); y += Px(24);
        RectF field(x, y, w, Px(44));
        Inset(g, field, Px(12), C_INSET, Px(1.5f));
        FolderIcon(g, field.X + Px(14), field.Y + Px(14), Px(16), C_ACCENT);
        Text(g, dir, fSub, C_TEXT, field.X + Px(40), field.Y + field.Height / 2 - FH(fSub) / 2, field.Width - Px(52));
        y += field.Height + Px(24);
    }
    Section(g, L"YOUR SETTINGS", x, y); y += Px(24);
    RectF c(x, y, w, Px(62)); Card(g, c);
    ToggleRow(g, x, y, w, L"Also delete my settings", L"Shortcut, colours, themes, MIDI mappings", gDelSettings, X_DELSET);
    float by = H - Px(46) - Px(40);
    Primary(g, L"Uninstall", x + w, by, X_UNINSTALL);
    Ghost(g, L"Cancel", x, by, X_CANCEL);
    Footer(g, W, H);
}
static void DrawRemoved(Graphics& g, float W, float H) {
    float x = Px(24), w = W - Px(48);
    float cy = Px(46) + Px(120);
    Badge(g, W / 2, cy, true);
    float y = cy + Px(70);
    Text(g, L"LiteMixer was removed", fBig, C_TEXT, W / 2, y, w, 2);
    y += Px(40);
    Para(&g, gDelSettings ? L"Your settings were deleted too. Thanks for trying it!"
                          : L"Your settings were kept, in case you install it again. Thanks for trying it!",
         fSub, C_TEXT2, x + Px(12), y, w - Px(24), true);
    Primary(g, L"Close", x + w, H - Px(46) - Px(40), X_FINISH);
    Footer(g, W, H);
}
static void Paint(Graphics& g, float W, float H) {
    gHits.clear();
    g.Clear(C_BG);
    bool un = gPage >= P_UNINSTALL;
    TitleBar(g, W, un ? L"LITEMIXER — UNINSTALL" : L"LITEMIXER — SETUP");
    switch (gPage) {
    case P_INSTALL: DrawInstall(g, W, H); break;
    case P_PROGRESS: DrawProgress(g, W, H, false); break;
    case P_REMOVING: DrawProgress(g, W, H, true); break;
    case P_DONE: DrawDone(g, W, H); break;
    case P_ERROR: DrawError(g, W, H); break;
    case P_UNINSTALL: DrawUninstall(g, W, H); break;
    case P_REMOVED: DrawRemoved(g, W, H); break;
    }
}

// =============================================================================
// 5. Window
// =============================================================================
static const UINT WM_WORKDONE = WM_APP + 1;
static const UINT_PTR TIMER_PROG = 1;
static bool gWorkOk;

static DWORD WINAPI Worker(void*) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (gPage == P_REMOVING) { Uninstall(gDelSettings); gWorkOk = true; }
    else gWorkOk = Install(gOpt, gErr);
    CoUninitialize();
    PostMessageW(gWnd, WM_WORKDONE, 0, 0);
    return 0;
}
static void StartWork(Page p) {
    gPage = p; gProg = 0; gWorkDone = false; gWorkStart = GetTickCount();
    SetTimer(gWnd, TIMER_PROG, 16, nullptr);
    if (HANDLE h = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr)) CloseHandle(h);
    InvalidateRect(gWnd, nullptr, FALSE);
}
static void PickFolder() {
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return;
    DWORD f = 0; d->GetOptions(&f); d->SetOptions(f | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    d->SetTitle(L"Choose where to install LiteMixer");
    d->SetOkButtonLabel(L"Install here");
    // start in the parent of the current choice
    IShellItem* start = nullptr;
    std::wstring par = Parent(gOpt.dir);
    if (Exists(par) && SUCCEEDED(SHCreateItemFromParsingName(par.c_str(), nullptr, IID_PPV_ARGS(&start)))) { d->SetFolder(start); start->Release(); }
    if (SUCCEEDED(d->Show(gWnd))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(d->GetResult(&it))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) { gOpt.dir = Normalize(p); CoTaskMemFree(p); }
            it->Release();
        }
    }
    d->Release();
    InvalidateRect(gWnd, nullptr, FALSE);
}
static void Finish() {
    if (gPage == P_DONE && gOpenNow) Launch(gOpt.dir);
    DestroyWindow(gWnd);
}
static void Click(int id) {
    switch (id) {
    case X_CLOSE: case X_CANCEL: DestroyWindow(gWnd); break;
    case X_MIN: ShowWindow(gWnd, SW_MINIMIZE); break;
    case X_BROWSE: PickFolder(); break;
    case X_DEFAULT: gOpt.dir = DefaultDir(); break;
    case X_STARTUP: gOpt.startup = !gOpt.startup; break;
    case X_DESKTOP: gOpt.desktop = !gOpt.desktop; break;
    case X_OPENNOW: gOpenNow = !gOpenNow; break;
    case X_DELSET: gDelSettings = !gDelSettings; break;
    case X_INSTALL: StartWork(P_PROGRESS); break;
    case X_UNINSTALL: StartWork(P_REMOVING); break;
    case X_BACK: gPage = P_INSTALL; break;
    case X_FINISH: Finish(); return;
    }
    if (IsWindow(gWnd)) InvalidateRect(gWnd, nullptr, FALSE);
}
static int HitAt(float x, float y) {
    for (auto it = gHits.rbegin(); it != gHits.rend(); ++it) if (it->r.Contains(x, y)) return it->id;
    return X_NONE;
}
static void SetScaleFor(HWND w) { S = GetDpiForWindow(w) / 96.f; MakeFonts(); }

static LRESULT CALLBACK WndProc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_NCCALCSIZE: if (wp) return 0; break;        // our own title bar fills the whole window
    case WM_NCHITTEST: {
        POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; ScreenToClient(w, &p);
        if (p.y < Px(46) && HitAt((float)p.x, (float)p.y) == X_NONE) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(w, &ps);
        RECT rc; GetClientRect(w, &rc);
        int W = rc.right, H = rc.bottom;
        HDC mem = CreateCompatibleDC(dc);
        BITMAPINFO bi{}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB };
        void* bits; HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        HGDIOBJ old = SelectObject(mem, bmp);
        {
            Graphics g(mem);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(PixelOffsetModeHalf);
            g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
            Paint(g, (float)W, (float)H);
        }
        BitBlt(dc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT t{ sizeof t, TME_LEAVE, w }; TrackMouseEvent(&t);
        int h = HitAt((float)GET_X_LPARAM(lp), (float)GET_Y_LPARAM(lp));
        if (h != gHover) { gHover = h; InvalidateRect(w, nullptr, FALSE); }
        SetCursor(LoadCursorW(nullptr, h != X_NONE && h != X_CLOSE && h != X_MIN ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_SETCURSOR: if (LOWORD(lp) == HTCLIENT) return TRUE; break;
    case WM_MOUSELEAVE: gHover = X_NONE; gDown = X_NONE; InvalidateRect(w, nullptr, FALSE); return 0;
    case WM_LBUTTONDOWN: gDown = HitAt((float)GET_X_LPARAM(lp), (float)GET_Y_LPARAM(lp)); SetCapture(w); InvalidateRect(w, nullptr, FALSE); return 0;
    case WM_LBUTTONUP: {
        ReleaseCapture();
        int h = HitAt((float)GET_X_LPARAM(lp), (float)GET_Y_LPARAM(lp)), d = gDown;
        gDown = X_NONE;
        if (h == d && h != X_NONE) Click(h);
        else InvalidateRect(w, nullptr, FALSE);
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE && gPage != P_PROGRESS && gPage != P_REMOVING) DestroyWindow(w);
        if (wp == VK_RETURN) {
            int id = gPage == P_INSTALL ? X_INSTALL : gPage == P_UNINSTALL ? X_UNINSTALL : gPage == P_ERROR ? X_BACK
                   : (gPage == P_DONE || gPage == P_REMOVED) ? X_FINISH : X_NONE;
            if (id) Click(id);
        }
        return 0;
    case WM_TIMER: {
        // The real work takes a moment; the bar fills over at least ~1.2 s so it reads well.
        float t = (GetTickCount() - gWorkStart) / 1200.f;
        float target = gWorkDone ? std::min(1.f, t) : std::min(0.9f, t);
        gProg += (target - gProg) * 0.25f;
        if (gWorkDone && gProg > 0.995f) {
            KillTimer(w, TIMER_PROG); gProg = 1;
            gPage = gPage == P_REMOVING ? P_REMOVED : gWorkOk ? P_DONE : P_ERROR;
        }
        InvalidateRect(w, nullptr, FALSE);
        return 0;
    }
    case WM_WORKDONE:
        gWorkDone = true;
        if (!gWorkOk) { KillTimer(w, TIMER_PROG); gPage = P_ERROR; InvalidateRect(w, nullptr, FALSE); }
        return 0;
    case WM_CLOSE: if (gPage == P_PROGRESS || gPage == P_REMOVING) return 0; break;
    case WM_DPICHANGED: {
        SetScaleFor(w);
        RECT* r = (RECT*)lp;
        SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

static int RunWindow(Page first) {
    gPage = first;
    WNDCLASSEXW wc{ sizeof wc };
    wc.lpfnWndProc = WndProc; wc.hInstance = gInst; wc.lpszClassName = L"LiteMixerSetup";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(gInst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(gInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, 0);
    RegisterClassExW(&wc);

    // Centre on the monitor under the mouse, sized for its DPI.
    POINT pt; GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{ sizeof mi }; GetMonitorInfoW(mon, &mi);
    UINT dx = 96, dy = 96;
    {
        typedef HRESULT(WINAPI * Fn)(HMONITOR, int, UINT*, UINT*);
        if (HMODULE sh = LoadLibraryW(L"shcore.dll")) {
            if (Fn f = (Fn)GetProcAddress(sh, "GetDpiForMonitor")) f(mon, 0, &dx, &dy);
        }
    }
    S = dx / 96.f;
    int W = (int)lroundf(WIN_W * S), H = (int)lroundf(WIN_H * S);
    RECT wa = mi.rcWork;
    int X = wa.left + (wa.right - wa.left - W) / 2, Y = wa.top + (wa.bottom - wa.top - H) / 2;
    const wchar_t* title = first == P_UNINSTALL ? L"Uninstall LiteMixer" : L"LiteMixer Setup";
    gWnd = CreateWindowExW(0, wc.lpszClassName, title, WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                           X, Y, W, H, nullptr, nullptr, gInst, nullptr);
    if (!gWnd) return 3;
    SetScaleFor(gWnd);
    // Windows 11: rounded corners, a border in the app's line colour, dark frame in dark mode
    int corner = 2; DwmSetWindowAttribute(gWnd, 33, &corner, sizeof corner);
    COLORREF border = RGB(C_LINE.GetR(), C_LINE.GetG(), C_LINE.GetB());
    DwmSetWindowAttribute(gWnd, 34, &border, sizeof border);
    BOOL dark = gDark; DwmSetWindowAttribute(gWnd, 20, &dark, sizeof dark);
    MARGINS mg{ 0, 0, 1, 0 }; DwmExtendFrameIntoClientArea(gWnd, &mg);     // keeps the drop shadow
    SetWindowPos(gWnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(gWnd, SW_SHOWNORMAL);
    SetForegroundWindow(gWnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return gPage == P_DONE || gPage == P_REMOVED ? 0 : 1;
}

// =============================================================================
// 6. Entry point
// =============================================================================
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    gInst = inst;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    GdiplusStartupInput gsi; ULONG_PTR tok; GdiplusStartup(&tok, &gsi, nullptr);
    HDC mdc = CreateCompatibleDC(nullptr); gMG = new Graphics(mdc);

    int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool silent = false, uninstall = false; std::wstring dirArg;
    for (int i = 1; i < argc; i++) {
        if (!_wcsicmp(argv[i], L"/S")) silent = true;
        else if (!_wcsicmp(argv[i], L"/uninstall")) uninstall = true;
        else if (!_wcsnicmp(argv[i], L"/DIR=", 5)) dirArg = argv[i] + 5;
    }

    // Defaults: the current install folder (an update), else the standard one.
    std::wstring cur = InstalledDir();
    gUpgrade = !cur.empty() && Exists(cur + L"\\LiteMixer.exe");
    gOpt.dir = !dirArg.empty() ? Normalize(dirArg) : gUpgrade ? cur : DefaultDir();
    gOpt.startup = !RegStr(HKEY_CURRENT_USER, RUN_KEY, L"LiteMixer").empty();
    gOpt.desktop = Exists(DesktopLnk());

    int rc;
    if (silent) {
        if (uninstall) { Uninstall(false); rc = 0; }
        else { std::wstring err; rc = Install(gOpt, err) ? 0 : 2; }
    } else {
        MakePalette();
        MakeFonts();
        rc = RunWindow(uninstall ? P_UNINSTALL : P_INSTALL);
    }
    CleanupAfterExit();
    delete gMG; DeleteDC(mdc);
    GdiplusShutdown(tok);
    CoUninitialize();
    return rc;
}
