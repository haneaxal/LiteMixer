// =============================================================================
//  theme.cpp — themes: reading .litetheme files, switching, import / export
// =============================================================================
//  A theme is a plain-text file (".litetheme", INI style) plus, optionally,
//  font (.ttf/.otf) and image (.png/.jpg) files next to it. It is DATA only:
//  nothing in a theme can run code, and it can only read files from its own folder.
//
//  Where themes come from
//    * Built-in: themes\<id>\ in the project (theme.litetheme + its images), compiled
//      into the exe as resources called "<id>/<file>" (see res\make_themes_rc.cmd).
//      Their dir is "res:<id>", and images are read straight out of the exe.
//    * Imported: %APPDATA%\LiteMixer\themes\<name>\theme.litetheme (+ its files)
//
//  Contents
//    1. Reading the text file (UTF-8 / UTF-16, sections, keys)
//    2. Turning it into a Theme
//    3. Listing and switching themes
//    4. Images used by themes
//    5. Import / export / remove
// =============================================================================
#include "app.h"
#include <commdlg.h>

Theme T;
std::vector<Theme> gThemes;
std::wstring gThemeMsg; bool gThemeMsgErr = false;

// The built-in themes, in the order the Design tab shows them. The id is saved in the
// user's settings, so never rename one.
static const wchar_t* BUILTIN[] = { L"soft", L"kid-drawing", L"egyptian", L"red-pillars",
                                    L"viking", L"cyberpunk", L"japanese-night", L"japanese-morning" };

