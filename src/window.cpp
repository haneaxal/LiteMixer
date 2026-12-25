// =============================================================================
//  window.cpp — UI state, rendering the window, sizing and placing it
// =============================================================================
//  How drawing works (the important idea of this app):
//
//    1. RenderAll() draws the WHOLE window into an off-screen picture (the
//       "cache"). It's only redone when something changes (gDirty = true).
//    2. WM_PAINT copies that picture to the screen (fast).
//    3. On top, PaintMeters() paints the lit level-meter segments. Meters
//       change 30x per second, so only they are repainted, not the window.
//
//  RenderAll(nullptr, ...) is a "dry run": nothing is drawn, but every size is
//  computed. Relayout() uses that to know how big the window must be.
//
//  Contents
//    1. Global UI state
//    2. Hit testing (what is under the mouse)
//    3. Title bar + RenderAll
//    4. Off-screen cache + level meters
//    5. Window size and position
//    6. Keeping audio data fresh
// =============================================================================
#include "app.h"

// -----------------------------------------------------------------------------
// 1. Global UI state
// -----------------------------------------------------------------------------
HINSTANCE gInst;
HWND gWnd;
float S = 1.f;                              // DPI scale (1 = 100%, 1.5 = 150% ...)

bool gVisible = false;                      // window shown?
bool gDirty = true;                         // cache must be redrawn
bool gMenuOpen = false;                     // a popup menu is open (don't auto-hide)
bool gCapturing = false;                    // waiting for the user to press a new hotkey
int gView = V_MIXER, gTab = 0;              // settings tabs: 0 General, 1 Audio, 2 Design
std::wstring gExpanded;                     // "out", "in", "midiin", "midiout"
std::vector<DevInfo> gPick;
std::vector<std::wstring> gMidiPick;        // [0] = None
std::wstring gLearnKey; int gLearnWhat = 0;
std::wstring gDragKey, gHotkeyErr;
int gDragKind = 0;                          // 0 none, 1 volume slider, 2 colour wheel, 3 brightness
int gScroll = 0, gMaxScroll = 0;            // vertical scroll (when taller than the screen)
int gScrollX = 0, gMaxScrollX = 0;          // horizontal scroll (console with many apps)
int gW = 392, gH = 400;                     // window size in pixels
float gContentH = 0, gContentW = 0;         // size of the content (from the last RenderAll)
DWORD gLastHide = 0;                        // when the window last hid (tray click debounce)
// Design tab
int gColorSel = -1;                         // colour being edited (-1 = none)
float gHue = 0, gSat = 0, gVal = 1;         // its HSV values
float gWheelCx, gWheelCy, gWheelR, gBrX0, gBrX1;   // where the wheel / brightness slider are
bool gHexEdit = false; std::wstring gHexBuf;       // typing in the hex field

// -----------------------------------------------------------------------------
// 2. Hit testing
// -----------------------------------------------------------------------------
std::vector<Hit> gHits;                     // clickable areas, rebuilt by every RenderAll
Hit gHover{ {}, H_NONE, 0, L"" };           // the area under the mouse (for hover effects)
std::vector<MeterSlot> gMeters;             // where the level meters are
std::vector<IconSlot> gIcons;               // app icons to draw with GDI
unsigned gMeterSig = 0;                     // fingerprint of the meters (repaint only on change)

void AddHit(float x, float y, float w, float h, int kind, int param, const std::wstring& key) {
    Hit t; t.rc = { (LONG)x, (LONG)y, (LONG)(x + w), (LONG)(y + h) }; t.kind = kind; t.param = param; t.key = key;
    gHits.push_back(t);
}
bool IsHover(int kind, int param, const std::wstring& key) {
    return gHover.kind == kind && gHover.param == param && gHover.key == key;
}
// Searches from the LAST added area, so a button inside a row wins over the row.
const Hit* HitAt(int x, int y) {
    for (size_t i = gHits.size(); i-- > 0;) { POINT p{ x, y }; if (PtInRect(&gHits[i].rc, p)) return &gHits[i]; }
    return nullptr;
}

