// =============================================================================
//  audio.cpp — talking to Windows' audio system (Core Audio)
// =============================================================================
//  Windows terms used here:
//    Endpoint / device  A speaker, headset or microphone. "Default" = the one
//                       Windows currently uses.
//    Session            One program's audio stream on a device. A browser can
//                       have several; we group them per program (.exe name).
//    COM / ComPtr       Windows audio objects are COM objects. ComPtr releases
//                       them automatically, so resetting a ComPtr frees memory.
//
//  Contents
//    1. IPolicyConfig (needed to switch the default device)
//    2. Channel methods (read / set volume and mute)
//    3. Devices: list them, find the default, switch the default
//    4. Apps: find which programs are playing sound, their names and icons
//    5. Refresh / release everything
// =============================================================================
#include "app.h"
#include <initguid.h>                       // must come right before the next header
#include <functiondiscoverykeys_devpkey.h>  // PKEY_Device_FriendlyName

AudioState A;

// -----------------------------------------------------------------------------
// 1. IPolicyConfig
// -----------------------------------------------------------------------------
// Windows has no public function to change the default audio device. This
// undocumented interface is what the Sound control panel itself uses, and
// every "audio switcher" tool relies on it. It has been stable since Windows 7.
interface DECLSPEC_UUID("f8679f50-850a-41cf-9c72-430f290290c8") IPolicyConfig : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR, ERole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};
class DECLSPEC_UUID("870af99c-171d-4f9e-af0d-e63df40c2bc9") CPolicyConfigClient;

// -----------------------------------------------------------------------------
// 2. Channel methods
// -----------------------------------------------------------------------------
// Reads the current volume, mute and audio level from Windows.
// For apps with several sessions, volume/mute come from the first session and
// the level is the loudest of them.
void Channel::Read() {
    if (kind < 2) {
        if (ev) { ev->GetMasterVolumeLevelScalar(&vol); BOOL m = FALSE; ev->GetMute(&m); mute = m != FALSE; }
        if (meter) { float p = 0; if (SUCCEEDED(meter->GetPeakValue(&p))) peak = p; }
    } else {
        float pk = 0; bool first = true;
        for (auto& s : sess) {
            if (first && s.vol) {
                float v; BOOL m = FALSE;
                if (SUCCEEDED(s.vol->GetMasterVolume(&v))) { vol = v; s.vol->GetMute(&m); mute = m != FALSE; first = false; }
            }
            float p = 0; if (s.meter && SUCCEEDED(s.meter->GetPeakValue(&p)) && p > pk) pk = p;
        }
        peak = pk;
    }
}
// Sets the volume (0..1). Devices use `ev`; apps apply it to every session.
void Channel::SetVol(float v) {
    v = std::min(1.f, std::max(0.f, v)); vol = v;
    if (ev) ev->SetMasterVolumeLevelScalar(v, nullptr);
    for (auto& s : sess) if (s.vol) s.vol->SetMasterVolume(v, nullptr);
}
void Channel::SetMute(bool m) {
    mute = m;
    if (ev) ev->SetMute(m, nullptr);
    for (auto& s : sess) if (s.vol) s.vol->SetMute(m, nullptr);
}