static bool IsBuiltinDir(const std::wstring& dir) { return dir.rfind(L"res:", 0) == 0; }
// Finds one file of a built-in theme inside the exe. The bytes are part of the exe and
// stay valid all the time: nothing to free, and Windows only loads what is really read.
static const BYTE* BuiltinFile(const std::wstring& dir, const std::wstring& file, DWORD& size) {
    HRSRC r = FindResourceW(nullptr, (dir.substr(4) + L"/" + file).c_str(), L"THEMEFILE");
    HGLOBAL h = r ? LoadResource(nullptr, r) : nullptr;
    size = r ? SizeofResource(nullptr, r) : 0;
    return h ? (const BYTE*)LockResource(h) : nullptr;
}
// A read-only stream over bytes that are already in memory, so GDI+ can decode a built-in
// image without a second copy of the file.
class BytesStream : public IStream {
    const BYTE* p; ULONGLONG n, at = 0; LONG refs = 1;
public:
    BytesStream(const BYTE* data, DWORD size) : p(data), n(size) {}
    virtual ~BytesStream() {}
    STDMETHODIMP QueryInterface(REFIID id, void** out) override {
        if (id != __uuidof(IUnknown) && id != __uuidof(ISequentialStream) && id != __uuidof(IStream)) { *out = nullptr; return E_NOINTERFACE; }
        *out = this; AddRef(); return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() override { LONG r = InterlockedDecrement(&refs); if (!r) delete this; return r; }
    STDMETHODIMP Read(void* out, ULONG want, ULONG* got) override {
        ULONG k = at >= n ? 0 : (ULONG)std::min<ULONGLONG>(want, n - at);
        memcpy(out, p + at, k); at += k;
        if (got) *got = k;
        return k == want ? S_OK : S_FALSE;
    }
    STDMETHODIMP Seek(LARGE_INTEGER move, DWORD from, ULARGE_INTEGER* now) override {
        LONGLONG to = move.QuadPart + (from == STREAM_SEEK_CUR ? (LONGLONG)at : from == STREAM_SEEK_END ? (LONGLONG)n : 0);
        if (to < 0) return STG_E_INVALIDFUNCTION;
        at = (ULONGLONG)to;
        if (now) now->QuadPart = at;
        return S_OK;
    }
    STDMETHODIMP Stat(STATSTG* s, DWORD) override { ZeroMemory(s, sizeof *s); s->type = STGTY_STREAM; s->cbSize.QuadPart = n; return S_OK; }
    STDMETHODIMP Clone(IStream** out) override { BytesStream* c = new BytesStream(p, (DWORD)n); c->at = at; *out = c; return S_OK; }
    // writing makes no sense here
    STDMETHODIMP Write(const void*, ULONG, ULONG*) override { return STG_E_ACCESSDENIED; }
    STDMETHODIMP SetSize(ULARGE_INTEGER) override { return STG_E_ACCESSDENIED; }
    STDMETHODIMP CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override { return E_NOTIMPL; }
    STDMETHODIMP Commit(DWORD) override { return S_OK; }
    STDMETHODIMP Revert() override { return E_NOTIMPL; }
    STDMETHODIMP LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
};

// -----------------------------------------------------------------------------
// 1. Reading the text file
// -----------------------------------------------------------------------------
struct IniEntry { std::wstring sec, key, val; };
using Ini = std::vector<IniEntry>;

static std::wstring Trim(const std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t\r\n"), b = s.find_last_not_of(L" \t\r\n");
    return a == std::wstring::npos ? L"" : s.substr(a, b - a + 1);
}
static std::wstring LowerS(std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; }

// Bytes -> text. Understands UTF-16 (with BOM) and UTF-8 (with or without BOM).
static std::wstring Decode(const BYTE* b, size_t n) {
    if (n >= 2 && b[0] == 0xFF && b[1] == 0xFE) return std::wstring((const wchar_t*)(b + 2), (n - 2) / 2);
    if (n >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) { b += 3; n -= 3; }
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char*)b, (int)n, nullptr, 0);
    UINT cp = len > 0 ? CP_UTF8 : CP_ACP;
    if (len <= 0) len = MultiByteToWideChar(cp, 0, (const char*)b, (int)n, nullptr, 0);
    std::wstring w(len, L'\0');
    MultiByteToWideChar(cp, 0, (const char*)b, (int)n, &w[0], len);
    return w;
}
static bool ReadFileBytes(const std::wstring& path, std::vector<BYTE>& out, DWORD maxSize) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD size = GetFileSize(f, nullptr), got = 0;
    bool ok = size != INVALID_FILE_SIZE && size <= maxSize;
    if (ok) { out.resize(size); ok = !size || (ReadFile(f, out.data(), size, &got, nullptr) && got == size); }
    CloseHandle(f);
    return ok;
}
// [section] / key = value / ; comment / # comment. Keys and sections are case-insensitive.
static Ini ParseIni(const std::wstring& text) {
    Ini r; std::wstring sec; size_t i = 0;
    while (i <= text.size()) {
        size_t e = text.find(L'\n', i); if (e == std::wstring::npos) e = text.size();
        std::wstring line = Trim(text.substr(i, e - i)); i = e + 1;
        if (line.empty() || line[0] == L';' || line[0] == L'#') continue;
        if (line[0] == L'[') { size_t c = line.find(L']'); sec = LowerS(Trim(line.substr(1, c == std::wstring::npos ? std::wstring::npos : c - 1))); continue; }
        size_t eq = line.find(L'='); if (eq == std::wstring::npos) continue;
        std::wstring v = line.substr(eq + 1);
        size_t sc = v.find(L" ;"); if (sc == std::wstring::npos) sc = v.find(L"\t;");   // trailing comment
        if (sc != std::wstring::npos) v = v.substr(0, sc);
        r.push_back({ sec, LowerS(Trim(line.substr(0, eq))), Trim(v) });
    }
    return r;
}
static std::wstring Get(const Ini& ini, const wchar_t* sec, const wchar_t* key, const wchar_t* def = L"") {
    for (auto& e : ini) if (e.sec == sec && e.key == key) return e.val;
    return def;
}
static std::vector<std::wstring> Split(const std::wstring& s, wchar_t sep = L',') {
    std::vector<std::wstring> r; size_t i = 0;
    while (i <= s.size()) {
        size_t e = s.find(sep, i); if (e == std::wstring::npos) e = s.size();
        std::wstring p = Trim(s.substr(i, e - i)); if (!p.empty()) r.push_back(p);
        i = e + 1;
    }
    return r;
}
static bool ParseColor(std::wstring v, DWORD& out) {
    v = Trim(v); if (!v.empty() && v[0] == L'#') v = v.substr(1);
    if (v.size() != 6) return false;
    for (wchar_t c : v) if (!iswxdigit(c)) return false;
    out = wcstoul(v.c_str(), nullptr, 16) & 0xFFFFFF; return true;
}
static float ParseFloat(const std::wstring& v, float def, float lo, float hi) {
    if (v.empty()) return def;
    wchar_t* end = nullptr; double d = wcstod(v.c_str(), &end);
    if (end == v.c_str()) return def;
    return std::min(hi, std::max(lo, (float)d));
}
// Value must be one of `names`; returns its index, or `def`.
static int ParseEnum(const std::wstring& v, std::initializer_list<const wchar_t*> names, int def) {
    int i = 0; std::wstring l = LowerS(v);
    for (auto n : names) { if (l == n) return i; i++; }
    return def;
}
// Only a bare file name is allowed: "C:\x\font.ttf" or "..\font.ttf" -> "font.ttf".
static std::wstring BaseName(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/:"); std::wstring b = s == std::wstring::npos ? p : p.substr(s + 1);
    return b == L"." || b == L".." ? L"" : b;
}

// -----------------------------------------------------------------------------
// 2. Text -> Theme
// -----------------------------------------------------------------------------
static const wchar_t* COLOR_KEYS[NCOL] = { L"background", L"panels", L"accent", L"fills", L"text", L"muted", L"meter", L"warning" };
static const wchar_t* ANCHORS[] = { L"title-left", L"title-center", L"title-right",
                                    L"footer-left", L"footer-center", L"footer-right", L"footer-fill",
                                    L"back-top-left", L"back-top-right", L"back-bottom-left", L"back-bottom-right",
                                    L"back-center",
                                    L"front-top-left", L"front-top-center", L"front-top-right",
                                    L"front-bottom-left", L"front-bottom-center", L"front-bottom-right",
                                    L"front-bottom-fill" };