// -----------------------------------------------------------------------------
// 3. Title bar + RenderAll
// -----------------------------------------------------------------------------
// 36px bar: [<] MIXER — SETTINGS ........ [layout] [gear] [x]
static void TitleBar(Graphics* g, float w) {
    float h = TitleH(), cyb = T.btnY >= 0 ? Px(T.btnY) : h / 2, cyt = T.titleY >= 0 ? Px(T.titleY) : h / 2;
    AddHit(0, 0, w, h, H_TITLE);
    if (g) {
        if (Skin(L"titlebar")) DrawNine(*g, L"titlebar", RectF(0, 0, w, h));   // theme picture
        else if (T.shaped) {}                                                  // part of the frame (header picture)
        else if (Sketch()) {    // no bar: a pencil line on the paper
            SketchLine(*g, { Px(8), h - Px(1.5f) }, { w - Px(8), h - Px(1.5f) }, Ink(150), Px(1.2f), 5);
        } else {
            SolidBrush b(C_PANEL); g->FillRectangle(&b, 0.f, 0.f, w, h);
            Pen p(C_LINE, 1); g->DrawLine(&p, 0.f, h - 0.5f, w, h - 0.5f);
        }
    }
    auto hover = [&](float hx, float hw) {
        if (Sketch()) StyleBox(*g, RectF(hx + Px(4), Px(5), hw - Px(8), h - Px(10)), Px(8), SF_HOVER);
        else { SolidBrush hb(C_HOVER_TB); g->FillRectangle(&hb, hx, 0.f, hw, h); }
    };
    // The theme's own picture for a title button. Without a "_hot" one, the normal one is brightened by a glow.
    auto pic = [&](const wchar_t* part, const wchar_t* hot, float cx, bool over) {
        if (!Skin(part)) return false;
        if (g) DrawSkinCentered(*g, over && Skin(hot) ? hot : part, cx, cyb);
        return true;
    };
    float x = Px(T.titleX);
    if (gView == V_SETTINGS) {      // back arrow
        float bcx = Px(T.backX), bw = Px(Skin(L"btn_back") ? T.btnW : 40);
        AddHit(bcx - bw / 2, 0, bw, h, H_BACK);
        if (!pic(L"btn_back", L"btn_back_hot", bcx, IsHover(H_BACK)) && g) {
            if (IsHover(H_BACK)) hover(bcx - bw / 2, bw);
            DrawIcon(*g, IC_CHEV_LEFT, bcx, cyb, Px(18), C_TEXT2);
        }
        x = std::max(x, bcx + bw / 2 + Px(2));
    }
    std::wstring title = UpperIf(gView == V_SETTINGS ? L"Mixer — Settings" : L"Mixer");
    Color tc = T.hasTitleColor ? RGBc(T.titleColor) : Sketch() ? C_ACCENT : C_MUTED;
    float titleEnd;
    if (Bitmap* lt = SkinBitmap(gView == V_SETTINGS ? L"title_settings" : L"title_mixer")) {     // the theme's own lettering
        float k = S / T.skinScale, lw = lt->GetWidth() * k, lh = lt->GetHeight() * k;
        if (T.titleCenter) x = (w - lw) / 2;
        if (g) { InterpolationMode im = g->GetInterpolationMode(); g->SetInterpolationMode(InterpolationModeHighQualityBicubic);
                 g->DrawImage(lt, RectF(roundf(x), roundf(cyt - lh / 2), lw, lh)); g->SetInterpolationMode(im); }
        titleEnd = x + lw;
    } else if (T.titleCenter && (x = (w - Spaced(nullptr, title, fTitle, tc, 0, 0, T.upperLabels ? Px(1) : 0)) / 2, false)) {}
    else titleEnd = GlowSpaced(g, title, fTitle, tc, x, cyt - FH(fTitle) / 2, T.upperLabels ? Px(1) : 0);
    float cell = Px(T.btnW);
    auto btn = [&](float bx, int kind, int icon, float size, float stroke, const wchar_t* part, const wchar_t* hot) {
        AddHit(bx, 0, cell, h, kind);
        if (pic(part, hot, bx + cell / 2, IsHover(kind)) || !g) return;
        if (IsHover(kind)) hover(bx, cell);
        DrawIcon(*g, icon, bx + cell / 2, cyb, size, C_TEXT2, stroke);
    };
    // Buttons from the right edge
    float bx = w - cell - Px(T.btnRight);
    btn(bx, H_CLOSE, IC_CLOSE, Px(12), 3.f, L"btn_close", L"btn_close_hot");
    if (gView == V_MIXER) {
        bx -= cell; btn(bx, H_GEAR, IC_GEAR, Px(17), 2.f, L"btn_settings", L"btn_settings_hot");
        // shows the layout you would switch TO
        bool toCon = cfg.layout == L_LIST;
        bx -= cell; btn(bx, H_LAYOUTBTN, toCon ? IC_FADERS_V : IC_FADERS_H, Px(17), 2.f, toCon ? L"btn_console" : L"btn_list", toCon ? L"btn_console_hot" : L"btn_list_hot");
    }
    if (g && !T.decos.empty()) {    // the theme's stickers in the title bar (between title and buttons)
        Region old; g->GetClip(&old);
        g->SetClip(RectF(titleEnd + Px(4), 0, std::max(0.f, bx - titleEnd - Px(4)), h));
        DrawDecos(*g, true, RectF(0, 0, w, h), titleEnd, bx);
        g->SetClip(&old, CombineModeReplace);
    }
}
// The area the content may use: below the title bar and, in themes with scenery,
// between the pillars and between the header and the footer.
static RECT ContentRect(float w, float h) {
    if (!Framed()) return { 0, (LONG)TitleH(), (LONG)w, (LONG)h };
    return { (LONG)Px(T.side), (LONG)Px(T.titleH + T.header), (LONG)(w - Px(T.side)), (LONG)(h - Px(T.footer)) };
}
// Draws the whole window (or, with g == nullptr, only measures it).
// Sets gContentW / gContentH and rebuilds gHits, gMeters, gIcons.
void RenderAll(Graphics* g, float w, float h) {
    gHits.clear(); gMeters.clear(); gIcons.clear();
    gSectionIdx = 0;
    float top = TitleH();
    if (g) {
        g->Clear(T.shaped ? Color(0, 0, 0, 0) : C_BG);
        DrawBackground(*g, w, h);                 // theme paper / picture (nothing for "soft")
        RECT c = ContentRect(w, h);               // content never covers the title bar or the scenery
        g->SetClip(RectF((float)c.left, (float)c.top, (float)(c.right - c.left), (float)(c.bottom - c.top)));
    }
    float side = Px(T.side), y0 = top + Px(16 + T.header) - gScroll, x = Px(18) + side, cw = w - Px(36) - 2 * side, y;
    if (gView == V_MIXER && cfg.layout == L_CONSOLE) {
        PointF e = DrawConsole(g, x - gScrollX, y0);
        gContentW = e.X - (x - gScrollX) + Px(36) + 2 * side;
        y = e.Y;
    } else {
        y = gView == V_MIXER ? DrawList(g, x, y0, cw) : DrawSettings(g, x, y0, cw);
        gContentW = w;
    }
    gContentH = (y - y0) + Px(16) + Px(18) + Px(T.header);
    if (T.footer > 0) {                           // strip at the bottom for the theme's footer stickers
        if (g && Framed()) { g->ResetClip(); }    // fixed scenery: stickers stay at the window's bottom edge
        if (g) DrawDecos(*g, false, Framed() ? RectF(Px(8), h - Px(T.footer), w - Px(16), Px(T.footer)) : RectF(Px(8), y + Px(10), (gView == V_MIXER && cfg.layout == L_CONSOLE ? std::max(w, gContentW) : w) - Px(16), Px(T.footer)), 0, 0);
        gContentH += Px(T.footer);
    }
    if (g) g->ResetClip();
    if (Framed()) {     // scenery on top of the content; what is under it can't be clicked
        if (g) { if (!T.shaped) g->SetClip(RectF(0, top, w, h - top)); DrawFrame(*g, w, h); g->ResetClip(); }
        RECT c = ContentRect(w, h);
        AddHit(0, top, w, c.top - top, H_NONE); AddHit(0, (float)c.bottom, w, h - c.bottom, H_NONE);
        AddHit(0, top, side, h - top, H_NONE); AddHit((float)c.right, top, side, h - top, H_NONE);
    } else if (g && !T.decos.empty()) DrawFrame(*g, w, h);      // only front stickers
    TitleBar(g, w);     // drawn last so it sits on top
}

