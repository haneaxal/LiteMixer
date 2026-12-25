// =============================================================================
//  draw.cpp — fonts and low-level drawing (shapes, shadows, text, icons)
// =============================================================================
//  Everything visible is drawn with GDI+ (Windows' built-in 2D library).
//  The soft "neumorphic" look of the design needs two effects GDI+ doesn't
//  have, so they are built here:
//    Raised()  a surface that sticks out: light shadow top-left, dark bottom-right
//    Inset()   a surface pressed in: dark inner edge top-left, light bottom-right
//
//  Contents
//    1. Fonts
//    2. Shapes: rounded rectangles, shadows, raised, inset
//    3. Text
//    4. Icons (drawn as lines on a 24x24 grid)
// =============================================================================
#include "app.h"

// -----------------------------------------------------------------------------
// 1. Fonts
// -----------------------------------------------------------------------------
//  The design uses Inter (text) and Space Mono (labels/numbers). If they are
//  not installed we fall back to Segoe UI and Cascadia Mono / Consolas.
//  Themes can name other fonts ([fonts] in a .litetheme) and bring .ttf/.otf
//  files of their own, which are loaded privately (never installed).
static PrivateFontCollection* gPfc;        // fonts folder next to the exe
static PrivateFontCollection* gThemePfc;   // the current theme's own font files
static std::wstring gThemePfcDir;
static FontFamily *gSans, *gMono, *gHead;  // text, labels/numbers, titles
Font *fTitle, *fLabel, *fBody, *fName, *fSub, *fVal, *fKey, *fBtn, *fChip, *fTab, *fHex, *fSmallMono;
Graphics* gMG;  // measuring
static HDC gMeasureDC;