static const int NANCHOR = sizeof(ANCHORS) / sizeof(ANCHORS[0]);
// Parts of the UI a theme can replace with a picture ([skin] section).
static const wchar_t* SKIN_PARTS[] = {
    L"card", L"button", L"button_hot", L"button_pressed", L"field", L"selected", L"hover",
    L"titlebar", L"track", L"fill", L"knob", L"fader", L"switch_on", L"switch_off",
    L"meter_off", L"meter_low", L"meter_mid", L"meter_high", L"radio_on", L"radio_off",
    // v1.4
    L"strip", L"tile", L"section", L"tab", L"tabs", L"plate", L"note", L"separator",
    L"side_left", L"side_right", L"header", L"footer",
    L"meter_bar", L"meter_bar_off", L"meter_bar_v", L"meter_bar_v_off",
    L"title_mixer", L"title_settings",
    L"icon_speaker", L"icon_speaker_off", L"icon_mic", L"icon_mic_off", L"icon_gear", L"icon_close",
    L"icon_back", L"icon_console", L"icon_list",
    L"btn_close", L"btn_close_hot", L"btn_settings", L"btn_settings_hot", L"btn_back", L"btn_back_hot",
    L"btn_console", L"btn_console_hot", L"btn_list", L"btn_list_hot" };
// "12" -> all four sides; "20, 12, 16, 12" -> top, right, bottom, left.
static void ParseSides(const std::wstring& v, float out[4], float lo, float hi) {
    auto p = Split(v);
    for (int i = 0; i < 4; i++) out[i] = p.empty() ? 0 : ParseFloat(p.size() == 4 ? p[i] : p[0], 0, lo, hi);
}