// -----------------------------------------------------------------------------
// 4. Off-screen cache + level meters
// -----------------------------------------------------------------------------
static HDC gCacheDC; static HBITMAP gCacheBmp, gCacheOld; static int gCacheW, gCacheH;
// Themes that aren't "soft" draw meter segments with crayon/pencil, which is too
// slow for 30 fps. So a second picture (the "lit layer") holds the window with
// EVERY segment lit; PaintMeters copies just the lit segments from it.
// Themes with animated meters have one lit layer per frame.
static const int MAXLIT = 6;
static HDC gLitDC[MAXLIT]; static HBITMAP gLitBmp[MAXLIT], gLitOld[MAXLIT];
// Themes with particles are put together off-screen first (no flicker), then copied.
static HDC gFrameDC; static HBITMAP gFrameBmp, gFrameOld;
// Shaped windows: the pictures' pixels, and where the window is (partly) see-through.
static DWORD *gCacheBits, *gFrameBits;
struct Span { int at, len; };                    // run of pixels that are not fully solid
static std::vector<Span> gSpans;
HDC CacheDC() { return gCacheDC; }
HBITMAP CacheBitmap() { return gCacheBmp; }

static void FreeLit() {
    for (int i = 0; i < MAXLIT; i++)
        if (gLitDC[i]) { SelectObject(gLitDC[i], gLitOld[i]); DeleteObject(gLitBmp[i]); DeleteDC(gLitDC[i]); gLitDC[i] = nullptr; }
}
static void FreeFrame() {
    if (gFrameDC) { SelectObject(gFrameDC, gFrameOld); DeleteObject(gFrameBmp); DeleteDC(gFrameDC); gFrameDC = nullptr; }
    gFrameBits = nullptr;
}
// Frees the cache (when hidden, to save memory).
void FreeCache() {
    if (gCacheDC) { SelectObject(gCacheDC, gCacheOld); DeleteObject(gCacheBmp); DeleteDC(gCacheDC); gCacheDC = nullptr; }
    FreeLit(); FreeFrame();
    gCacheW = gCacheH = 0;
    ReleaseWheelBitmap();
    ReleaseThemeImages();
}
static RECT Bounds(const MeterSlot& m) { RECT r = m.segs.front(); for (auto& s : m.segs) UnionRect(&r, &r, &s); return r; }
// Builds the lit layer(s): a copy of the cache with every meter segment drawn lit.
static void RenderLit() {
    if (!Styled() || gMeters.empty()) { FreeLit(); return; }
    int frames = Animated() ? std::min(MAXLIT, T.meterFrames) : 1;
    for (int fr = 0; fr < MAXLIT; fr++) {
        if (fr >= frames) {
            if (gLitDC[fr]) { SelectObject(gLitDC[fr], gLitOld[fr]); DeleteObject(gLitBmp[fr]); DeleteDC(gLitDC[fr]); gLitDC[fr] = nullptr; }
            continue;
        }
        if (!gLitDC[fr]) {
            gLitDC[fr] = CreateCompatibleDC(gCacheDC);
            gLitBmp[fr] = CreateCompatibleBitmap(gCacheDC, gCacheW, gCacheH);
            gLitOld[fr] = (HBITMAP)SelectObject(gLitDC[fr], gLitBmp[fr]);
        }
        BitBlt(gLitDC[fr], 0, 0, gCacheW, gCacheH, gCacheDC, 0, 0, SRCCOPY);
        Graphics g(gLitDC[fr]);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        for (auto& m : gMeters) {
            int n = (int)m.segs.size();
            if (n && HasMeterBar(m.vert)) {      // one long picture
                RECT b = Bounds(m);
                StyleMeterBar(g, RectF((float)b.left, (float)b.top, (float)(b.right - b.left), (float)(b.bottom - b.top)), m.vert, true, fr);
                continue;
            }
            for (int i = 0; i < n; i++) {
                float f = (float)i / n; const RECT& rc = m.segs[i];
                RectF r((float)rc.left, (float)rc.top, (float)(rc.right - rc.left), (float)(rc.bottom - rc.top));
                if (!HasMeterSkin()) { SolidBrush bg(C_BG); g.FillRectangle(&bg, r.X - 1, r.Y - 1, r.Width + 2, r.Height + 2); }   // pictures draw over the "off" picture
                StyleMeterSeg(g, r, true, f < 0.72f ? C_GREEN : f < 0.88f ? C_FILL : C_ACCENT, fr + i);    // + i: neighbours flicker differently
            }
        }
    }
}
// Makes sure the cache exists and has the window's size.
void EnsureCache(int w, int h) {
    if (gCacheDC && w == gCacheW && h == gCacheH) return;
    if (gCacheDC) { SelectObject(gCacheDC, gCacheOld); DeleteObject(gCacheBmp); DeleteDC(gCacheDC); gCacheDC = nullptr; }
    FreeLit(); FreeFrame();
    gCacheDC = CreateCompatibleDC(nullptr);
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    gCacheBmp = CreateDIBSection(gCacheDC, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    gCacheBits = (DWORD*)bits;
    gCacheOld = (HBITMAP)SelectObject(gCacheDC, gCacheBmp);
    gCacheW = w; gCacheH = h; gDirty = true;
}
// Redraws the cache: GDI+ for everything, then app icons with plain GDI.
void RenderCache() {
    gSpans.clear();
    if (T.shaped) {     // draw with transparency, then remember which pixels are not solid
        {
            Bitmap b(gCacheW, gCacheH, gCacheW * 4, PixelFormat32bppPARGB, (BYTE*)gCacheBits);
            Graphics g(&b);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(PixelOffsetModeHalf);
            g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);      // ClearType needs a solid background
            RenderAll(&g, (float)gCacheW, (float)gCacheH);
        }
        int n = gCacheW * gCacheH;
        for (int i = 0; i < n;) {
            if ((gCacheBits[i] >> 24) == 255) { i++; continue; }
            int s = i; while (i < n && (gCacheBits[i] >> 24) != 255) i++;
            gSpans.push_back({ s, i - s });
        }
    } else {
        Graphics g(gCacheDC);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        RenderAll(&g, (float)gCacheW, (float)gCacheH);
    }
    int sv = SaveDC(gCacheDC);
    RECT cr = ContentRect((float)gCacheW, (float)gCacheH);
    IntersectClipRect(gCacheDC, cr.left, cr.top, cr.right, cr.bottom);
    for (auto& ic : gIcons)
        DrawIconEx(gCacheDC, ic.rc.left, ic.rc.top, ic.h, ic.rc.right - ic.rc.left, ic.rc.bottom - ic.rc.top, 0, nullptr, DI_NORMAL);
    RestoreDC(gCacheDC, sv);
    RenderLit();
    gDirty = false;
}
// How many of n segments to light for a level (0..1). Uses decibels from
// -54 dB to 0 dB, like real mixers, so quiet sounds still move the meter.
int MeterLit(float peak, int n) {
    if (peak <= 0.0001f) return 0;
    float db = 20.f * log10f(peak), t = (db + 54.f) / 54.f;
    t = std::min(1.f, std::max(0.f, t));
    return (int)(t * n + 0.5f);
}
// Paints lit segments: green up to 72%, orange up to 88%, then red.
void PaintMeters(HDC dc) {
    int sv = SaveDC(dc);
    RECT cr = ContentRect((float)gCacheW, (float)gCacheH);
    IntersectClipRect(dc, cr.left, cr.top, cr.right, cr.bottom);
    int layers = 0; while (layers < MAXLIT && gLitDC[layers]) layers++;
    HDC litDC = layers ? gLitDC[layers > 1 ? (int)(GetTickCount64() * T.meterFps / 1000) % layers : 0] : nullptr;
    SelectObject(dc, GetStockObject(NULL_PEN));
    int r = std::max(2, (int)(Px(4) * (Soft() ? 1 : T.corners)));
    for (auto& m : gMeters) {
        Channel* c = FindChan(m.key); if (!c) continue;
        int n = (int)m.segs.size(), lit = MeterLit(c->shown, n);
        if (litDC && lit > 0 && HasMeterBar(m.vert)) {      // long picture: uncover it up to the level
            RECT b = Bounds(m); const RECT& e = m.segs[lit - 1];
            if (m.vert) b.top = e.top; else b.right = e.right;
            BitBlt(dc, b.left, b.top, b.right - b.left, b.bottom - b.top, litDC, b.left, b.top, SRCCOPY);
            continue;
        }
        if (litDC) {        // hand-drawn theme: copy lit segments from the lit layer
            for (int i = 0; i < lit; i++) {
                const RECT& rc = m.segs[i];
                int p = std::max(1, (int)Px(1));   // a little margin for pencil overshoot
                BitBlt(dc, rc.left - p, rc.top - p, rc.right - rc.left + 2 * p, rc.bottom - rc.top + 2 * p, litDC, rc.left - p, rc.top - p, SRCCOPY);
            }
            continue;
        }
        for (int i = 0; i < lit; i++) {
            float f = (float)i / n;
            SelectObject(dc, f < 0.72f ? gBrGreen : f < 0.88f ? gBrFill : gBrAccent);
            const RECT& rc = m.segs[i];
            RoundRect(dc, rc.left, rc.top, rc.right + 1, rc.bottom + 1, r, r);
        }
    }
    RestoreDC(dc, sv);
}