static FontFamily* FindIn(PrivateFontCollection* pfc, const wchar_t* n) {
    if (!pfc) return nullptr;
    int cnt = pfc->GetFamilyCount();
    if (cnt <= 0) return nullptr;
    std::vector<FontFamily> fams(cnt); int found = 0;
    pfc->GetFamilies(cnt, fams.data(), &found);
    for (int i = 0; i < found; i++) {
        wchar_t nm[LF_FACESIZE] = {}; fams[i].GetFamilyName(nm);
        if (!_wcsicmp(nm, n)) return fams[i].Clone();
    }
    return nullptr;
}
// Returns the first font family in the list that exists
// (theme's files first, then the fonts folder, then installed fonts).
static FontFamily* PickFamily(const std::vector<std::wstring>& names) {
    for (auto& n : names) {
        if (FontFamily* f = FindIn(gThemePfc, n.c_str())) return f;
        if (FontFamily* f = FindIn(gPfc, n.c_str())) return f;
        FontFamily* f = new FontFamily(n.c_str());
        if (f->IsAvailable()) return f;
        delete f;
    }
    return FontFamily::GenericSansSerif()->Clone();
}
void InitFonts() {
    // Optional: drop Inter / Space Mono .ttf files into a "fonts" folder next to the exe.
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir = exe; dir = dir.substr(0, dir.find_last_of(L'\\')) + L"\\fonts\\";
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((dir + L"*.ttf").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        gPfc = new PrivateFontCollection();
        do gPfc->AddFontFile((dir + fd.cFileName).c_str()); while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    gMeasureDC = CreateCompatibleDC(nullptr);
    gMG = new Graphics(gMeasureDC);
    gMG->SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    ApplyThemeFonts();
}
// Picks the font families of the current theme (T). Call MakeFonts() after.
void ApplyThemeFonts() {
    if (gThemePfcDir != T.dir || !T.fontFiles.empty() != (gThemePfc != nullptr)) {
        delete gSans; delete gMono; delete gHead; gSans = gMono = gHead = nullptr;
        delete gThemePfc; gThemePfc = nullptr; gThemePfcDir = T.dir;
        if (!T.dir.empty() && !T.fontFiles.empty()) {
            gThemePfc = new PrivateFontCollection();
            for (auto& f : T.fontFiles) gThemePfc->AddFontFile((T.dir + L"\\" + f).c_str());
        }
    }
    delete gSans; delete gMono; delete gHead;
    std::vector<std::wstring> text = T.fontText, mono = T.fontNum, head = T.fontTitle;
    text.insert(text.end(), { L"Inter", L"Segoe UI" });
    mono.insert(mono.end(), { L"Space Mono", L"Cascadia Mono", L"Consolas" });
    if (head.empty()) head = mono; else head.insert(head.end(), { L"Segoe UI" });
    gSans = PickFamily(text); gMono = PickFamily(mono); gHead = PickFamily(head);
}
// Creates all fonts at the current DPI scale. Sizes are in design pixels.
void MakeFonts() {
    for (Font* f : { fTitle, fLabel, fBody, fName, fSub, fVal, fKey, fBtn, fChip, fTab, fHex, fSmallMono }) delete f;
    float k = T.fontScale;
    int B = T.bold ? FontStyleBold : FontStyleRegular;
    fTitle = new Font(gHead, Px(T.titleSize), B, UnitPixel);         // title bar "MIXER"
    fLabel = new Font(gHead, Px(T.labelSize), B, UnitPixel);         // section labels "APPS"
    fBody = new Font(gSans, Px(15 * k), FontStyleRegular, UnitPixel);    // settings row titles
    fName = new Font(gSans, Px(14 * k), FontStyleRegular, UnitPixel);    // channel names
    fSub = new Font(gSans, Px(13 * k), FontStyleRegular, UnitPixel);     // grey sub-lines
    fVal = new Font(gMono, Px(13 * k), B, UnitPixel);                    // "75%", hex codes
    fKey = new Font(gSans, Px(12 * k), B, UnitPixel);                    // keycaps, preset chips
    fBtn = new Font(gSans, Px(14 * k), B, UnitPixel);                    // buttons, links
    fChip = new Font(gMono, Px(10 * k), B, UnitPixel);                   // "MIDI" chip
    fTab = new Font(gSans, Px(14 * k), B, UnitPixel);                    // settings tabs
    fHex = new Font(gMono, Px(15 * k), B, UnitPixel);                    // hex input field
    fSmallMono = new Font(gMono, Px(11 * k), FontStyleRegular, UnitPixel); // RGB/HSB lines
}
float FH(Font* f) { return f->GetHeight(gMG); }

// -----------------------------------------------------------------------------
// 2. Shapes
// -----------------------------------------------------------------------------
void RoundPath(GraphicsPath& p, RectF r, float rad) {
    float d = std::min({ rad * 2, r.Width, r.Height });
    p.Reset();
    if (d < 1) { p.AddRectangle(r); return; }
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    p.CloseFigure();
}
void FillRound(Graphics& g, RectF r, float rad, const Brush& b) { GraphicsPath p; RoundPath(p, r, rad); g.FillPath(&b, &p); }
void FillRound(Graphics& g, RectF r, float rad, Color c) { SolidBrush b(c); FillRound(g, r, rad, b); }

// Fake blurred shadow (like CSS box-shadow): 7 see-through rounded rectangles,
// from big and faint to small, stacked on top of each other.
//   off = how far the shadow is shifted, blur = how soft it is.
void SoftShadow(Graphics& g, RectF r, float rad, float off, float blur, Color c, float strength) {
    const int N = 7;
    for (int i = 0; i < N; i++) {
        float t = (float)i / (N - 1);
        float grow = blur * 0.5f - blur * 0.9f * t;
        RectF q(r.X + off - grow, r.Y + off - grow, r.Width + 2 * grow, r.Height + 2 * grow);
        if (q.Width < 1 || q.Height < 1) continue;
        SolidBrush b(Color((BYTE)std::min(255.f, c.GetA() * 0.17f * strength), c.GetR(), c.GetG(), c.GetB()));
        FillRound(g, q, std::max(1.f, rad + grow), b);
    }
}
// A surface sticking out of the background (cards, buttons).
//  (Sketch/flat themes draw a pencil box or a flat panel instead — style.cpp.)
void Raised(Graphics& g, RectF r, float rad, float off, float blur, Color fill) {
    if (Styled()) {
        bool card = rad >= Px(14) && r.Height >= Px(56);      // big panels are cards, the rest buttons
        StyleBox(g, r, rad, fill.GetValue() == C_ACTIVE.GetValue() ? SF_BUTTON_HOT : card ? SF_CARD : SF_BUTTON);
        return;
    }
    SoftShadow(g, r, rad, -off, blur, C_HILITE);   // light, top-left
    SoftShadow(g, r, rad, off, blur, C_SH);        // dark, bottom-right
    FillRound(g, r, rad, fill);
}
// A surface pressed into the background (slider tracks, switches, inputs).
// Draws soft edges INSIDE the shape: dark at the top-left, light at the bottom-right.
void Inset(Graphics& g, RectF r, float rad, Color fill, float d) {
    if (Styled()) { StyleBox(g, r, rad, fill.GetValue() == C_ACTIVE.GetValue() ? SF_PRESSED : SF_FIELD); return; }
    GraphicsPath p; RoundPath(p, r, rad);
    SolidBrush b(fill); g.FillPath(&b, &p);
    Region old; g.GetClip(&old);
    g.SetClip(&p, CombineModeIntersect);           // only paint inside the shape
    for (int i = 0; i < 3; i++) {
        float o = d * (0.5f + 0.5f * i), w = d * (1.0f + 0.8f * i);
        BYTE a = (BYTE)(150 - 45 * i);
        { GraphicsPath q; RoundPath(q, RectF(r.X + o, r.Y + o, r.Width, r.Height), rad);
          Pen pn(Color(a, C_SH2.GetR(), C_SH2.GetG(), C_SH2.GetB()), w); g.DrawPath(&pn, &q); }
        { GraphicsPath q; RoundPath(q, RectF(r.X - o, r.Y - o, r.Width, r.Height), rad);
          Pen pn(Color((BYTE)std::min(255, a + 60), C_HILITE.GetR(), C_HILITE.GetG(), C_HILITE.GetB()), w); g.DrawPath(&pn, &q); }
    }
    g.SetClip(&old, CombineModeReplace);
}

// -----------------------------------------------------------------------------
// 3. Text
// -----------------------------------------------------------------------------
// Draws one line of text at (x, y) = top-left. Too long -> ends with "…".
//   maxW   maximum width (0 = unlimited)
//   right  x is the RIGHT edge     center  x is the CENTRE
void Text(Graphics* g, const std::wstring& s, Font* f, Color c, float x, float y, float maxW, bool right, bool center) {
    if (!g) return;
    SolidBrush b(c);
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
    sf.SetTrimming(StringTrimmingEllipsisCharacter);
    float w = maxW > 0 ? maxW : 10000.f;
    RectF r(x, y, w, FH(f) + 2);
    if (right) { r.X = x - w; sf.SetAlignment(StringAlignmentFar); }
    if (center) { r.X = x - w / 2; sf.SetAlignment(StringAlignmentCenter); }
    g->DrawString(s.c_str(), -1, f, r, &sf, &b);
}
// Width of a string in pixels.
float Measure(const std::wstring& s, Font* f) {
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces);
    RectF bb; gMG->MeasureString(s.c_str(), -1, f, PointF(0, 0), &sf, &bb);
    return bb.Width;
}
// Letter-spaced text (the design's uppercase Space Mono labels). Returns end x.
float Spaced(Graphics* g, const std::wstring& s, Font* f, Color c, float x, float y, float sp) {
    SolidBrush b(c);
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces);
    for (wchar_t ch : s) {
        wchar_t t[2] = { ch, 0 };
        RectF bb; gMG->MeasureString(t, 1, f, PointF(0, 0), &sf, &bb);
        if (g) g->DrawString(t, 1, f, PointF(x, y), &sf, &b);
        x += bb.Width + sp;
    }
    return x - sp;
}