static bool FromIni(const Ini& ini, Theme& t) {
    t.name = Get(ini, L"theme", L"name");
    if (t.name.empty()) return false;
    if (ParseFloat(Get(ini, L"theme", L"format", L"1"), 1, 0, 1000) > 1) return false;   // made for a newer LiteMixer
    t.author = Get(ini, L"theme", L"author");
    t.desc = Get(ini, L"theme", L"description");

    for (int i = 0; i < NCOL; i++) {
        t.colors[i] = PRESETS[0][i];
        ParseColor(Get(ini, L"colors", COLOR_KEYS[i]), t.colors[i]);
    }

    t.surface = ParseEnum(Get(ini, L"style", L"surface"), { L"soft", L"sketch", L"flat" }, SURF_SOFT);
    bool sk = t.surface == SURF_SKETCH;      // sketch themes default to sketchy parts
    t.fill = ParseEnum(Get(ini, L"style", L"fill"), { L"solid", L"crayon" }, sk ? FILL_CRAYON : FILL_SOLID);
    t.knob = ParseEnum(Get(ini, L"style", L"knob"), { L"soft", L"ball" }, sk ? KNOB_BALL : KNOB_SOFT);
    t.switchKnob = ParseEnum(Get(ini, L"style", L"switch_knob"), { L"soft", L"ball", L"smiley" }, sk ? SWK_BALL : SWK_SOFT);
    t.selection = ParseEnum(Get(ini, L"style", L"selection"), { L"inset", L"circle" }, sk ? SEL_CIRCLE : SEL_INSET);
    t.paper = ParseEnum(Get(ini, L"style", L"paper"), { L"plain", L"ruled", L"grid" }, PAPER_PLAIN);
    t.corners = ParseFloat(Get(ini, L"style", L"corners"), 1, 0, 3);
    t.inkWidth = ParseFloat(Get(ini, L"style", L"ink_width"), 1.3f, 0.5f, 4);
    t.wobble = ParseFloat(Get(ini, L"style", L"wobble"), 1, 0, 3);
    t.footer = ParseFloat(Get(ini, L"style", L"footer"), 0, 0, 160);
    t.hasInk = ParseColor(Get(ini, L"style", L"ink"), t.ink);
    t.hasHighlight = ParseColor(Get(ini, L"style", L"highlight"), t.highlight);
    t.hasSwitchOn = ParseColor(Get(ini, L"style", L"switch_on"), t.switchOn);
    for (auto& c : Split(Get(ini, L"style", L"section_colors"))) { DWORD v; if (ParseColor(c, v)) t.sectionColors.push_back(v); }
    t.upperLabels = ParseEnum(Get(ini, L"style", L"labels"), { L"upper", L"normal" }, sk ? 1 : 0) == 0;
    t.bgImage = BaseName(Get(ini, L"style", L"background_image"));
    t.bgWide = BaseName(Get(ini, L"style", L"background_image_console"));
    t.bgMode = ParseEnum(Get(ini, L"style", L"background_mode"), { L"tile", L"stretch", L"cover" }, 0);
    t.hasTitleColor = ParseColor(Get(ini, L"style", L"title_color"), t.titleColor);
    t.hasGlow = ParseColor(Get(ini, L"style", L"glow"), t.glow);
    t.glowSize = ParseFloat(Get(ini, L"style", L"glow_size"), 6, 1, 20);
    t.meterH = ParseFloat(Get(ini, L"style", L"meter_thickness"), 4, 2, 40);
    t.meterStep = ParseFloat(Get(ini, L"style", L"meter_step"), 11, 4, 40);
    t.meterV = ParseFloat(Get(ini, L"style", L"meter_thickness_console"), 7, 3, 40);
    t.meterStepV = ParseFloat(Get(ini, L"style", L"meter_step_console"), 8, 4, 40);

    // scenery around the content
    t.side = ParseFloat(Get(ini, L"style", L"side_margin"), 0, 0, 140);
    t.header = ParseFloat(Get(ini, L"style", L"header"), 0, 0, 160);
    t.labelGap = ParseFloat(Get(ini, L"style", L"label_gap"), 0, 0, 40);
    t.cardGap = ParseFloat(Get(ini, L"style", L"card_gap"), 0, 0, 40);
    t.stripGap = ParseFloat(Get(ini, L"style", L"strip_gap"), 0, 0, 40);
    t.meterFrames = (int)ParseFloat(Get(ini, L"style", L"meter_frames"), 1, 1, 6);
    t.meterFps = ParseFloat(Get(ini, L"style", L"meter_fps"), 10, 1, 20);

    // the shape of the window and the title area
    t.shaped = ParseEnum(Get(ini, L"style", L"window_shape"), { L"rectangle", L"frame" }, 0) == 1;
    ParseSides(Get(ini, L"style", L"frame_inner"), t.inner, 0, 400);
    t.sideTop = ParseFloat(Get(ini, L"style", L"side_top"), -1, -1, 300);
    t.sideBottom = ParseFloat(Get(ini, L"style", L"side_bottom"), 0, 0, 200);
    t.footerBehind = ParseEnum(Get(ini, L"style", L"footer_behind"), { L"no", L"yes" }, 0) == 1;
    t.titleH = ParseFloat(Get(ini, L"style", L"title_height"), 36, 28, 140);
    t.titleX = ParseFloat(Get(ini, L"style", L"title_x"), 14, 0, 400);
    t.titleCenter = ParseEnum(Get(ini, L"style", L"title_align"), { L"left", L"center" }, 0) == 1;
    t.titleY = ParseFloat(Get(ini, L"style", L"title_y"), -1, -1, 140);
    t.btnW = ParseFloat(Get(ini, L"style", L"button_spacing"), 44, 24, 80);
    t.btnRight = ParseFloat(Get(ini, L"style", L"buttons_right"), 0, 0, 200);
    t.btnY = ParseFloat(Get(ini, L"style", L"buttons_y"), -1, -1, 140);
    t.backX = ParseFloat(Get(ini, L"style", L"back_x"), 20, 10, 200);
    t.minH = ParseFloat(Get(ini, L"style", L"min_height"), 0, 0, 800);

    // [particles]  images = petal1.png, petal2.png / count / size / speed / drift / sway / spin / opacity / content_opacity / fade
    for (auto& f : Split(Get(ini, L"particles", L"images"))) { std::wstring b = BaseName(f); if (!b.empty() && t.part.images.size() < 6) t.part.images.push_back(b); }
    t.part.free = ParseEnum(Get(ini, L"particles", L"area"), { L"frame", L"window" }, 0) == 1;
    if (!t.part.images.empty()) {
        Particles& p = t.part;
        p.count = (int)ParseFloat(Get(ini, L"particles", L"count"), 12, 1, 40);
        p.size = ParseFloat(Get(ini, L"particles", L"size"), 12, 2, 60);
        p.speed = ParseFloat(Get(ini, L"particles", L"speed"), 20, -200, 200);
        p.drift = ParseFloat(Get(ini, L"particles", L"drift"), 0, -200, 200);
        p.sway = ParseFloat(Get(ini, L"particles", L"sway"), 12, 0, 60);
        p.opacity = ParseFloat(Get(ini, L"particles", L"opacity"), 100, 0, 100) / 100;
        p.content = ParseFloat(Get(ini, L"particles", L"content_opacity"), 50, 0, 100) / 100;
        p.spin = ParseEnum(Get(ini, L"particles", L"spin"), { L"yes", L"no" }, 0) == 0;
        p.fade = ParseEnum(Get(ini, L"particles", L"fade"), { L"none", L"path", L"twinkle" }, 0);
    }

    // [skin]  part = file.png / part_slice = 12 (or top, right, bottom, left) / part_outset = same /
    //         part_mode = tile|stretch (middle) / part_edges = tile|stretch (borders) / scale = 2
    t.skinScale = ParseFloat(Get(ini, L"skin", L"scale"), 2, 0.5f, 4);
    for (auto part : SKIN_PARTS) {
        std::wstring f = BaseName(Get(ini, L"skin", part));
        if (f.empty()) continue;
        SkinImg s; s.file = f;
        std::wstring pn = part;
        ParseSides(Get(ini, L"skin", (pn + L"_slice").c_str()), s.s, 0, 1024);
        ParseSides(Get(ini, L"skin", (pn + L"_outset").c_str()), s.out, -40, 80);
        s.tile = ParseEnum(Get(ini, L"skin", (pn + L"_mode").c_str()), { L"stretch", L"tile" }, 0) == 1;
        s.edges = ParseEnum(Get(ini, L"skin", (pn + L"_edges").c_str()), { L"stretch", L"tile" }, 0) == 1;
        t.skin[part] = s;
    }
    t.preview = BaseName(Get(ini, L"theme", L"preview"));

    t.fontText = Split(Get(ini, L"fonts", L"text"));
    t.fontTitle = Split(Get(ini, L"fonts", L"title"));
    t.fontNum = Split(Get(ini, L"fonts", L"numbers"));
    for (auto& f : Split(Get(ini, L"fonts", L"files"))) { std::wstring b = BaseName(f); if (!b.empty()) t.fontFiles.push_back(b); }
    t.fontScale = ParseFloat(Get(ini, L"fonts", L"scale"), 1, 0.6f, 1.8f);
    t.titleSize = ParseFloat(Get(ini, L"fonts", L"title_size"), 12, 8, 28);
    t.labelSize = ParseFloat(Get(ini, L"fonts", L"label_size"), 11, 8, 28);
    t.bold = ParseEnum(Get(ini, L"fonts", L"bold"), { L"yes", L"no" }, 0) == 0;

    // decorations:  any_name = doodle:sun[:RRGGBB] | image:file.png , anchor , x , y , size
    for (auto& e : ini) {
        if (e.sec != L"decorations" || t.decos.size() >= 40) continue;
        auto p = Split(e.val);
        if (p.size() < 2) continue;
        Deco d;
        std::wstring what = p[0], lw = LowerS(what);
        if (lw.rfind(L"image:", 0) == 0) { d.image = true; d.what = BaseName(what.substr(6)); }
        else if (lw.rfind(L"doodle:", 0) == 0) {
            auto parts = Split(lw.substr(7), L':');
            if (parts.empty()) continue;
            d.what = parts[0];
            if (parts.size() > 1) d.hasColor = ParseColor(parts[1], d.color);
            if (DoodleAspect(d.what) <= 0) continue;
        } else continue;
        if (d.what.empty()) continue;
        d.anchor = -1;
        for (int a = 0; a < NANCHOR; a++) if (LowerS(p[1]) == ANCHORS[a]) d.anchor = a;
        if (d.anchor < 0) continue;
        d.x = p.size() > 2 ? ParseFloat(p[2], 0, -800, 800) : 0;
        d.y = p.size() > 3 ? ParseFloat(p[3], 0, -800, 800) : 0;
        d.size = p.size() > 4 ? ParseFloat(p[4], 24, 4, d.anchor >= A_BACK_TOP_LEFT ? 600.f : 200.f) : 24;
        d.opacity = p.size() > 5 ? ParseFloat(p[5], 100, 0, 100) / 100.f : 1.f;
        d.frames = p.size() > 6 ? (int)ParseFloat(p[6], 1, 1, 12) : 1;
        d.fps = p.size() > 7 ? ParseFloat(p[7], 0, 0, 20) : 0;
        t.decos.push_back(d);
    }
    return true;
}

