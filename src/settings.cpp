// =============================================================================
//  settings.cpp — saving and loading the user's choices
// =============================================================================
//  Everything is stored in a small text file:
//      %APPDATA%\LiteMixer\settings.ini
//
//      [general]  hotkey, behaviour switches, layout, theme id
//      [colors]   c0..c7 = the 8 editable colours as RRGGBB
//      [midi]     in / out = MIDI device names
//      [map]      one line per mixer channel: key=volType,ch,num,muteType,ch,num
//
//  "Start with Windows" is NOT in the file: it is the standard Windows
//  registry entry HKCU\Software\Microsoft\Windows\CurrentVersion\Run\LiteMixer.
// =============================================================================
#include "app.h"

Settings cfg;
bool gFirstRun = false;
static std::wstring gIni;   // full path of settings.ini

std::wstring AppDataDir() {
    wchar_t p[MAX_PATH] = {};
    GetEnvironmentVariableW(L"APPDATA", p, MAX_PATH);
    return std::wstring(p) + L"\\LiteMixer";
}
void InitIniPath() {
    std::wstring d = AppDataDir();
    CreateDirectoryW(d.c_str(), nullptr);
    gIni = d + L"\\settings.ini";
    gFirstRun = GetFileAttributesW(gIni.c_str()) == INVALID_FILE_ATTRIBUTES;
}

static std::wstring IniStr(const wchar_t* s, const wchar_t* k) {
    wchar_t b[512] = {}; GetPrivateProfileStringW(s, k, L"", b, 512, gIni.c_str()); return b;
}

void LoadSettings() {
    const wchar_t* f = gIni.c_str();
    // [general]
    cfg.hotkeyOn = GetPrivateProfileIntW(L"general", L"hotkey_on", 1, f) != 0;
    cfg.mods = GetPrivateProfileIntW(L"general", L"mods", MOD_CONTROL | MOD_ALT, f);
    cfg.vk = GetPrivateProfileIntW(L"general", L"vk", 'M', f);
    cfg.hideOnBlur = GetPrivateProfileIntW(L"general", L"hide_on_blur", 1, f) != 0;
    cfg.atMouse = GetPrivateProfileIntW(L"general", L"at_mouse", 0, f) != 0;
    cfg.layout = GetPrivateProfileIntW(L"general", L"layout", L_LIST, f) == L_CONSOLE ? L_CONSOLE : L_LIST;
    cfg.animate = GetPrivateProfileIntW(L"general", L"animate", 1, f) != 0;
    cfg.theme = IniStr(L"general", L"theme");
    if (cfg.theme.empty()) cfg.theme = L"soft";
    // [colors] — missing or invalid entries fall back to the Light preset
    for (int i = 0; i < NCOL; i++) {
        cfg.colors[i] = PRESETS[0][i];
        std::wstring v = IniStr(L"colors", (L"c" + std::to_wstring(i)).c_str());
        if (v.size() == 6) cfg.colors[i] = wcstoul(v.c_str(), nullptr, 16) & 0xFFFFFF;
    }
    // [midi]
    cfg.midiIn = IniStr(L"midi", L"in");
    cfg.midiOut = IniStr(L"midi", L"out");
    // [map] — read the whole section as "key=value\0key=value\0\0"
    std::vector<wchar_t> buf(32768);
    DWORD n = GetPrivateProfileSectionW(L"map", buf.data(), (DWORD)buf.size(), f);
    for (const wchar_t* p = buf.data(); p < buf.data() + n && *p; p += wcslen(p) + 1) {
        std::wstring line = p; size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        Mapping m;
        if (swscanf_s(line.c_str() + eq + 1, L"%d,%d,%d,%d,%d,%d", &m.vol.type, &m.vol.ch, &m.vol.num,
                      &m.mute.type, &m.mute.ch, &m.mute.num) == 6)
            cfg.maps[line.substr(0, eq)] = m;
    }
}

void SaveSettings() {
    const wchar_t* f = gIni.c_str();
    auto put = [&](const wchar_t* s, const wchar_t* k, const std::wstring& v) { WritePrivateProfileStringW(s, k, v.c_str(), f); };
    put(L"general", L"hotkey_on", cfg.hotkeyOn ? L"1" : L"0");
    put(L"general", L"mods", std::to_wstring(cfg.mods));
    put(L"general", L"vk", std::to_wstring(cfg.vk));
    put(L"general", L"hide_on_blur", cfg.hideOnBlur ? L"1" : L"0");
    put(L"general", L"at_mouse", cfg.atMouse ? L"1" : L"0");
    put(L"general", L"layout", std::to_wstring(cfg.layout));
    put(L"general", L"animate", cfg.animate ? L"1" : L"0");
    put(L"general", L"theme", cfg.theme);
    for (int i = 0; i < NCOL; i++) {
        wchar_t v[8]; swprintf_s(v, L"%06X", cfg.colors[i] & 0xFFFFFF);
        put(L"colors", (L"c" + std::to_wstring(i)).c_str(), v);
    }
    put(L"midi", L"in", cfg.midiIn);
    put(L"midi", L"out", cfg.midiOut);
    // Rewrite [map] from scratch so deleted mappings disappear
    WritePrivateProfileStringW(L"map", nullptr, nullptr, f);
    for (auto& kv : cfg.maps) {
        const Mapping& m = kv.second;
        if (!m.vol.type && !m.mute.type) continue;
        wchar_t v[96];
        swprintf_s(v, L"%d,%d,%d,%d,%d,%d", m.vol.type, m.vol.ch, m.vol.num, m.mute.type, m.mute.ch, m.mute.num);
        put(L"map", kv.first.c_str(), v);
    }
}

// ---- Start with Windows -----------------------------------------------------
static const wchar_t* RUNKEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

bool StartupOn() {
    return RegGetValueW(HKEY_CURRENT_USER, RUNKEY, L"LiteMixer", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

void SetStartup(bool on) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUNKEY, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return;
    if (on) {
        wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH);
        std::wstring v = L"\"" + std::wstring(p) + L"\"";
        RegSetValueExW(k, L"LiteMixer", 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    } else RegDeleteValueW(k, L"LiteMixer");
    RegCloseKey(k);
}