// -----------------------------------------------------------------------------
// 3. Devices
// -----------------------------------------------------------------------------
// The "enumerator" is the entry point to all audio devices. Created on demand.
static bool EnsureEnum() {
    if (!A.en) CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&A.en));
    return A.en != nullptr;
}
static std::wstring DevId(IMMDevice* d) {
    LPWSTR id = nullptr; std::wstring r;
    if (SUCCEEDED(d->GetId(&id))) { r = id; CoTaskMemFree(id); }
    return r;
}
// The name shown in Windows' sound settings, e.g. "Headset Earphone (HyperX ...)"
static std::wstring DevName(IMMDevice* d) {
    std::wstring r = L"Unknown device"; ComPtr<IPropertyStore> ps;
    if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, &ps))) {
        PROPVARIANT v; PropVariantInit(&v);
        if (SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR) r = v.pwszVal;
        PropVariantClear(&v);
    }
    return r;
}
// All enabled devices. f = eRender for outputs, eCapture for inputs.
std::vector<DevInfo> ListDevs(EDataFlow f) {
    std::vector<DevInfo> r; ComPtr<IMMDeviceCollection> c;
    if (!EnsureEnum() || FAILED(A.en->EnumAudioEndpoints(f, DEVICE_STATE_ACTIVE, &c))) return r;
    UINT n = 0; c->GetCount(&n);
    for (UINT i = 0; i < n; i++) { ComPtr<IMMDevice> d; if (SUCCEEDED(c->Item(i, &d))) r.push_back({ DevId(d.Get()), DevName(d.Get()) }); }
    return r;
}
std::wstring DefaultId(EDataFlow f) {
    ComPtr<IMMDevice> d;
    if (!EnsureEnum() || FAILED(A.en->GetDefaultAudioEndpoint(f, eConsole, &d))) return L"";
    return DevId(d.Get());
}
// Makes a device the Windows default for all three roles (games, media, calls).
void SetDefaultDev(const std::wstring& id) {
    ComPtr<IPolicyConfig> pc;
    if (SUCCEEDED(CoCreateInstance(__uuidof(CPolicyConfigClient), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&pc)))) {
        pc->SetDefaultEndpoint(id.c_str(), eConsole);
        pc->SetDefaultEndpoint(id.c_str(), eMultimedia);
        pc->SetDefaultEndpoint(id.c_str(), eCommunications);
    }
}
// Fills a Channel ("Master" or "Microphone") from the current default device.
static void LoadDevice(Channel& c, EDataFlow f) {
    float shown = c.shown;      // keep the meter smooth across reloads
    c = Channel();
    c.kind = f == eRender ? 0 : 1; c.key = c.kind ? L"in" : L"out"; c.name = c.kind ? L"Microphone" : L"Master";
    c.shown = shown; c.sub = L"No device";
    if (!EnsureEnum() || FAILED(A.en->GetDefaultAudioEndpoint(f, eConsole, &c.dev))) return;
    c.devId = DevId(c.dev.Get()); c.sub = DevName(c.dev.Get());
    c.dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)c.ev.ReleaseAndGetAddressOf());
    c.dev->Activate(__uuidof(IAudioMeterInformation), CLSCTX_ALL, nullptr, (void**)c.meter.ReleaseAndGetAddressOf());
    c.ok = c.ev != nullptr;
    c.Read();
}

// -----------------------------------------------------------------------------
// 4. Apps
// -----------------------------------------------------------------------------
static std::wstring Lower(std::wstring s) { for (auto& ch : s) ch = (wchar_t)towlower(ch); return s; }