// -----------------------------------------------------------------------------
// 3. Listing and switching themes
// -----------------------------------------------------------------------------
static std::wstring ThemesDir() { return AppDataDir() + L"\\themes"; }

void LoadThemes() {
    gThemes.clear();
    // built-in, compiled into the exe
    for (auto id : BUILTIN) {
        std::wstring dir = std::wstring(L"res:") + id;
        DWORD size = 0; const BYTE* data = BuiltinFile(dir, L"theme.litetheme", size);
        Theme t;
        if (!data || !FromIni(ParseIni(Decode(data, size)), t)) continue;
        t.builtin = true; t.id = id; t.dir = dir;
        gThemes.push_back(t);
    }
    // imported, one folder each
    std::vector<Theme> user;
    WIN32_FIND_DATAW fd; HANDLE f = FindFirstFileW((ThemesDir() + L"\\*").c_str(), &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
            std::wstring dir = ThemesDir() + L"\\" + fd.cFileName;
            std::vector<BYTE> b; Theme t;
            if (!ReadFileBytes(dir + L"\\theme.litetheme", b, 256 * 1024)) continue;
            if (!FromIni(ParseIni(Decode(b.data(), b.size())), t)) continue;
            t.id = std::wstring(L"user:") + fd.cFileName; t.dir = dir;
            user.push_back(t);
        } while (FindNextFileW(f, &fd));
        FindClose(f);
    }
    std::sort(user.begin(), user.end(), [](const Theme& a, const Theme& b) { return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; });
    gThemes.insert(gThemes.end(), user.begin(), user.end());
}
const Theme* FindTheme(const std::wstring& id) {
    for (auto& t : gThemes) if (t.id == id) return &t;
    return nullptr;
}
// Presets and "Every colour" belong to Soft. Every other theme, built-in or imported,
// is drawn as one picture and always keeps its own colours.
bool ColorsEditable() { return T.id == L"soft"; }

// Switches to a theme. applyColors = also replace the user's colours with the theme's
// (always done for themes whose colours can't be changed).
bool UseTheme(const std::wstring& id, bool applyColors) {
    const Theme* t = FindTheme(id);
    if (!t) t = FindTheme(L"soft");
    if (!t) return false;
    T = *t;
    cfg.theme = T.id;
    if (!ColorsEditable()) { applyColors = true; gColorSel = -1; gHexEdit = false; }
    if (applyColors) for (int i = 0; i < NCOL; i++) cfg.colors[i] = T.colors[i];
    ReleaseThemeImages();
    ApplyPalette();
    ApplyThemeFonts();
    return true;
}
std::wstring UpperIf(const std::wstring& s) {
    if (!T.upperLabels) return s;
    std::wstring u = s; for (auto& c : u) c = (wchar_t)towupper(c); return u;
}

