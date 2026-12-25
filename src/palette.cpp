// =============================================================================
//  palette.cpp — colours
// =============================================================================
//  The look comes from the "Chat App Settings" design: a soft, raised
//  (neumorphic) style. The user can edit 8 colours; all other colours used for
//  shadows, borders, knobs, etc. are calculated from those 8 in ApplyPalette().
//
//  Contents
//    1. Colour names and presets
//    2. Colour variables
//    3. Colour maths (mix, luminance, contrast, HSV)
//    4. ApplyPalette / CommitPalette
// =============================================================================
#include "app.h"

// -----------------------------------------------------------------------------
// 1. Colour names and presets (order = index in cfg.colors)
// -----------------------------------------------------------------------------
const wchar_t* COLOR_NAMES[NCOL] = { L"Background", L"Panels", L"Accent", L"Fills & sliders",
                                     L"Text", L"Muted text", L"Level meter", L"Warning" };
const wchar_t* PRESET_NAMES[NPRESET] = { L"Light", L"Dark", L"Ocean", L"Forest" };
const DWORD PRESETS[NPRESET][NCOL] = {
    //  Background Panels    Accent    Fills     Text      Muted     Meter     Warning
    { 0xE7ECF4, 0xE0E6F0, 0xD92B13, 0xF28B3C, 0x2C3850, 0x56627A, 0x178A46, 0xA85200 },  // Light (the design)
    { 0x272B34, 0x1F2229, 0xFF5A3D, 0xF28B3C, 0xE8ECF4, 0x9AA3B5, 0x2FBF71, 0xF0A04B },  // Dark
    { 0xE4EDF1, 0xDAE5EA, 0x0E7C86, 0x2BA6B3, 0x1F3440, 0x557080, 0x178A46, 0xA85200 },  // Ocean
    { 0xE9EDE4, 0xE1E7DA, 0x3F7D20, 0xC9A227, 0x2A3524, 0x5D6B55, 0x2F8F46, 0xA85200 },  // Forest
};

// -----------------------------------------------------------------------------
// 2. Colour variables (filled in by ApplyPalette)
// -----------------------------------------------------------------------------
Color C_BG, C_PANEL, C_ACCENT, C_FILL, C_TEXT, C_MUTED, C_GREEN, C_WARN;          // editable
Color C_LINE,       // title bar bottom line
      C_SEP,        // separator lines inside cards
      C_INSET,      // pressed-in surfaces (slider tracks, switch background)
      C_ACTIVE,     // hover / selected row
      C_SH, C_SH2,  // dark shadows (soft, stronger)
      C_OFF,        // unlit meter segments, muted slider fill
      C_HILITE,     // light "shadow" on the top-left of raised things
      C_ACCENT_HI,  // lighter accent (gradients, link hover)
      C_TEXT2,      // between text and muted text
      C_WARN_BG, C_WARN_TX,     // warning strip
      C_KNOB_T, C_KNOB_B,       // knob gradient top/bottom
      C_HOVER_TB;   // title bar button hover
HBRUSH gBrGreen, gBrFill, gBrAccent;

// -----------------------------------------------------------------------------
// 3. Colour maths
// -----------------------------------------------------------------------------
Color RGBc(DWORD v) { return Color(255, (BYTE)((v >> 16) & 255), (BYTE)((v >> 8) & 255), (BYTE)(v & 255)); }

// Blend from a to b. t = 0 gives a, t = 1 gives b.
Color Mix(Color a, Color b, float t) {
    auto m = [t](BYTE x, BYTE y) { return (BYTE)lroundf(x + (y - x) * t); };
    return Color(255, m(a.GetR(), b.GetR()), m(a.GetG(), b.GetG()), m(a.GetB(), b.GetB()));
}

