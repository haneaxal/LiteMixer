// =============================================================================
//  widgets.cpp — reusable UI pieces (cards, sliders, buttons, switches...)
// =============================================================================
//  Each widget function does two jobs at once:
//    * draws itself (only when g != nullptr), and
//    * records its clickable area with AddHit(...), so mouse code can find it.
//  Functions returning a float return the y just BELOW what they drew, so
//  pages can stack widgets:  y = Widget(g, x, y, w);  y = Next(g, x, y, w); ...
//
//  Contents
//    1. Containers: Card, separator line, section label
//    2. Channel controls: sliders, mute button, value, level meters, icon
//    3. MIDI chips and learn outline
//    4. Settings controls: switch, radio list, segmented control, rows, button
// =============================================================================
#include "app.h"

// -----------------------------------------------------------------------------
// 1. Containers
// -----------------------------------------------------------------------------
// The raised rounded panel everything sits on.
void Card(Graphics* g, float x, float y, float w, float h) {
    if (!g) return;
    Raised(*g, RectF(x, y, w, h), Px(16), Px(6), Px(14), C_BG);
}
// Thin horizontal line between rows of a card.
void Sep(Graphics* g, float x, float y, float w) {
    if (!g) return;
    if (Skin(L"separator")) { DrawBar(*g, L"separator", RectF(x, y - 1, w, 2), false); return; }
    if (Sketch()) { SketchLine(*g, { x, y + 0.5f }, { x + w, y + 0.5f }, Ink(70), Px(1), (int)y); return; }
    Pen p(C_SEP, 1); g->DrawLine(&p, x, y + 0.5f, x + w, y + 0.5f);
}
// Small uppercase grey label above a card ("MASTER", "APPS", ...).
// Themes may colour each heading differently (section_colors) and skip the uppercase.
int gSectionIdx = 0;
float Section(Graphics* g, const wchar_t* label, float x, float y) {
    Color c = C_MUTED;
    if (!T.sectionColors.empty()) c = RGBc(T.sectionColors[gSectionIdx++ % T.sectionColors.size()]);
    std::wstring s = T.upperLabels ? std::wstring(label) : std::wstring(1, label[0]) + [&] {
        std::wstring r = label + 1; for (auto& ch : r) ch = (wchar_t)towlower(ch); return r; }();
    float ty = Soft() ? y : y + Px(10) - FH(fLabel) * 0.55f;   // big handwriting: keep it centred
    float sp = T.upperLabels ? Px(1.3f) : 0;
    if (g && Skin(L"section")) {        // plaque behind the heading, sized to the words
        float tw = Spaced(nullptr, s, fLabel, c, 0, 0, sp);
        DrawNine(*g, L"section", RectF(x + Px(4), ty, tw, FH(fLabel)));
    }
    GlowSpaced(g, s, fLabel, c, x + Px(4), ty, sp);
    return y + Px(24 + T.labelGap);
}
// A small label (used by the Design tab). Returns its end x.
float SmallLabel(Graphics* g, const std::wstring& s, float x, float y, Color c) {
    return Spaced(g, UpperIf(s), fLabel, c, x, y, T.upperLabels ? Px(1.3f) : 0);
}