// -----------------------------------------------------------------------------
// 4. Images (background, decorations, previews) — loaded once, kept while visible
// -----------------------------------------------------------------------------
static std::map<std::wstring, Bitmap*> gImages;
Bitmap* ThemeImage(const std::wstring& dir, const std::wstring& file) {
    if (dir.empty() || file.empty()) return nullptr;
    std::wstring path = dir + L"\\" + BaseName(file);
    auto it = gImages.find(path);
    if (it != gImages.end()) return it->second;
    Bitmap* b = nullptr;
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (IsBuiltinDir(dir)) {
        DWORD size = 0;
        if (const BYTE* data = BuiltinFile(dir, BaseName(file), size)) {
            IStream* s = new BytesStream(data, size);
            b = Bitmap::FromStream(s);      // the bitmap keeps its own reference to the stream
            s->Release();
        }
    }
    else if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a) && !a.nFileSizeHigh && a.nFileSizeLow <= 4u * 1024 * 1024)
        b = Bitmap::FromFile(path.c_str());
    if (b && (b->GetLastStatus() != Ok || b->GetWidth() > 2048 || b->GetHeight() > 2048)) { delete b; b = nullptr; }
    gImages[path] = b;
    return b;
}
void ReleaseThemeImages() { ReleaseCuts(); for (auto& kv : gImages) delete kv.second; gImages.clear(); }

// -----------------------------------------------------------------------------
// 5. Import / export / remove
// -----------------------------------------------------------------------------
static std::wstring SafeFolder(const std::wstring& name) {
    std::wstring r;
    for (wchar_t c : name) r += (iswalnum(c) || c == L' ' || c == L'-' || c == L'_') ? c : L'_';
    r = Trim(r);
    if (r.size() > 60) r.resize(60);
    return r.empty() ? L"theme" : r;
}
static bool AllowedAsset(const std::wstring& f) {
    std::wstring l = LowerS(f); size_t d = l.find_last_of(L'.');
    std::wstring ext = d == std::wstring::npos ? L"" : l.substr(d);
    return ext == L".ttf" || ext == L".otf" || ext == L".png" || ext == L".jpg" || ext == L".jpeg" || ext == L".bmp" || ext == L".gif";
}
static std::vector<std::wstring> Assets(const Theme& t) {
    std::vector<std::wstring> a = t.fontFiles;
    if (!t.bgImage.empty()) a.push_back(t.bgImage);
    if (!t.bgWide.empty()) a.push_back(t.bgWide);
    if (!t.preview.empty()) a.push_back(t.preview);
    for (auto& d : t.decos) if (d.image) a.push_back(d.what);
    for (auto& p : t.part.images) a.push_back(p);
    for (auto& kv : t.skin) if (std::find(a.begin(), a.end(), kv.second.file) == a.end()) a.push_back(kv.second.file);
    return a;
}
const SkinImg* Skin(const wchar_t* part) {
    if (T.skin.empty()) return nullptr;
    auto it = T.skin.find(part);
    return it == T.skin.end() ? nullptr : &it->second;
}
Bitmap* SkinBitmap(const wchar_t* part) {
    const SkinImg* s = Skin(part);
    return s ? ThemeImage(T.dir, s->file) : nullptr;
}
static std::wstring DirOf(const std::wstring& path) { size_t s = path.find_last_of(L"\\/"); return s == std::wstring::npos ? L"." : path.substr(0, s); }