// How bright a colour looks to the eye (WCAG formula), 0 = black, 1 = white.
float Lum(Color c) {
    auto ch = [](BYTE v) { float s = v / 255.f; return s <= 0.03928f ? s / 12.92f : powf((s + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * ch(c.GetR()) + 0.7152f * ch(c.GetG()) + 0.0722f * ch(c.GetB());
}

// Readability of one colour on another. 4.5 or more is good for text.
float Contrast(Color a, Color b) {
    float x = Lum(a), y = Lum(b); if (x < y) std::swap(x, y); return (x + 0.05f) / (y + 0.05f);
}

// RGB <-> HSV (hue 0..360, saturation 0..1, value/brightness 0..1). Used by the colour wheel.
void ToHSV(Color c, float& h, float& s, float& v) {
    float r = c.GetR() / 255.f, g = c.GetG() / 255.f, b = c.GetB() / 255.f;
    float mx = std::max({ r, g, b }), mn = std::min({ r, g, b }), d = mx - mn;
    v = mx; s = mx > 0 ? d / mx : 0;
    if (d < 1e-6f) h = 0;
    else if (mx == r) h = fmodf((g - b) / d + 6.f, 6.f) * 60.f;
    else if (mx == g) h = ((b - r) / d + 2.f) * 60.f;
    else h = ((r - g) / d + 4.f) * 60.f;
}
DWORD FromHSV(float h, float s, float v) {
    h = fmodf(h + 360.f, 360.f);
    float c = v * s, x = c * (1 - fabsf(fmodf(h / 60.f, 2.f) - 1)), m = v - c, r = 0, g = 0, b = 0;
    switch ((int)(h / 60.f) % 6) {
    case 0: r = c; g = x; break; case 1: r = x; g = c; break; case 2: g = c; b = x; break;
    case 3: g = x; b = c; break; case 4: r = x; b = c; break; default: r = c; b = x; break;
    }
    auto q = [m](float f) { return (DWORD)lroundf((f + m) * 255.f); };
    return (q(r) << 16) | (q(g) << 8) | q(b);
}

// -----------------------------------------------------------------------------
// 4. Applying the palette
// -----------------------------------------------------------------------------
// Recomputes every colour from the 8 editable ones. Cheap: safe to call on every
// mouse move while the user drags the colour wheel.
void ApplyPalette() {
    const DWORD* c = cfg.colors;
    C_BG = RGBc(c[0]); C_PANEL = RGBc(c[1]); C_ACCENT = RGBc(c[2]); C_FILL = RGBc(c[3]);
    C_TEXT = RGBc(c[4]); C_MUTED = RGBc(c[5]); C_GREEN = RGBc(c[6]); C_WARN = RGBc(c[7]);

    // Light themes get bluish shadows (mixed with the text colour) and white highlights.
    // Dark themes get black shadows and a slightly lighter highlight.
    bool light = Lum(C_BG) > 0.3f;
    Color black(255, 0, 0, 0);
    Color shBase = light ? C_TEXT : black;
    C_HILITE = light ? C_WHITE : Mix(C_BG, C_WHITE, 0.09f);
    C_SEP = light ? Mix(C_BG, shBase, 0.12f) : Mix(C_BG, C_WHITE, 0.08f);
    C_LINE = light ? Mix(C_PANEL, shBase, 0.08f) : Mix(C_PANEL, C_WHITE, 0.07f);
    C_INSET = Mix(C_BG, shBase, light ? 0.055f : 0.16f);
    C_ACTIVE = Mix(C_BG, shBase, light ? 0.05f : 0.12f);
    C_SH = Mix(C_BG, shBase, light ? 0.17f : 0.42f);
    C_SH2 = Mix(C_BG, shBase, light ? 0.22f : 0.5f);
    C_OFF = light ? C_SH2 : Mix(C_BG, C_WHITE, 0.14f);
    C_HOVER_TB = light ? Mix(C_PANEL, shBase, 0.06f) : Mix(C_PANEL, C_WHITE, 0.06f);
    C_KNOB_T = light ? Mix(C_BG, C_WHITE, 0.6f) : Mix(C_BG, C_WHITE, 0.2f);
    C_KNOB_B = light ? Mix(C_BG, shBase, 0.08f) : Mix(C_BG, C_WHITE, 0.05f);
    C_ACCENT_HI = Mix(C_ACCENT, C_WHITE, 0.2f);
    C_WARN_BG = Mix(C_BG, C_ACCENT, 0.14f);
    C_WARN_TX = light ? Mix(C_ACCENT, C_TEXT, 0.25f) : Mix(C_ACCENT, C_WHITE, 0.35f);
    C_TEXT2 = Mix(C_TEXT, C_MUTED, 0.35f);

    // Meter brushes (meters are painted with plain GDI for speed)
    for (HBRUSH* b : { &gBrGreen, &gBrFill, &gBrAccent }) if (*b) DeleteObject(*b);
    gBrGreen = CreateSolidBrush(RGB(C_GREEN.GetR(), C_GREEN.GetG(), C_GREEN.GetB()));
    gBrFill = CreateSolidBrush(RGB(C_FILL.GetR(), C_FILL.GetG(), C_FILL.GetB()));
    gBrAccent = CreateSolidBrush(RGB(C_ACCENT.GetR(), C_ACCENT.GetG(), C_ACCENT.GetB()));
}

// Things too slow to redo on every mouse move: saves the settings, recolours the
// window border and rebuilds the tray/window icon (which uses the accent colour).
void CommitPalette() {
    SaveSettings();
    if (!gWnd) return;
    COLORREF border = T.shaped ? 0xFFFFFFFE /*DWMWA_COLOR_NONE*/ : RGB(C_LINE.GetR(), C_LINE.GetG(), C_LINE.GetB());
    DwmSetWindowAttribute(gWnd, 34 /*DWMWA_BORDER_COLOR*/, &border, sizeof border);
    UINT dpi = GetDpiForSystem();
    HICON ob = gIconBig, os = gIconSm;
    gIconBig = MakeIcon(GetSystemMetricsForDpi(SM_CXICON, dpi));
    gIconSm = MakeIcon(GetSystemMetricsForDpi(SM_CXSMICON, dpi));
    SendMessageW(gWnd, WM_SETICON, ICON_BIG, (LPARAM)gIconBig);
    SendMessageW(gWnd, WM_SETICON, ICON_SMALL, (LPARAM)gIconSm);
    gNid.hIcon = gIconSm; gNid.uFlags = NIF_ICON; Shell_NotifyIconW(NIM_MODIFY, &gNid);
    if (ob) DestroyIcon(ob);
    if (os) DestroyIcon(os);
}