// -----------------------------------------------------------------------------
// 2. Channel controls
// -----------------------------------------------------------------------------
// The slider handle: soft shadow + light-to-dark gradient.
void Knob(Graphics& g, RectF kb, float rad) {
    SoftShadow(g, kb, rad, -Px(1), Px(4), C_HILITE);
    SoftShadow(g, kb, rad, Px(2), Px(5), C_SH2, 1.3f);
    LinearGradientBrush gb(PointF(0, kb.Y - 1), PointF(0, kb.Y + kb.Height + 1), C_KNOB_T, C_KNOB_B);
    FillRound(g, kb, rad, gb);
}
// Horizontal volume slider (List layout).
// Stores the track ends in c->t0 / c->t1 so dragging can convert mouse x -> volume.
void Slider(Graphics* g, Channel* c, float x, float y, float w, float h) {
    float kr = Px(10), x0 = x + kr, x1 = x + w - kr, cy = y + h / 2;
    c->t0 = x0; c->t1 = x1; c->vert = false;
    AddHit(x, y, w, h, H_SLIDER, 0, c->key);
    if (!g) return;
    float th = Px(6);
    float v = c->ok ? c->vol : 0, fx = x0 + (x1 - x0) * v;
    if (Styled()) {                                 // sketch / flat / picture-skin themes
        StyleTrack(*g, RectF(x, cy - th / 2, w, th));
        if (c->ok) StyleFill(*g, RectF(x, cy - th / 2, fx - x, th), th / 2, c->mute ? C_OFF : C_FILL);
        StyleKnob(*g, fx, cy, kr, !(c->mute || !c->ok));
        return;
    }
    Inset(*g, RectF(x, cy - th / 2, w, th), th / 2, C_INSET, Px(1));          // track
    if (c->ok) FillRound(*g, RectF(x, cy - th / 2, fx - x, th), th / 2, c->mute ? C_OFF : C_FILL);  // filled part
    Knob(*g, RectF(fx - kr, cy - kr, 2 * kr, 2 * kr), kr);
    float dr = Px(3);
    SolidBrush db(c->mute || !c->ok ? C_MUTED : C_ACCENT);
    g->FillEllipse(&db, fx - dr, cy - dr, 2 * dr, 2 * dr);                    // dot on the knob
}
// Vertical fader (Console layout; the design's EQ-style thumbs).
// 0% is at the bottom (t0), 100% at the top (t1).
void SliderV(Graphics* g, Channel* c, float x, float y, float w, float h) {
    float kh = Px(18), kw = Px(30);
    float y0 = y + h - kh / 2, y1 = y + kh / 2;        // 0% at bottom, 100% at top
    c->t0 = y0; c->t1 = y1; c->vert = true;
    AddHit(x, y, w, h, H_SLIDER, 0, c->key);
    if (!g) return;
    float cx = x + w / 2, tw = Px(6);
    if (!Styled()) Inset(*g, RectF(cx - tw / 2, y, tw, h), tw / 2, C_INSET, Px(1));
    else StyleTrack(*g, RectF(cx - tw / 2, y, tw, h));
    // scale ticks (long ones at 0, 50 and 100%)
    Pen tp(Sketch() ? Ink(90) : C_SEP, 1);
    for (int i = 0; i <= 10; i++) {
        float ty = y0 + (y1 - y0) * i / 10.f, tl = i % 5 == 0 ? Px(7) : Px(4);
        g->DrawLine(&tp, cx - tw / 2 - Px(4) - tl, ty, cx - tw / 2 - Px(4), ty);
    }
    float v = c->ok ? c->vol : 0, ky = y0 + (y1 - y0) * v;
    if (Styled()) {
        if (c->ok) StyleFill(*g, RectF(cx - tw / 2, ky, tw, y + h - ky), tw / 2, c->mute ? C_OFF : C_FILL);
        StyleKnobV(*g, RectF(cx - kw / 2, ky - kh / 2, kw, kh), !(c->mute || !c->ok));
        return;
    }
    if (c->ok) FillRound(*g, RectF(cx - tw / 2, ky, tw, y + h - ky), tw / 2, c->mute ? C_OFF : C_FILL);
    Knob(*g, RectF(cx - kw / 2, ky - kh / 2, kw, kh), Px(5));
    SolidBrush lb(c->mute || !c->ok ? C_MUTED : C_ACCENT);
    g->FillRectangle(&lb, cx - Px(8), ky - Px(1), Px(16), Px(2));             // line on the thumb
}
// Square mute button: raised when on, pressed in (and red icon) when muted.
void MuteBtn(Graphics* g, Channel* c, float x, float y, float s) {
    AddHit(x, y, s, s, H_MUTE, 0, c->key);
    if (!g) return;
    RectF r(x, y, s, s); float rad = Px(10);
    if (c->mute) Inset(*g, r, rad, C_ACTIVE, Px(2));
    else Raised(*g, r, rad, Px(3), Px(7), IsHover(H_MUTE, 0, c->key) ? C_ACTIVE : C_BG);
    int t = c->kind == 1 ? (c->mute ? IC_MIC_OFF : IC_MIC) : (c->mute ? IC_SPK_OFF : IC_SPK);
    DrawIcon(*g, t, x + s / 2, y + s / 2, s * 0.52f, c->mute ? C_ACCENT : C_TEXT2);
}
// "75%" (or a dash if the channel has no volume control).
std::wstring ValueStr(Channel* c) { return c->ok ? std::to_wstring((int)lroundf(c->vol * 100)) + L"%" : L"—"; }
void ValueText(Graphics* g, Channel* c, float right, float cy) {
    if (!g) return;
    Text(g, ValueStr(c), fVal, c->mute ? C_MUTED : C_TEXT, right, cy - FH(fVal) / 2, Px(56), true);
}
// Level meters. Here we only draw the UNLIT segments and remember where they
// are (gMeters). The lit segments are painted 30x per second by PaintMeters()
// in window.cpp, without redrawing the rest of the window.
void Meter(Graphics* g, Channel* c, float x, float y, float w, float h) {
    MeterSlot m; m.key = c->key;
    float gap = Px(2);
    int n = std::max(8, (int)(w / Px(T.meterStep)));
    float sw = (w - gap * (n - 1)) / n;
    for (int i = 0; i < n; i++) {
        float sx = x + i * (sw + gap);
        m.segs.push_back({ (LONG)lroundf(sx), (LONG)lroundf(y), (LONG)lroundf(sx + sw), (LONG)lroundf(y + h) });
        if (g && !HasMeterBar(false)) { if (!Styled()) FillRound(*g, RectF(sx, y, sw, h), Px(2), C_OFF); else StyleMeterSeg(*g, RectF(sx, y, sw, h), false, C_GREEN); }
    }
    if (g && HasMeterBar(false)) StyleMeterBar(*g, RectF(x, y, w, h), false, false);
    gMeters.push_back(m);
}
void MeterV(Graphics* g, Channel* c, float x, float y, float w, float h) {   // vertical, fills upwards
    MeterSlot m; m.key = c->key; m.vert = true;
    float gap = Px(2);
    int n = std::max(10, (int)(h / Px(T.meterStepV)));
    float sh = (h - gap * (n - 1)) / n;
    for (int i = 0; i < n; i++) {
        float sy = y + h - (i + 1) * sh - i * gap;
        m.segs.push_back({ (LONG)lroundf(x), (LONG)lroundf(sy), (LONG)lroundf(x + w), (LONG)lroundf(sy + sh) });
        if (g && !HasMeterBar(true)) { if (!Styled()) FillRound(*g, RectF(x, sy, w, sh), Px(1.5f), C_OFF); else StyleMeterSeg(*g, RectF(x, sy, w, sh), false, C_GREEN); }
    }
    if (g && HasMeterBar(true)) StyleMeterBar(*g, RectF(x, y, w, h), true, false);
    gMeters.push_back(m);
}
// The channel's picture: the app's own icon, or a drawn speaker/mic/letter.
// App icons are drawn later with plain GDI (gIcons) because GDI+ draws them poorly.
void ChannelIcon(Graphics* g, Channel& c, float ix, float iy, float is) {
    HICON hi = c.kind == 2 && !c.system ? AppIcon(c.path) : nullptr;
    if (!g) return;
    if (hi) { gIcons.push_back({ hi, { (LONG)ix, (LONG)iy, (LONG)(ix + is), (LONG)(iy + is) } }); return; }
    Inset(*g, RectF(ix, iy, is, is), Px(8), C_INSET, Px(1.5f));
    if (c.kind == 1) DrawIcon(*g, IC_MIC, ix + is / 2, iy + is / 2, is * 0.6f, C_ACCENT);
    else if (c.kind == 0) DrawIcon(*g, IC_SPK, ix + is / 2, iy + is / 2, is * 0.6f, C_ACCENT);
    else if (c.system) DrawIcon(*g, IC_SPK, ix + is / 2, iy + is / 2, is * 0.6f, C_MUTED);
    else Text(g, c.name.substr(0, 1), fVal, C_TEXT2, ix + is / 2, iy + is / 2 - FH(fVal) / 2, is, false, true);
}