// -----------------------------------------------------------------------------
// 4. Icons
// -----------------------------------------------------------------------------
// Draws icon `t` centred at (cx, cy), `s` pixels big. Coordinates inside are on
// a 24x24 grid (like most icon sets); P(x, y) converts them to screen pixels.
void DrawIcon(Graphics& g, int t, float cx, float cy, float s, Color c, float stroke) {
    if (!T.skin.empty()) {          // the theme may bring its own icon pictures
        static const wchar_t* PART[] = { L"icon_speaker", L"icon_speaker_off", L"icon_mic", L"icon_mic_off", nullptr, nullptr, L"icon_back",
                                         L"icon_close", L"icon_gear", nullptr, nullptr, L"icon_console", L"icon_list" };
        Bitmap* img = PART[t] ? SkinBitmap(PART[t]) : nullptr;
        if (img) {
            float b = t == IC_CLOSE ? s * 1.5f : s * 1.2f, a = (float)img->GetWidth() / img->GetHeight(), w = a >= 1 ? b : b * a, h = a >= 1 ? b / a : b;
            InterpolationMode im = g.GetInterpolationMode(); g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            g.DrawImage(img, RectF(cx - w / 2, cy - h / 2, w, h));
            g.SetInterpolationMode(im);
            return;
        }
    }
    float k = s / 24.f, ox = cx - s / 2, oy = cy - s / 2;
    auto P = [&](float x, float y) { return PointF(ox + x * k, oy + y * k); };
    Pen pen(c, std::max(1.2f, stroke * k));
    pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound); pen.SetLineJoin(LineJoinRound);
    SolidBrush br(c);
    switch (t) {
    case IC_SPK: case IC_SPK_OFF: {     // speaker, with sound waves or an X
        PointF pts[] = { P(11, 5), P(6, 9), P(2, 9), P(2, 15), P(6, 15), P(11, 19) };
        g.DrawPolygon(&pen, pts, 6);
        if (t == IC_SPK) {
            g.DrawArc(&pen, ox + 7 * k, oy + 7 * k, 10 * k, 10 * k, -45, 90);
            g.DrawArc(&pen, ox + 2 * k, oy + 2 * k, 20 * k, 20 * k, -45, 90);
        } else { g.DrawLine(&pen, P(16, 9), P(22, 15)); g.DrawLine(&pen, P(22, 9), P(16, 15)); }
        break;
    }
    case IC_MIC: case IC_MIC_OFF: {     // microphone, optionally crossed out
        GraphicsPath p; RoundPath(p, RectF(ox + 9 * k, oy + 3 * k, 6 * k, 11 * k), 3 * k); g.DrawPath(&pen, &p);
        g.DrawArc(&pen, ox + 5 * k, oy + 4 * k, 14 * k, 14 * k, 0, 180);
        g.DrawLine(&pen, P(12, 18), P(12, 21));
        if (t == IC_MIC_OFF) g.DrawLine(&pen, P(3, 3), P(21, 21));
        break;
    }
    case IC_CHEV_DOWN: { PointF p[] = { P(6, 9), P(12, 15), P(18, 9) }; g.DrawLines(&pen, p, 3); break; }
    case IC_CHEV_UP: { PointF p[] = { P(6, 15), P(12, 9), P(18, 15) }; g.DrawLines(&pen, p, 3); break; }
    case IC_CHEV_LEFT: { PointF p[] = { P(15, 6), P(9, 12), P(15, 18) }; g.DrawLines(&pen, p, 3); break; }
    case IC_CLOSE: g.DrawLine(&pen, P(2, 2), P(22, 22)); g.DrawLine(&pen, P(22, 2), P(2, 22)); break;
    case IC_GEAR: {
        g.DrawEllipse(&pen, ox + 9 * k, oy + 9 * k, 6 * k, 6 * k);
        g.DrawEllipse(&pen, ox + 5 * k, oy + 5 * k, 14 * k, 14 * k);
        for (int i = 0; i < 8; i++) {
            float a = i * 3.14159265f / 4;
            g.DrawLine(&pen, P(12 + 7 * cosf(a), 12 + 7 * sinf(a)), P(12 + 10 * cosf(a), 12 + 10 * sinf(a)));
        }
        break;
    }
    case IC_WARN: {
        PointF p[] = { P(12, 3), P(22, 21), P(2, 21) }; g.DrawPolygon(&pen, p, 3);
        g.DrawLine(&pen, P(12, 10), P(12, 15)); g.DrawLine(&pen, P(12, 18), P(12, 18.5f));
        break;
    }
    case IC_CHECK: { PointF p[] = { P(4, 12), P(9, 17), P(20, 6) }; g.DrawLines(&pen, p, 3); break; }
    case IC_FADERS_V: {  // vertical faders (console)
        float xs[3] = { 5, 12, 19 }, ks[3] = { 15, 8, 12 };
        for (int i = 0; i < 3; i++) {
            g.DrawLine(&pen, P(xs[i], 3), P(xs[i], 21));
            g.FillRectangle(&br, ox + (xs[i] - 3) * k, oy + (ks[i] - 1.6f) * k, 6 * k, 3.2f * k);
        }
        break;
    }
    case IC_FADERS_H: {  // horizontal sliders (list)
        float ys[3] = { 5, 12, 19 }, ks[3] = { 15, 8, 12 };
        for (int i = 0; i < 3; i++) {
            g.DrawLine(&pen, P(3, ys[i]), P(21, ys[i]));
            g.FillRectangle(&br, ox + (ks[i] - 1.6f) * k, oy + (ys[i] - 3) * k, 3.2f * k, 6 * k);
        }
        break;
    }
    }
}
