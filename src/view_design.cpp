// =============================================================================
//  view_design.cpp — Settings > Design tab (colour editor)
// =============================================================================
//  Modelled on the "Colours" page of the Chat App design:
//      THEMES         cards for every theme (built-in + imported), then
//                     Import theme… / Export… / Remove (theme.cpp does the work)
//      PRESETS        Light / Dark / Ocean / Forest chips (colours only)
//      EVERY COLOUR   list of the 8 colours; click one to open the editor:
//                       - colour wheel  (angle = hue, distance from centre = saturation)
//                       - BRIGHTNESS slider
//                       - hex field (click, type 6 digits, Enter)
//                       - RGB / HSB values and a readability (contrast) check
//      Reset all      back to the current theme's own colours
//  Presets, colours and Reset are only there for the Soft theme (ColorsEditable);
//  every other theme shows a line saying where colours can be changed.
//
//  The editing state (gColorSel, gHue, gSat, gVal, ...) lives in window.cpp;
//  dragging and typing are handled in input.cpp.
// =============================================================================
#include "app.h"

// -----------------------------------------------------------------------------
// Colour wheel picture
// -----------------------------------------------------------------------------
// Drawing the wheel pixel by pixel is slow, so it is made once per size and kept.
static Bitmap* gWheelBmp; static int gWheelD = 0;
static Bitmap* WheelBitmap(int d) {
    if (gWheelBmp && gWheelD == d) return gWheelBmp;
    delete gWheelBmp;
    gWheelBmp = new Bitmap(d, d, PixelFormat32bppARGB); gWheelD = d;
    BitmapData bd; Rect r(0, 0, d, d);
    gWheelBmp->LockBits(&r, ImageLockModeWrite, PixelFormat32bppARGB, &bd);
    float R = d / 2.f;
    for (int y = 0; y < d; y++) {
        DWORD* row = (DWORD*)((BYTE*)bd.Scan0 + y * bd.Stride);
        for (int x = 0; x < d; x++) {
            float dx = x + 0.5f - R, dy = y + 0.5f - R, dist = sqrtf(dx * dx + dy * dy);
            float a = dist <= R - 1 ? 1.f : dist < R ? (R - dist) : 0.f;          // smooth edge
            float hue = fmodf(atan2f(dy, dx) * 57.2957795f + 450.f, 360.f);   // red at the top, like the design
            DWORD rgb = FromHSV(hue, std::min(1.f, dist / R), 1.f);
            row[x] = ((DWORD)(a * 255) << 24) | rgb;
        }
    }
    gWheelBmp->UnlockBits(&bd);
    return gWheelBmp;
}
void ReleaseWheelBitmap() { delete gWheelBmp; gWheelBmp = nullptr; gWheelD = 0; }

// -----------------------------------------------------------------------------
// Selection helpers
// -----------------------------------------------------------------------------
// Clicking a colour row opens its editor; clicking it again closes it.
void SelectColor(int i) {
    if (gColorSel == i) { gColorSel = -1; return; }
    gColorSel = i; gHexEdit = false;
    ToHSV(RGBc(cfg.colors[i]), gHue, gSat, gVal);
}
// Changes the selected colour and recolours the whole app immediately.
void SetSelColor(DWORD rgb) {
    if (gColorSel < 0) return;
    cfg.colors[gColorSel] = rgb & 0xFFFFFF;
    ApplyPalette();
}
// Which preset matches the current colours exactly (-1 = custom).
static int CurrentPreset() {
    for (int p = 0; p < NPRESET; p++) {
        bool eq = true; for (int i = 0; i < NCOL; i++) if (cfg.colors[i] != PRESETS[p][i]) { eq = false; break; }
        if (eq) return p;
    }
    return -1;
}