// -----------------------------------------------------------------------------
// 3. MIDI chips and learn outline
// -----------------------------------------------------------------------------
// Small outlined tag ("MIDI", "LEARN"). Returns its width. cy = vertical centre.
float Chip(Graphics* g, const wchar_t* label, float x, float cy) {
    float tw = Spaced(nullptr, label, fChip, C_ACCENT, 0, 0, Px(1));
    float w = tw + Px(12), h = Px(18);
    if (g) {
        RectF r(x, cy - h / 2, w, h);
        if (Sketch()) SketchBox(*g, r, C_ACCENT, Px(1.1f), (int)x, true);
        else {
            FillRound(*g, r, Px(6) * (Soft() ? 1 : T.corners), C_INSET);
            GraphicsPath gp; RoundPath(gp, r, Px(6) * (Soft() ? 1 : T.corners)); Pen p(C_ACCENT, 1); g->DrawPath(&p, &gp);
        }
        Spaced(g, label, fChip, C_ACCENT, x + Px(6), cy - FH(fChip) / 2, Px(1));
    }
    return w;
}
// Does this channel have any MIDI control bound to it?
bool HasMidi(const std::wstring& key) {
    auto it = cfg.maps.find(key);
    return it != cfg.maps.end() && (it->second.vol.type || it->second.mute.type);
}
// "MIDI" chip aligned to the RIGHT edge; returns the space it took (0 if none).
float MidiChip(Graphics* g, const std::wstring& key, float right, float cy) {
    if (!HasMidi(key)) return 0;
    float w = Chip(nullptr, L"MIDI", 0, 0);
    Chip(g, L"MIDI", right - w, cy);
    return w + Px(6);
}
// Red outline around the channel that is waiting for a MIDI control.
void LearnOutline(Graphics* g, const std::wstring& key, RectF r) {
    if (!g || gLearnKey != key) return;
    if (Sketch()) { SketchBox(*g, r, C_ACCENT, Px(2), 99); return; }
    GraphicsPath gp; RoundPath(gp, r, Px(14)); Pen p(C_ACCENT, Px(2)); g->DrawPath(&p, &gp);
}
std::wstring LearnHint() {
    return gLearnWhat == 0 ? L"Move a fader or knob…" : L"Press a button on your controller…";
}