// Puts one frame on the screen. Without particles: cache, then meters, straight to the window.
void PaintWindow(HDC dc, const RECT& rc) {
    bool parts = (!T.part.images.empty() && Animated()) || AnimDecos();
    HDC to = dc;
    if (parts) {
        if (!gFrameDC) {
            gFrameDC = CreateCompatibleDC(gCacheDC); gFrameBmp = CreateCompatibleBitmap(gCacheDC, gCacheW, gCacheH);
            gFrameOld = (HBITMAP)SelectObject(gFrameDC, gFrameBmp);
        }
        to = gFrameDC;
    } else FreeFrame();
    BitBlt(to, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, gCacheDC, rc.left, rc.top, SRCCOPY);
    PaintMeters(to);
    if (!parts) return;
    { Graphics g(gFrameDC); float t = (float)(GetTickCount64() % 3600000) / 1000.f;
      DrawAnimDecos(g, (float)gCacheW, (float)gCacheH, t);
      if (Animated()) DrawParticles(g, (float)gCacheW, (float)gCacheH, t); }
    BitBlt(dc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, gFrameDC, rc.left, rc.top, SRCCOPY);
}

// ---- Shaped windows (window_shape = frame) ----------------------------------
// Windows shows a picture with transparency directly (a "layered" window): the desktop is
// visible wherever the frame is not, and clicks there go to whatever is behind.
HDC ComposeFrame() {
    if (!gFrameDC || !gFrameBits) {
        FreeFrame();
        gFrameDC = CreateCompatibleDC(nullptr);
        BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = gCacheW; bi.bmiHeader.biHeight = -gCacheH;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        gFrameBmp = CreateDIBSection(gFrameDC, &bi, DIB_RGB_COLORS, (void**)&gFrameBits, nullptr, 0);
        gFrameOld = (HBITMAP)SelectObject(gFrameDC, gFrameBmp);
    }
    GdiFlush();
    memcpy(gFrameBits, gCacheBits, (size_t)gCacheW * gCacheH * 4);
    PaintMeters(gFrameDC);
    auto moving = [&](Graphics& g) {
        float t = gVisible ? (float)(GetTickCount64() % 3600000) / 1000.f : 7.f;
        DrawAnimDecos(g, (float)gCacheW, (float)gCacheH, t);
        if (Animated()) DrawParticles(g, (float)gCacheW, (float)gCacheH, t);
    };
    bool any = AnimDecos() || (!T.part.images.empty() && Animated());
    if (any && !T.part.free) { Graphics g(gFrameDC); moving(g); }
    GdiFlush();
    // plain GDI drawing loses the transparency value: solid everywhere...
    size_t n = (size_t)gCacheW * gCacheH; for (size_t i = 0; i < n; i++) gFrameBits[i] |= 0xFF000000;
    // ...except where the frame is see-through (this also keeps petals and sparks inside the frame)
    for (auto& s : gSpans) memcpy(gFrameBits + s.at, gCacheBits + s.at, (size_t)s.len * 4);
    // [particles] area = window: moving things may also float over the see-through parts
    if (any && T.part.free) {
        Bitmap b(gCacheW, gCacheH, gCacheW * 4, PixelFormat32bppPARGB, (BYTE*)gFrameBits);
        Graphics g(&b); moving(g);
    }
    return gFrameDC;
}
static bool gPresentQueued = false;
void Present() {
    gPresentQueued = false;
    if (!T.shaped || !gWnd) return;
    EnsureCache(std::max(1, gW), std::max(1, gH));
    if (gDirty) RenderCache();
    HDC src = ComposeFrame();
    POINT zero{ 0, 0 }; SIZE sz{ gCacheW, gCacheH };
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(gWnd, nullptr, nullptr, &sz, src, &zero, 0, &bf, ULW_ALPHA);
}
void Repaint(const RECT* rc) {
    if (!T.shaped) { InvalidateRect(gWnd, rc, FALSE); return; }
    if (!gPresentQueued) { gPresentQueued = true; PostMessageW(gWnd, WM_APP_PRESENT, 0, 0); }    // many requests = one frame
}
// Switches the window between normal and shaped when the theme changes.
static void ApplyShape() {
    LONG_PTR ex = GetWindowLongPtrW(gWnd, GWL_EXSTYLE); bool now = (ex & WS_EX_LAYERED) != 0;
    if (now == T.shaped) return;
    int corner = T.shaped ? 1 : 2;                                   // no round corners, border or shadow around a shape
    COLORREF line = T.shaped ? 0xFFFFFFFE : RGB(C_LINE.GetR(), C_LINE.GetG(), C_LINE.GetB());
    DwmSetWindowAttribute(gWnd, 33, &corner, sizeof corner);
    DwmSetWindowAttribute(gWnd, 34, &line, sizeof line);
    ULONG_PTR cs = GetClassLongPtrW(gWnd, GCL_STYLE);
    SetClassLongPtrW(gWnd, GCL_STYLE, T.shaped ? cs & ~(ULONG_PTR)CS_DROPSHADOW : cs | CS_DROPSHADOW);
    SetWindowLongPtrW(gWnd, GWL_EXSTYLE, T.shaped ? ex | WS_EX_LAYERED : ex & ~(LONG_PTR)WS_EX_LAYERED);
    FreeFrame();
}
// For snapshots: the finished frame as a PNG, see-through or on a grey "desktop".
bool SaveCache(const wchar_t* path, const CLSID* png, bool desk) {
    ComposeFrame();
    Bitmap b(gCacheW, gCacheH, gCacheW * 4, PixelFormat32bppPARGB, (BYTE*)gFrameBits);
    if (!desk) return b.Save(path, png, nullptr) == Ok;
    int m = 24; Bitmap o(gCacheW + 2 * m, gCacheH + 2 * m, PixelFormat32bppRGB); Graphics g(&o);
    g.Clear(Color(255, 122, 128, 136)); g.DrawImage(&b, m, m, gCacheW, gCacheH);
    return o.Save(path, png, nullptr) == Ok;
}