// -----------------------------------------------------------------------------
// Drawing
// -----------------------------------------------------------------------------
static float PresetChips(Graphics* g, float x, float y, float w) {
    float h = Px(32), cx = x; int cur = CurrentPreset();
    for (int p = 0; p < NPRESET; p++) {
        float cw = Measure(PRESET_NAMES[p], fKey) + Px(28 + 16);
        RectF r(cx, y, cw, h);
        AddHit(r.X, r.Y, r.Width, r.Height, H_PRESET, p);
        if (g) {
            if (p == cur) Inset(*g, r, h / 2, C_INSET, Px(2));
            else Raised(*g, r, h / 2, Px(3), Px(7), IsHover(H_PRESET, p) ? C_ACTIVE : C_BG);
            // tiny swatch pair: background + accent
            float sr = Px(6), sx = r.X + Px(14), sy = r.Y + h / 2;
            SolidBrush b1(RGBc(PRESETS[p][0])), b2(RGBc(PRESETS[p][2]));
            Pen ring(C_SH2, 1);
            g->FillEllipse(&b1, sx - sr, sy - sr, 2 * sr, 2 * sr); g->DrawEllipse(&ring, sx - sr, sy - sr, 2 * sr, 2 * sr);
            g->FillEllipse(&b2, sx + Px(5) - sr * 0.7f, sy - sr * 0.7f, 1.4f * sr, 1.4f * sr);
            Text(g, PRESET_NAMES[p], fKey, p == cur ? C_ACCENT : C_TEXT2, r.X + Px(30), sy - FH(fKey) / 2);
        }
        cx += cw + Px(8);
        if (cx > x + w) break;
    }
    return y + h;
}
// The editor that opens under the selected colour row.
// Also stores where the wheel and brightness slider are (gWheelCx..., gBrX0/1)
// so input.cpp can turn mouse positions into hue/saturation/brightness.
static float ColorEditor(Graphics* g, float x, float y, float w) {
    Color cur = RGBc(cfg.colors[gColorSel]);

    // --- Colour wheel inside a raised ring ---
    float d = std::min(w - Px(56), Px(210)), ring = d + Px(28);
    float cx = x + w / 2, cy = y + Px(14) + ring / 2;
    gWheelCx = cx; gWheelCy = cy; gWheelR = d / 2;
    AddHit(cx - d / 2, cy - d / 2, d, d, H_WHEEL);
    if (g) {
        if (!Styled()) Raised(*g, RectF(cx - ring / 2, cy - ring / 2, ring, ring), ring / 2, Px(7), Px(16), C_BG);
        else if (Sketch()) SketchRound(*g, RectF(cx - d / 2 - Px(6), cy - d / 2 - Px(6), d + Px(12), d + Px(12)), d, Ink(220), 0, 77);
        g->DrawImage(WheelBitmap((int)d), cx - d / 2, cy - d / 2, d, d);
        if (Sketch()) {   // crayon look: hatch over the wheel in the paper colour
            GraphicsPath wp; wp.AddEllipse(cx - d / 2, cy - d / 2, d, d);
            Region old; g->GetClip(&old); g->SetClip(&wp, CombineModeIntersect);
            Pen hp(Color(70, C_BG.GetR(), C_BG.GetG(), C_BG.GetB()), Px(1.2f));
            for (float t = -d; t < d; t += Px(3.5f)) g->DrawLine(&hp, cx - d / 2 + t, cy + d / 2, cx - d / 2 + t + d, cy - d / 2);
            g->SetClip(&old, CombineModeReplace);
        }
        // soft inner edge
        Pen edge(Color(70, C_SH2.GetR(), C_SH2.GetG(), C_SH2.GetB()), Px(3));
        g->DrawEllipse(&edge, cx - d / 2 + Px(1), cy - d / 2 + Px(1), d - Px(2), d - Px(2));
        // marker: white ring filled with the full-brightness colour (hue 0 = top, so -90°)
        float a = (gHue - 90.f) / 57.2957795f, mx = cx + cosf(a) * gSat * d / 2, my = cy + sinf(a) * gSat * d / 2, mr = Px(13);
        RectF mk(mx - mr, my - mr, 2 * mr, 2 * mr);
        SoftShadow(*g, mk, mr, 0, Px(6), Color(255, 0, 0, 0), 0.6f);
        SolidBrush wb(C_WHITE); g->FillEllipse(&wb, mk);
        SolidBrush cb(RGBc(FromHSV(gHue, gSat, 1.f))); g->FillEllipse(&cb, mx - mr + Px(4), my - mr + Px(4), 2 * mr - Px(8), 2 * mr - Px(8));
    }
    y = cy + ring / 2 + Px(18);

    // --- Brightness slider (black -> colour) ---
    float lx = x + Px(6);
    float lend = SmallLabel(g, L"Brightness", lx, y + Px(12) - FH(fLabel) / 2, C_MUTED);
    float tx = lend + Px(12), tw = x + w - Px(52) - tx;
    gBrX0 = tx + Px(11); gBrX1 = tx + tw - Px(11);
    AddHit(tx, y, tw, Px(24), H_BRIGHT);
    if (g) {
        RectF tr(tx, y + Px(5), tw, Px(14));
        LinearGradientBrush lb(PointF(tx - 1, 0), PointF(tx + tw + 1, 0), Color(255, 0, 0, 0), RGBc(FromHSV(gHue, gSat, 1.f)));
        FillRound(*g, tr, Px(7), lb);
        GraphicsPath gp; RoundPath(gp, tr, Px(7)); Pen ip(Color(60, 0, 0, 0), 1); g->DrawPath(&ip, &gp);
        float kx = gBrX0 + (gBrX1 - gBrX0) * gVal;
        if (!Styled()) Knob(*g, RectF(kx - Px(11), y + Px(1), Px(22), Px(22)), Px(11));
        else StyleKnob(*g, kx, y + Px(12), Px(11), true);
        Text(g, std::to_wstring((int)lroundf(gVal * 100)) + L"%", fVal, C_TEXT, x + w - Px(4), y + Px(12) - FH(fVal) / 2, Px(50), true);
    }
    y += Px(24) + Px(16);

    // --- Hex field (left) + RGB / HSB values (right) ---
    float fh = Px(44), fw = w * 0.52f;
    RectF hf(x + Px(4), y, fw, fh);
    AddHit(hf.X, hf.Y, hf.Width, hf.Height, H_HEX);
    if (g) {
        Inset(*g, hf, Px(10), C_INSET, Px(2));
        if (gHexEdit) { GraphicsPath gp; RoundPath(gp, hf, Px(10)); Pen p(C_ACCENT, Px(1.5f)); g->DrawPath(&p, &gp); }
        SolidBrush sb(cur); g->FillEllipse(&sb, hf.X + Px(14), y + fh / 2 - Px(11), Px(22), Px(22));
        wchar_t hx[16]; swprintf_s(hx, L"#%06X", cfg.colors[gColorSel]);
        std::wstring s = gHexEdit ? L"#" + gHexBuf + L"_" : hx;       // "_" = typing cursor
        Text(g, s, fHex, gHexEdit ? C_ACCENT : C_TEXT, hf.X + Px(46), y + fh / 2 - FH(fHex) / 2, fw - Px(50));
        float h, sat, v; ToHSV(cur, h, sat, v);
        wchar_t l1[64], l2[64];
        swprintf_s(l1, L"RGB %d · %d · %d", cur.GetR(), cur.GetG(), cur.GetB());
        swprintf_s(l2, L"HSB %d° · %d%% · %d%%", (int)lroundf(h), (int)lroundf(sat * 100), (int)lroundf(v * 100));
        float lh = FH(fSmallMono);
        Text(g, l1, fSmallMono, C_MUTED, x + w - Px(4), y + fh / 2 - lh, w - fw - Px(12), true);
        Text(g, l2, fSmallMono, C_MUTED, x + w - Px(4), y + fh / 2 + Px(1), w - fw - Px(12), true);
    }
    y += fh + Px(12);

    // --- Contrast check ---
    // Background/Panels are checked against the text colour; the others against the background.
    if (g) {
        bool isBg = gColorSel <= 1;
        float ratio = isBg ? Contrast(cur, C_TEXT) : Contrast(cur, C_BG);
        wchar_t t[96];
        const wchar_t* grade = ratio >= 4.5f ? L"AA" : ratio >= 3.f ? L"AA large only" : L"low contrast";
        swprintf_s(t, L"%s · %.1f : 1 · %s", isBg ? L"Text on this colour" : L"On the background", ratio, grade);
        Color cc = ratio >= 4.5f ? C_GREEN : ratio >= 3.f ? C_WARN : C_ACCENT;
        DrawIcon(*g, ratio >= 3.f ? IC_CHECK : IC_WARN, x + Px(14), y + Px(10), Px(14), cc, 3.f);
        Text(g, t, fKey, cc, x + Px(28), y + Px(10) - FH(fKey) / 2, w - Px(32));
    }
    return y + Px(26);
}
// The 8 colour rows (swatch, name, hex). The editor is inserted under the selected one.
static float ColorRows(Graphics* g, float x, float y, float w) {
    float rx = x + Px(8), rw = w - Px(16), rh = Px(46);
    y += Px(8);
    for (int i = 0; i < NCOL; i++) {
        AddHit(rx, y, rw, rh, H_COLORROW, i);
        bool sel = gColorSel == i;
        if (g) {
            RectF rr(rx, y, rw, rh);
            float sd = Px(26), sx = rx + Px(10), sy = y + (rh - sd) / 2;
            RectF sw(sx, sy, sd, sd);
            if (Styled()) {
                if (sel) StyleBox(*g, rr, -1, SF_SELECTED);
                else if (IsHover(H_COLORROW, i)) StyleBox(*g, rr, Px(10), SF_HOVER);
                StyleSwatch(*g, sw, RGBc(cfg.colors[i]));
            } else {
                if (sel) Inset(*g, rr, Px(10), C_ACTIVE, Px(2));
                else if (IsHover(H_COLORROW, i)) FillRound(*g, rr, Px(10), C_ACTIVE);
                SoftShadow(*g, sw, sd / 2, -Px(2), Px(5), C_HILITE);
                SoftShadow(*g, sw, sd / 2, Px(2), Px(5), C_SH2, 1.2f);
                SolidBrush b(RGBc(cfg.colors[i])); g->FillEllipse(&b, sw);
            }
            Text(g, COLOR_NAMES[i], fName, sel ? C_ACCENT : C_TEXT, rx + Px(48), y + rh / 2 - FH(fName) / 2, rw - Px(140));
            wchar_t hx[16]; swprintf_s(hx, L"#%06X", cfg.colors[i]);
            Text(g, hx, fVal, C_MUTED, rx + rw - Px(10), y + rh / 2 - FH(fVal) / 2, Px(90), true);
        }
        y += rh + Px(2);
        if (sel) y = ColorEditor(g, rx, y + Px(4), rw) + Px(6);
    }
    return y + Px(6);
}
// THEMES: a grid of cards (picture + name + author), then Import / Export / Remove.
static float ThemeCards(Graphics* g, float x, float y, float w) {
    float gap = Px(12), cw = (w - gap) / 2, th = Px(74), ch = th + Px(22) + FH(fBtn) + FH(fSub);
    for (size_t i = 0; i < gThemes.size(); i++) {
        const Theme& t = gThemes[i];
        float cx = x + (i % 2) * (cw + gap), cy = y + (i / 2) * (ch + gap);
        RectF r(cx, cy, cw, ch);
        bool cur = t.id == cfg.theme, hot = IsHover(H_THEME, (int)i);
        AddHit(r.X, r.Y, r.Width, r.Height, H_THEME, (int)i);
        if (!g) continue;
        if (!Styled()) {
            if (cur) Inset(*g, r, Px(14), C_INSET, Px(2));
            else Raised(*g, r, Px(14), Px(4), Px(10), hot ? C_ACTIVE : C_BG);
        } else if (Skin(L"tile")) DrawNine(*g, L"tile", r);
        else StyleBox(*g, r, Px(14), cur ? SF_CARD : hot ? SF_BUTTON_HOT : SF_CARD);
        RectF pic(r.X + Px(8), r.Y + Px(8), r.Width - Px(16), th);
        { GraphicsPath p; RoundPath(p, pic, Px(8)); Region old; g->GetClip(&old); g->SetClip(&p, CombineModeIntersect);
          ThemeThumb(*g, t, pic); g->SetClip(&old, CombineModeReplace); }
        float ty = pic.Y + pic.Height + Px(7);
        Text(g, t.name, fBtn, cur ? C_ACCENT : C_TEXT, r.X + Px(10), ty, r.Width - Px(20));
        std::wstring sub = cur ? L"In use" : t.builtin ? L"Built-in" : (t.author.empty() ? L"Imported" : L"by " + t.author);
        Text(g, sub, fSub, cur ? C_ACCENT : C_MUTED, r.X + Px(10), ty + FH(fBtn) + Px(1), r.Width - Px(20));
        if (cur && T.selection == SEL_CIRCLE) {   // circle the name, like a kid would
            float nw = std::min(r.Width - Px(24), Measure(t.name, fBtn));
            MarkerCircle(*g, RectF(r.X + Px(10), ty + Px(1), nw, FH(fBtn) - Px(2)), C_ACCENT, 31);
        }
        else if (cur && !Styled()) { GraphicsPath p; RoundPath(p, r, Px(14)); Pen pen(C_ACCENT, Px(2)); g->DrawPath(&pen, &p); }
        else if (cur) { GraphicsPath p; RoundPath(p, r, Px(14) * T.corners); Pen pen(C_ACCENT, Px(2)); g->DrawPath(&pen, &p); }
    }
    size_t rows = (gThemes.size() + 1) / 2;
    y += rows * ch + (rows ? rows - 1 : 0) * gap + Px(14);
    // buttons
    float bx = x;
    bx += GhostButton(g, L"Import theme…", bx, y, H_IMPORTTHEME) + Px(8);
    bx += GhostButton(g, L"Export…", bx, y, H_EXPORTTHEME) + Px(8);
    if (!T.builtin) GhostButton(g, L"Remove", bx, y, H_REMOVETHEME);
    y += Px(40);
    if (!gThemeMsg.empty()) {
        y += Px(8);
        const wchar_t* back = Skin(L"note") ? L"note" : L"plate";       // theme picture behind the message
        bool plate = Skin(back) != nullptr;
        if (g && plate) DrawNine(*g, back, RectF(x, y, w, Px(30)));
        if (plate) y += Px(6);
        if (g) {
            DrawIcon(*g, gThemeMsgErr ? IC_WARN : IC_CHECK, x + Px(10), y + Px(9), Px(14), gThemeMsgErr ? C_WARN : C_GREEN, 3.f);
            Text(g, gThemeMsg, fKey, gThemeMsgErr ? C_WARN : C_GREEN, x + Px(24), y + Px(9) - FH(fKey) / 2, w - Px(28));
        }
        y += Px(plate ? 24.f : 18.f);
    }
    return y;
}
// Only shown when the theme has something that moves (petals, flickering meters).
static float MotionRow(Graphics* g, float x, float y, float w) {
    return ToggleRow(g, x, y, w, L"Theme animation", L"Moves only while the mixer is open", cfg.animate, 4, false);
}
// Shown instead of PRESETS and EVERY COLOUR when the theme isn't Soft.
static float ColorsLockedRow(Graphics* g, float x, float y, float w) {
    if (g) {
        Text(g, L"This theme keeps its own colours", fBody, C_TEXT, x + Px(16), y + Px(12), w - Px(32));
        Text(g, L"Switch to Soft to change colours", fSub, C_MUTED, x + Px(16), y + Px(34), w - Px(32));
    }
    return y + Px(62);
}
float DrawDesign(Graphics* g, float x, float y, float w) {
    y = Section(g, L"THEMES", x, y);
    y = ThemeCards(g, x, y, w) + Px(24);
    if (ThemeMoves()) y = CardOf(g, x, y, w, MotionRow) + Px(24 + T.cardGap);
    if (!ColorsEditable()) return CardOf(g, x, y, w, ColorsLockedRow) + Px(10);
    y = Section(g, L"PRESETS", x, y);
    y = PresetChips(g, x + Px(2), y, w) + Px(22);
    y = Section(g, L"EVERY COLOUR", x, y);
    y = CardOf(g, x, y, w, ColorRows) + Px(20 + T.cardGap);
    GhostButton(g, L"Reset all", x, y, H_RESETCOLORS);
    return y + Px(40);
}