// Full path of a running program's .exe from its process id.
static std::wstring ProcPath(DWORD pid) {
    if (!pid) return L"";
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return L"";
    wchar_t buf[MAX_PATH * 2]; DWORD n = _countof(buf); std::wstring r;
    if (QueryFullProcessImageNameW(h, 0, buf, &n)) r.assign(buf, n);
    CloseHandle(h);
    return r;
}
// The "File description" of an .exe (what Task Manager shows, e.g. "Google Chrome").
static std::wstring FileDesc(const std::wstring& path) {
    DWORD dummy = 0, sz = GetFileVersionInfoSizeW(path.c_str(), &dummy);
    if (!sz) return L"";
    std::vector<BYTE> buf(sz);
    if (!GetFileVersionInfoW(path.c_str(), 0, sz, buf.data())) return L"";
    struct LC { WORD l, c; }* tr = nullptr; UINT len = 0;
    if (!VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation", (void**)&tr, &len) || len < sizeof(LC)) return L"";
    wchar_t q[80]; swprintf_s(q, L"\\StringFileInfo\\%04x%04x\\FileDescription", tr->l, tr->c);
    wchar_t* v = nullptr;
    if (VerQueryValueW(buf.data(), q, (void**)&v, &len) && v && len > 1) {
        std::wstring s = v;
        while (!s.empty() && iswspace(s.back())) s.pop_back();
        return s;
    }
    return L"";
}

// Names and icons are cached: reading them from disk is slow-ish.
static std::map<std::wstring, std::wstring> gNameCache;
static std::map<std::wstring, HICON> gIconCache;

// Picks the nicest name for an app, in order:
//   1. the name the app gave its audio session
//   2. the .exe's file description
//   3. the .exe file name without ".exe", capitalised
static std::wstring AppName(const std::wstring& path, IAudioSessionControl2* c) {
    LPWSTR dn = nullptr; std::wstring disp;
    if (SUCCEEDED(c->GetDisplayName(&dn)) && dn) { disp = dn; CoTaskMemFree(dn); }
    if (!disp.empty() && disp[0] != L'@') return disp;     // "@..." = resource reference, not a real name
    auto it = gNameCache.find(path);
    if (it != gNameCache.end()) return it->second;
    std::wstring n = FileDesc(path);
    if (n.empty()) {
        size_t s = path.find_last_of(L"\\/"); n = path.substr(s == std::wstring::npos ? 0 : s + 1);
        size_t d = n.find_last_of(L'.'); if (d != std::wstring::npos) n = n.substr(0, d);
        if (!n.empty()) n[0] = (wchar_t)towupper(n[0]);
    }
    gNameCache[path] = n;
    return n;
}
HICON AppIcon(const std::wstring& path) {
    if (path.empty()) return nullptr;
    std::wstring k = Lower(path);
    auto it = gIconCache.find(k);
    if (it != gIconCache.end()) return it->second;
    HICON big = nullptr;
    ExtractIconExW(path.c_str(), 0, &big, nullptr, 1);
    gIconCache[k] = big;
    return big;
}

// Rebuilds A.apps: one Channel per program that has an audio session on the
// default output device. Sorted by name, with "System sounds" last.
static void LoadApps() {
    std::map<std::wstring, float> oldShown;              // keep meters smooth
    for (auto& a : A.apps) oldShown[a.key] = a.shown;
    A.apps.clear();
    if (!A.out.dev) { A.mgr.Reset(); A.mgrDev.clear(); return; }
    // The session manager belongs to one device; recreate it if the default output changed.
    if (!A.mgr || A.mgrDev != A.out.devId) {
        A.mgr.Reset();
        A.out.dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)A.mgr.GetAddressOf());
        A.mgrDev = A.out.devId;
    }
    if (!A.mgr) return;
    ComPtr<IAudioSessionEnumerator> e;
    if (FAILED(A.mgr->GetSessionEnumerator(&e))) return;
    int n = 0; e->GetCount(&n);
    for (int i = 0; i < n; i++) {
        ComPtr<IAudioSessionControl> c; ComPtr<IAudioSessionControl2> c2;
        if (FAILED(e->GetSession(i, &c)) || FAILED(c.As(&c2))) continue;
        AudioSessionState st;
        if (FAILED(c2->GetState(&st)) || st == AudioSessionStateExpired) continue;
        bool sys = c2->IsSystemSoundsSession() == S_OK;
        std::wstring key, path;
        if (sys) key = L"app:#system";
        else {
            DWORD pid = 0; c2->GetProcessId(&pid);
            path = ProcPath(pid);
            if (path.empty()) continue;  // process gone
            size_t s = path.find_last_of(L"\\/");
            key = L"app:" + Lower(path.substr(s == std::wstring::npos ? 0 : s + 1));
        }
        // Group sessions of the same program into one channel
        Channel* ch = nullptr;
        for (auto& a : A.apps) if (a.key == key) { ch = &a; break; }
        if (!ch) {
            A.apps.emplace_back(); ch = &A.apps.back();
            ch->kind = 2; ch->key = key; ch->system = sys; ch->path = path; ch->ok = true;
            ch->name = sys ? L"System sounds" : AppName(path, c2.Get());
        }
        Sess s; c.As(&s.vol); c.As(&s.meter);
        ch->sess.push_back(s);
    }
    std::sort(A.apps.begin(), A.apps.end(), [](const Channel& a, const Channel& b) {
        if (a.system != b.system) return b.system;
        return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    for (auto& a : A.apps) {
        a.Read();
        auto it = oldShown.find(a.key); if (it != oldShown.end()) a.shown = it->second;
    }
}

// -----------------------------------------------------------------------------
// 5. Refresh / release
// -----------------------------------------------------------------------------
// Reloads devices (only if the default changed) and the app list.
void Refresh() {
    if (!EnsureEnum()) return;
    std::wstring o = DefaultId(eRender), i = DefaultId(eCapture);
    if (!A.loaded || o != A.out.devId) LoadDevice(A.out, eRender);
    if (!A.loaded || i != A.in.devId) LoadDevice(A.in, eCapture);
    LoadApps();
    A.loaded = true; A.lastRefresh = GetTickCount();
}
// Frees every audio object. Called when the window hides, to keep memory tiny.
void ReleaseAudio() {
    A.apps.clear(); A.out = Channel(); A.in = Channel();
    A.mgr.Reset(); A.mgrDev.clear(); A.en.Reset(); A.loaded = false;
}
// Finds a channel by its key ("out", "in" or "app:<exe>").
Channel* FindChan(const std::wstring& k) {
    if (k == L"out") return &A.out;
    if (k == L"in") return &A.in;
    for (auto& a : A.apps) if (a.key == k) return &a;
    return nullptr;
}