bool ImportTheme(const std::wstring& file) {
    gThemeMsgErr = true;
    std::vector<BYTE> b; Theme t;
    if (!ReadFileBytes(file, b, 256 * 1024)) { gThemeMsg = L"Couldn't read that file."; return false; }
    if (!FromIni(ParseIni(Decode(b.data(), b.size())), t)) {
        gThemeMsg = L"Not a LiteMixer theme (it needs [theme] name = \u2026)."; return false;
    }
    std::wstring folder = SafeFolder(t.name), dir = ThemesDir() + L"\\" + folder;
    CreateDirectoryW(AppDataDir().c_str(), nullptr);
    CreateDirectoryW(ThemesDir().c_str(), nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    ReleaseThemeImages();      // unlock old copies of the files we may overwrite
    if (!CopyFileW(file.c_str(), (dir + L"\\theme.litetheme").c_str(), FALSE)) { gThemeMsg = L"Couldn't copy the theme."; return false; }
    int missing = 0, copied = 0;
    std::wstring src = DirOf(file);
    for (auto& a : Assets(t)) {
        WIN32_FILE_ATTRIBUTE_DATA at;
        std::wstring from = src + L"\\" + a;
        if (!AllowedAsset(a) || !GetFileAttributesExW(from.c_str(), GetFileExInfoStandard, &at) || at.nFileSizeHigh || at.nFileSizeLow > 8u * 1024 * 1024) { missing++; continue; }
        if (CopyFileW(from.c_str(), (dir + L"\\" + a).c_str(), FALSE)) copied++; else missing++;
    }
    LoadThemes();
    UseTheme(L"user:" + folder, true);
    SaveSettings();
    gThemeMsgErr = missing > 0;
    gThemeMsg = L"Imported \u201C" + t.name + L"\u201D";
    if (missing) gThemeMsg += L" \u00B7 " + std::to_wstring(missing) + (missing == 1 ? L" file is missing" : L" files are missing");
    return true;
}

// Writes the theme in use (with the user's current colours) as a .litetheme file,
// plus copies of its fonts/images next to it. A good starting point for a new theme.
bool ExportTheme(const std::wstring& file) {
    auto hex = [](DWORD c) { wchar_t b[8]; swprintf_s(b, L"%06X", c & 0xFFFFFF); return std::wstring(b); };
    auto num = [](float f) { wchar_t b[32]; swprintf_s(b, L"%g", f); return std::wstring(b); };
    auto join = [](const std::vector<std::wstring>& v) { std::wstring s; for (auto& x : v) { if (!s.empty()) s += L", "; s += x; } return s; };
    const wchar_t* surf[] = { L"soft", L"sketch", L"flat" };
    std::wstring s;
    s += L"; LiteMixer theme. Every option is explained in \"How to make a LiteMixer theme\".\r\n\r\n";
    s += L"[theme]\r\nname = " + T.name + L"\r\nauthor = " + T.author + L"\r\ndescription = " + T.desc + L"\r\nformat = 1\r\n";
    if (!T.preview.empty()) s += L"preview = " + T.preview + L"\r\n";
    s += L"\r\n[colors]\r\n";
    for (int i = 0; i < NCOL; i++) s += std::wstring(COLOR_KEYS[i]) + L" = " + hex(cfg.colors[i]) + L"\r\n";
    s += L"\r\n[style]\r\nsurface = " + std::wstring(surf[T.surface]) + L"\r\n";
    s += L"corners = " + num(T.corners) + L"\r\n";
    if (T.hasInk) s += L"ink = " + hex(T.ink) + L"\r\n";
    s += L"ink_width = " + num(T.inkWidth) + L"\r\nwobble = " + num(T.wobble) + L"\r\n";
    s += std::wstring(L"fill = ") + (T.fill == FILL_CRAYON ? L"crayon" : L"solid") + L"\r\n";
    s += std::wstring(L"knob = ") + (T.knob == KNOB_BALL ? L"ball" : L"soft") + L"\r\n";
    const wchar_t* swk[] = { L"soft", L"ball", L"smiley" };
    s += std::wstring(L"switch_knob = ") + swk[T.switchKnob] + L"\r\n";
    if (T.hasSwitchOn) s += L"switch_on = " + hex(T.switchOn) + L"\r\n";
    s += std::wstring(L"selection = ") + (T.selection == SEL_CIRCLE ? L"circle" : L"inset") + L"\r\n";
    if (T.hasHighlight) s += L"highlight = " + hex(T.highlight) + L"\r\n";
    if (!T.sectionColors.empty()) { std::vector<std::wstring> v; for (auto c : T.sectionColors) v.push_back(hex(c)); s += L"section_colors = " + join(v) + L"\r\n"; }
    s += std::wstring(L"labels = ") + (T.upperLabels ? L"upper" : L"normal") + L"\r\n";
    const wchar_t* pap[] = { L"plain", L"ruled", L"grid" };
    s += std::wstring(L"paper = ") + pap[T.paper] + L"\r\n";
    if (!T.bgImage.empty()) s += L"background_image = " + T.bgImage + L"\r\n";
    if (!T.bgWide.empty()) s += L"background_image_console = " + T.bgWide + L"\r\n";
    if (T.bgMode) s += std::wstring(L"background_mode = ") + (T.bgMode == 1 ? L"stretch" : L"cover") + L"\r\n";
    s += L"footer = " + num(T.footer) + L"\r\n";
    if (T.hasTitleColor) s += L"title_color = " + hex(T.titleColor) + L"\r\n";
    if (T.hasGlow) s += L"glow = " + hex(T.glow) + L"\r\nglow_size = " + num(T.glowSize) + L"\r\n";
    s += L"meter_thickness = " + num(T.meterH) + L"\r\nmeter_step = " + num(T.meterStep) + L"\r\n";
    s += L"meter_thickness_console = " + num(T.meterV) + L"\r\nmeter_step_console = " + num(T.meterStepV) + L"\r\n";
    if (T.shaped) {
        s += L"window_shape = frame\r\nframe_inner = " + num(T.inner[0]) + L", " + num(T.inner[1]) + L", " + num(T.inner[2]) + L", " + num(T.inner[3]) + L"\r\n";
    }
    if (T.sideTop >= 0) s += L"side_top = " + num(T.sideTop) + L"\r\n";
    if (T.sideBottom > 0) s += L"side_bottom = " + num(T.sideBottom) + L"\r\n";
    if (T.footerBehind) s += L"footer_behind = yes\r\n";
    if (T.titleH != 36) s += L"title_height = " + num(T.titleH) + L"\r\n";
    if (T.titleX != 14) s += L"title_x = " + num(T.titleX) + L"\r\n";
    if (T.titleCenter) s += L"title_align = center\r\n";
    if (T.titleY >= 0) s += L"title_y = " + num(T.titleY) + L"\r\n";
    if (T.btnW != 44) s += L"button_spacing = " + num(T.btnW) + L"\r\n";
    if (T.btnRight > 0) s += L"buttons_right = " + num(T.btnRight) + L"\r\n";
    if (T.btnY >= 0) s += L"buttons_y = " + num(T.btnY) + L"\r\n";
    if (T.backX != 20) s += L"back_x = " + num(T.backX) + L"\r\n";
    if (T.minH > 0) s += L"min_height = " + num(T.minH) + L"\r\n";
    if (T.side > 0) s += L"side_margin = " + num(T.side) + L"\r\n";
    if (T.header > 0) s += L"header = " + num(T.header) + L"\r\n";
    if (T.labelGap > 0) s += L"label_gap = " + num(T.labelGap) + L"\r\n";
    if (T.cardGap > 0) s += L"card_gap = " + num(T.cardGap) + L"\r\n";
    if (T.stripGap > 0) s += L"strip_gap = " + num(T.stripGap) + L"\r\n";
    if (T.meterFrames > 1) s += L"meter_frames = " + std::to_wstring(T.meterFrames) + L"\r\nmeter_fps = " + num(T.meterFps) + L"\r\n";
    if (T.part.images.empty() && T.part.free) s += L"\r\n[particles]\r\narea = window\r\n";
    if (!T.part.images.empty()) {
        const Particles& p = T.part; const wchar_t* fd[] = { L"none", L"path", L"twinkle" };
        s += L"\r\n[particles]\r\nimages = " + join(p.images) + L"\r\ncount = " + std::to_wstring(p.count) + L"\r\nsize = " + num(p.size)
           + L"\r\nspeed = " + num(p.speed) + L"\r\ndrift = " + num(p.drift) + L"\r\nsway = " + num(p.sway) + L"\r\nspin = " + (p.spin ? L"yes" : L"no")
           + L"\r\nopacity = " + num(p.opacity * 100) + L"\r\ncontent_opacity = " + num(p.content * 100) + L"\r\nfade = " + fd[p.fade] + L"\r\n" + (p.free ? L"area = window\r\n" : L"");
    }
    if (!T.skin.empty()) {
        s += L"\r\n[skin]\r\nscale = " + num(T.skinScale) + L"\r\n";
        for (auto& kv : T.skin) {
            s += kv.first + L" = " + kv.second.file + L"\r\n";
            auto four = [&](const float* v) { return num(v[0]) + L", " + num(v[1]) + L", " + num(v[2]) + L", " + num(v[3]); };
            const float* o = kv.second.out;
            if (kv.second.Sliced()) s += kv.first + L"_slice = " + four(kv.second.s) + L"\r\n";
            if (o[0] || o[1] || o[2] || o[3]) s += kv.first + L"_outset = " + four(o) + L"\r\n";
            if (kv.second.tile) s += kv.first + L"_mode = tile\r\n";
            if (kv.second.edges) s += kv.first + L"_edges = tile\r\n";
        }
    }
    s += L"\r\n[fonts]\r\ntext = " + join(T.fontText) + L"\r\ntitle = " + join(T.fontTitle) + L"\r\nnumbers = " + join(T.fontNum) + L"\r\n";
    if (!T.fontFiles.empty()) s += L"files = " + join(T.fontFiles) + L"\r\n";
    s += L"scale = " + num(T.fontScale) + L"\r\ntitle_size = " + num(T.titleSize) + L"\r\nlabel_size = " + num(T.labelSize) + L"\r\n";
    s += std::wstring(L"bold = ") + (T.bold ? L"yes" : L"no") + L"\r\n";
    s += L"\r\n[decorations]\r\n";
    int n = 1;
    for (auto& d : T.decos) {
        std::wstring what = d.image ? L"image:" + d.what : L"doodle:" + d.what + (d.hasColor ? L":" + hex(d.color) : L"");
        s += L"d" + std::to_wstring(n++) + L" = " + what + L", " + ANCHORS[d.anchor] + L", " + num(d.x) + L", " + num(d.y) + L", " + num(d.size)
           + (d.opacity < 1 || d.frames > 1 ? L", " + num(d.opacity * 100) : L"")
           + (d.frames > 1 ? L", " + std::to_wstring(d.frames) + (d.fps > 0 ? L", " + num(d.fps) : L"") : L"") + L"\r\n";
    }
    // write as UTF-8 with BOM (Notepad-friendly)
    int len = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string u(len, '\0'); WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), &u[0], len, nullptr, nullptr);
    u = "\xEF\xBB\xBF" + u;
    HANDLE f = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD w = 0;
    bool ok = f != INVALID_HANDLE_VALUE && WriteFile(f, u.data(), (DWORD)u.size(), &w, nullptr) && w == u.size();
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    if (!ok) { gThemeMsgErr = true; gThemeMsg = L"Couldn't save the theme there."; return false; }
    // its images and fonts, next to it
    for (auto& a : Assets(T)) {
        std::wstring to = DirOf(file) + L"\\" + a;
        if (!IsBuiltinDir(T.dir)) { CopyFileW((T.dir + L"\\" + a).c_str(), to.c_str(), FALSE); continue; }
        DWORD size = 0, put = 0; const BYTE* data = BuiltinFile(T.dir, a, size);
        HANDLE o = data ? CreateFileW(to.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr) : INVALID_HANDLE_VALUE;
        if (o != INVALID_HANDLE_VALUE) { WriteFile(o, data, size, &put, nullptr); CloseHandle(o); }
    }
    gThemeMsgErr = false;
    gThemeMsg = L"Saved " + BaseName(file);
    return true;
}

bool RemoveTheme(const std::wstring& id) {
    const Theme* t = FindTheme(id);
    if (!t || t->builtin || t->dir.empty()) return false;
    std::wstring dir = t->dir, name = t->name;
    ReleaseThemeImages();
    WIN32_FIND_DATAW fd; HANDLE f = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW((dir + L"\\" + fd.cFileName).c_str());
        while (FindNextFileW(f, &fd));
        FindClose(f);
    }
    RemoveDirectoryW(dir.c_str());
    bool wasCurrent = cfg.theme == id;
    LoadThemes();
    if (wasCurrent) UseTheme(L"soft", true);
    else UseTheme(cfg.theme, false);
    SaveSettings();
    gThemeMsgErr = false;
    gThemeMsg = L"Removed \u201C" + name + L"\u201D";
    return true;
}