// -----------------------------------------------------------------------------
// 4. Settings controls
// -----------------------------------------------------------------------------
// On/off switch (58 x 32). On = red glowing knob on the right.
void Switch(Graphics* g, float x, float y, bool on) {
    if (!g) return;
    if (Styled() || T.switchKnob != SWK_SOFT || T.hasSwitchOn) { StyleSwitch(*g, x, y, on); return; }
    RectF r(x, y, Px(58), Px(32));
    Inset(*g, r, Px(10), C_INSET, Px(2));
    RectF k(x + Px(on ? 30.f : 4.f), y + Px(4), Px(24), Px(24));
    if (on) {
        SoftShadow(*g, k, Px(7), 0, Px(8), C_ACCENT, 0.45f);
        LinearGradientBrush b(PointF(0, k.Y - 1), PointF(0, k.Y + k.Height + 1), C_ACCENT_HI, C_ACCENT);
        FillRound(*g, k, Px(7), b);
    } else {
        SoftShadow(*g, k, Px(7), Px(2), Px(5), C_SH2, 1.5f);
        LinearGradientBrush b(PointF(0, k.Y - 1), PointF(0, k.Y + k.Height + 1), C_KNOB_T, C_KNOB_B);
        FillRound(*g, k, Px(7), b);
    }
}
// List of radio-button rows (device pickers). `cur` = selected index, `kind` = hit kind.
float PickList(Graphics* g, float x, float y, float w, const std::vector<std::wstring>& names, int cur, int kind) {
    float hr = Px(44);
    for (size_t i = 0; i < names.size(); i++) {
        Sep(g, x + Px(16), y, w - Px(32));
        AddHit(x, y, w, hr, kind, (int)i);
        if (g) {
            float cx = x + Px(30), cy = y + hr / 2, r = Px(9);
            if (Styled()) {
                if (IsHover(kind, (int)i)) StyleBox(*g, RectF(x + Px(6), y + Px(4), w - Px(12), hr - Px(8)), Px(10), SF_HOVER);
                StyleRadio(*g, cx, cy, r, (int)i == cur);
            } else {
                if (IsHover(kind, (int)i)) FillRound(*g, RectF(x + Px(6), y + Px(4), w - Px(12), hr - Px(8)), Px(10), C_ACTIVE);
                Inset(*g, RectF(cx - r, cy - r, 2 * r, 2 * r), r, C_INSET, Px(1.5f));
                if ((int)i == cur) { SolidBrush b(C_ACCENT); g->FillEllipse(&b, cx - Px(4.5f), cy - Px(4.5f), Px(9), Px(9)); }
            }
            Text(g, names[i], fName, (int)i == cur ? C_ACCENT : C_TEXT, x + Px(52), cy - FH(fName) / 2, w - Px(68));
        }
        y += hr;
    }
    return y;
}
// Background of a clickable row: pressed in if its dropdown is open, tinted on hover.
void HoverRow(Graphics* g, int kind, int param, bool expanded, RectF r) {
    if (!g) return;
    if (Styled()) {
        if (expanded) StyleBox(*g, r, -1, SF_SELECTED);
        else if (IsHover(kind, param)) StyleBox(*g, r, Px(12), SF_HOVER);
        return;
    }
    if (expanded) Inset(*g, r, Px(12), C_ACTIVE, Px(2));
    else if (IsHover(kind, param)) FillRound(*g, r, Px(12), C_ACTIVE);
}
// Segmented control (the design's "Noise reduction: Off / Low / High").
float Segmented(Graphics* g, float x, float y, float w, const std::vector<std::wstring>& opts, int cur, int kind) {
    float h = Px(40);
    if (g) Inset(*g, RectF(x, y, w, h), Px(12), C_INSET, Px(2));
    float bw = (w - Px(8) - Px(4) * (opts.size() - 1)) / opts.size();
    for (size_t i = 0; i < opts.size(); i++) {
        RectF r(x + Px(4) + i * (bw + Px(4)), y + Px(4), bw, h - Px(8));
        AddHit(r.X, r.Y, r.Width, r.Height, kind, (int)i);
        if (!g) continue;
        if ((int)i == cur && T.selection == SEL_CIRCLE) {      // selected option circled with a marker
            float tw = std::min(r.Width - Px(8), Measure(opts[i], fBtn) + Px(10));
            MarkerCircle(*g, RectF(r.X + r.Width / 2 - tw / 2, r.Y + Px(5), tw, r.Height - Px(10)), C_ACCENT, (int)i * 7 + kind);
        } else if ((int)i == cur && Styled()) {
            StyleBox(*g, r, Px(9), SF_SELECTED);
        } else if ((int)i == cur) {        // selected option is raised
            SoftShadow(*g, r, Px(9), -Px(2), Px(5), C_HILITE);
            SoftShadow(*g, r, Px(9), Px(3), Px(7), C_SH2);
            LinearGradientBrush b(PointF(0, r.Y - 1), PointF(0, r.Y + r.Height + 1), C_KNOB_T, C_ACTIVE);
            FillRound(*g, r, Px(9), b);
        }
        Text(g, opts[i], fBtn, (int)i == cur ? C_ACCENT : (IsHover(kind, (int)i) ? C_TEXT : C_MUTED),
             r.X + r.Width / 2, r.Y + r.Height / 2 - FH(fBtn) / 2, r.Width, false, true);
    }
    return y + h;
}
// Settings row: title, grey description, switch on the right. `id` = which setting.
float ToggleRow(Graphics* g, float x, float y, float w, const wchar_t* title, const wchar_t* sub, bool on, int id, bool sep) {
    float h = Px(62);
    if (sep) Sep(g, x, y, w);
    AddHit(x, y, w, h, H_TOGGLE, id);
    if (g) {
        Text(g, title, fBody, C_TEXT, x + Px(16), y + Px(12), w - Px(100));
        Text(g, sub, fSub, C_MUTED, x + Px(16), y + Px(34), w - Px(100));
        Switch(g, x + w - Px(16) - Px(58), y + (h - Px(32)) / 2, on);
    }
    return y + h;
}
// Raised text button ("Quit LiteMixer", "Reset all"). Returns its width.
float GhostButton(Graphics* g, const wchar_t* label, float x, float y, int kind) {
    float bh = Px(40), bw = Measure(label, fBtn) + Px(36);
    AddHit(x, y, bw, bh, kind);
    if (g) {
        Raised(*g, RectF(x, y, bw, bh), Px(12), Px(4), Px(10), IsHover(kind) ? C_ACTIVE : C_BG);
        Text(g, label, fBtn, C_TEXT, x + Px(18), y + bh / 2 - FH(fBtn) / 2);
    }
    return bw;
}