// -----------------------------------------------------------------------------
// 5. Window size and position
// -----------------------------------------------------------------------------
// Picks up the DPI of the monitor under the mouse and rebuilds fonts if it changed.
void ComputeScale() {
    POINT pt; GetCursorPos(&pt);
    UINT dx = 96, dy = 96;
    GetDpiForMonitor(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &dx, &dy);
    float s = dx / 96.f;
    if (s != S || !fBody) { S = s; MakeFonts(); }
    gW = (int)Px(WinW());
}
// Usable screen area (without the taskbar) of the monitor under the mouse or window.
static RECT WorkArea(bool fromCursor) {
    MONITORINFO mi{ sizeof mi };
    HMONITOR m;
    if (fromCursor) { POINT pt; GetCursorPos(&pt); m = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST); }
    else m = MonitorFromWindow(gWnd, MONITOR_DEFAULTTONEAREST);
    GetMonitorInfoW(m, &mi);
    return mi.rcWork;
}
int WindowH() { return std::max((int)ceilf(TitleH() + gContentH), (int)Px(T.minH)); }
// Resizes the window to fit its content (capped to the screen, then it scrolls).
//   reposition = true   place it fresh (bottom-right corner, or at the mouse)
//   reposition = false  keep it anchored where it is (bottom edge stays put)
void Relayout(bool reposition) {
    RECT wa = WorkArea(reposition);
    int m = (int)Px(12);
    // Width: fixed 392 for list/settings; console = as wide as its strips
    if (gView == V_MIXER && cfg.layout == L_CONSOLE) {
        int saved = gScrollX; gScrollX = 0;
        RenderAll(nullptr, 100000.f, 100000.f);
        gScrollX = saved;
        int cwid = (int)ceilf(gContentW), maxW = (wa.right - wa.left) - 2 * m;
        gW = std::min(cwid, maxW);
        gMaxScrollX = std::max(0, cwid - gW);
    } else { gW = (int)Px(WinW()); gMaxScrollX = 0; }
    gScrollX = std::min(std::max(0, gScrollX), gMaxScrollX);
    // Height: measure the content at that width
    RenderAll(nullptr, (float)gW, 100000.f);
    int total = WindowH();
    int maxH = (wa.bottom - wa.top) - 2 * m;
    gH = std::min(total, maxH);
    gMaxScroll = std::max(0, total - gH);
    gScroll = std::min(std::max(0, gScroll), gMaxScroll);
    // Position
    int x, y;
    if (reposition) {
        if (cfg.atMouse) { POINT pt; GetCursorPos(&pt); x = pt.x - gW / 2; y = pt.y - gH - m; }
        else { x = wa.right - gW - m; y = wa.bottom - gH - m; }
    } else {
        RECT r; GetWindowRect(gWnd, &r);
        x = cfg.atMouse ? (r.left + r.right) / 2 - gW / 2 : r.right - gW;
        y = r.bottom - gH;
    }
    // keep it fully on screen
    x = std::max((int)wa.left + m, std::min(x, (int)wa.right - gW - m));
    y = std::max((int)wa.top + m, std::min(y, (int)wa.bottom - gH - m));
    ApplyShape();
    SetWindowPos(gWnd, HWND_TOPMOST, x, y, gW, gH, SWP_NOACTIVATE);
    gDirty = true;
    if (T.shaped) Present();
    else InvalidateRect(gWnd, nullptr, FALSE);
}
// Asks for a full redraw (same size).
void Redraw() { gDirty = true; if (gVisible) Repaint(); }

// -----------------------------------------------------------------------------
// 6. Keeping audio data fresh
// -----------------------------------------------------------------------------
static std::vector<std::wstring> AppKeys() { std::vector<std::wstring> k; for (auto& a : A.apps) k.push_back(a.key + a.name); return k; }

// Reloads audio; resizes the window only if apps or devices actually changed.
void RefreshAndLayout() {
    auto before = AppKeys(); std::wstring o = A.out.devId + A.out.sub, i = A.in.devId + A.in.sub;
    Refresh();
    if (gVisible) {
        if (before != AppKeys() || o != A.out.devId + A.out.sub || i != A.in.devId + A.in.sub) Relayout(false);
        else Redraw();
    }
}
// Used by MIDI while the window may be hidden: loads audio if needed, and
// schedules releasing it again 5 s later (T_IDLE) if the window stays hidden.
void EnsureAudio() {
    if (!A.loaded || GetTickCount() - A.lastRefresh > 2000) RefreshAndLayout();
    if (!gVisible) SetTimer(gWnd, T_IDLE, 5000, nullptr);
}
