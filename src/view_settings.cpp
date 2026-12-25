// =============================================================================
//  view_settings.cpp — the Settings page (General and Audio tabs)
// =============================================================================
//  Layout of the page:
//      [ General | Audio | Design ]          <- Tabs()
//      General:  LAYOUT, SHORTCUT, BEHAVIOUR cards + Quit / Sound settings buttons
//      Audio:    OUTPUT, INPUT device pickers, MIDI CONTROLLER card
//      Design:   see view_design.cpp
//
//  Each "...Rows" function draws the inside of one card. CardOf() (app.h)
//  runs it twice: first to measure its height, then to draw it on a card.
// =============================================================================
#include "app.h"

// -----------------------------------------------------------------------------
// Hotkey text ("Ctrl + Alt + M")
// -----------------------------------------------------------------------------
static std::wstring KeyName(UINT vk) {
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::wstring(1, (wchar_t)vk);
    if (vk >= VK_F1 && vk <= VK_F24) return L"F" + std::to_wstring(vk - VK_F1 + 1);
    // Other keys: ask Windows for the name in the user's keyboard language.
    UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    switch (vk) { case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_PRIOR: case VK_NEXT:
                  case VK_END: case VK_HOME: case VK_INSERT: case VK_DELETE: case VK_DIVIDE: sc |= 0x100; }
    wchar_t b[64] = {};
    if (GetKeyNameTextW((LONG)(sc << 16), b, 64) > 0) return b;
    return L"Key " + std::to_wstring(vk);
}
static std::vector<std::wstring> KeyParts(UINT mods, UINT vk) {
    std::vector<std::wstring> r;
    if (mods & MOD_CONTROL) r.push_back(L"Ctrl");
    if (mods & MOD_ALT) r.push_back(L"Alt");
    if (mods & MOD_SHIFT) r.push_back(L"Shift");
    if (mods & MOD_WIN) r.push_back(L"Win");
    r.push_back(KeyName(vk));
    return r;
}
std::wstring KeyText(UINT mods, UINT vk) {
    std::wstring s; for (auto& p : KeyParts(mods, vk)) { if (!s.empty()) s += L" + "; s += p; } return s;
}

// -----------------------------------------------------------------------------
// Tabs
// -----------------------------------------------------------------------------
static float Tabs(Graphics* g, float x, float y, float w) {
    const wchar_t* names[3] = { L"General", L"Audio", L"Design" };
    float h = Px(40), tx = x;
    if (g && Skin(L"tabs")) DrawNine(*g, L"tabs", RectF(x, y, w, h));           // theme picture behind the whole row
    else if (g) { Pen p(C_LINE, 1); g->DrawLine(&p, x, y + h - 0.5f, x + w, y + h - 0.5f); }
    for (int i = 0; i < 3; i++) {
        float tw = Measure(names[i], fTab) + Px(32);
        AddHit(tx, y, tw, h, H_TAB, i);
        if (g) {
            bool a = gTab == i;
            Text(g, names[i], fTab, a ? C_TEXT : (IsHover(H_TAB, i) ? C_TEXT2 : C_MUTED), tx + Px(16), y + h / 2 - FH(fTab) / 2);
            if (a && Skin(L"tab")) {                    // theme picture behind / under the active tab
                DrawNine(*g, L"tab", RectF(tx, y, tw, h));
                Text(g, names[i], fTab, C_TEXT, tx + Px(16), y + h / 2 - FH(fTab) / 2);
            }
            else if (a && Sketch()) WavyLine(*g, tx + Px(8), tx + tw - Px(8), y + h - Px(3), C_ACCENT, Px(2));   // hand-drawn underline
            else if (a) { SolidBrush b(C_ACCENT); g->FillRectangle(&b, tx, y + h - Px(2), tw, Px(2)); }    // red underline
        }
        tx += tw + Px(4);
    }
    return y + h + Px(18);
}

// -----------------------------------------------------------------------------
// General tab
// -----------------------------------------------------------------------------
static float LayoutRows(Graphics* g, float x, float y, float w) {
    if (g) {
        Text(g, L"Mixer layout", fBody, C_TEXT, x + Px(16), y + Px(12), w - Px(32));
        Text(g, L"Rows with sliders, or a console with faders", fSub, C_MUTED, x + Px(16), y + Px(34), w - Px(32));
    }
    y += Px(60);
    y = Segmented(g, x + Px(14), y, w - Px(28), { L"List", L"Console" }, cfg.layout, H_LAYOUTSEG);
    return y + Px(14);
}
// "Pop up with shortcut" switch + "Key bind  [Ctrl][Alt][M]  Change" + error strip.
static float ShortcutRows(Graphics* g, float x, float y, float w) {
    y = ToggleRow(g, x, y, w, L"Pop up with shortcut", L"Show the mixer when you press the keys", cfg.hotkeyOn, 0, false);
    float h = Px(50);
    Sep(g, x, y, w);
    float cy = y + h / 2;
    if (g) Text(g, L"Key bind", fSub, C_TEXT2, x + Px(16), cy - FH(fSub) / 2);
    // "Change" / "Cancel" link on the far right
    std::wstring link = gCapturing ? L"Cancel" : L"Change";
    float lw = Measure(link, fBtn), rx = x + w - Px(16) - lw;
    AddHit(rx - Px(8), y, lw + Px(16), h, H_CHANGEKEY);
    if (g) Text(g, link, fBtn, IsHover(H_CHANGEKEY) ? C_ACCENT_HI : C_ACCENT, rx, cy - FH(fBtn) / 2);
    rx -= Px(14);
    // Keycaps, drawn right-to-left
    std::vector<std::wstring> caps = gCapturing ? std::vector<std::wstring>{ L"Press keys…" } : KeyParts(cfg.mods, cfg.vk);
    for (size_t i = caps.size(); i-- > 0;) {
        float cw = Measure(caps[i], fKey) + Px(16), ch = Px(24);
        RectF r(rx - cw, cy - ch / 2, cw, ch);
        if (g) {
            Color edge = gCapturing || !gHotkeyErr.empty() ? C_ACCENT : C_SH2;
            if (Sketch()) SketchBox(*g, r, gCapturing || !gHotkeyErr.empty() ? C_ACCENT : Ink(200), 0, (int)rx);
            else {
                Inset(*g, r, Px(6), C_INSET, Px(1.5f));
                GraphicsPath gp; RoundPath(gp, r, Px(6) * (Soft() ? 1 : T.corners));
                Pen p(edge, 1); g->DrawPath(&p, &gp);
            }
            Text(g, caps[i], fKey, cfg.hotkeyOn || gCapturing ? C_TEXT : C_MUTED, r.X + Px(8), cy - FH(fKey) / 2);
        }
        rx -= cw + Px(6);
    }
    y += h;
    // Warning strip (e.g. the shortcut is used by another app)
    if (!gHotkeyErr.empty()) {
        float eh = Px(44);
        if (g) {
            if (Sketch()) Crayon(*g, RectF(x + Px(8), y + Px(2), w - Px(16), eh - Px(10)), Highlight(), 1.f);   // yellow highlighter
            else FillRound(*g, RectF(x + Px(8), y + Px(2), w - Px(16), eh - Px(10)), Px(10), C_WARN_BG);
            DrawIcon(*g, IC_WARN, x + Px(28), y + eh / 2 - Px(3), Px(16), C_WARN_TX);
            Text(g, gHotkeyErr, fSub, C_WARN_TX, x + Px(44), y + eh / 2 - Px(3) - FH(fSub) / 2, w - Px(60));
        }
        y += eh;
    }
    return y;
}
// Switch ids 1..3 are handled in OnClick (input.cpp), case H_TOGGLE.
static float BehaviourRows(Graphics* g, float x, float y, float w) {
    y = ToggleRow(g, x, y, w, L"Hide when I click away", L"Close the mixer when it loses focus", cfg.hideOnBlur, 1, false);
    y = ToggleRow(g, x, y, w, L"Open at the mouse", L"Otherwise it opens bottom-right", cfg.atMouse, 2, true);
    y = ToggleRow(g, x, y, w, L"Start with Windows", L"Wait quietly in the tray", StartupOn(), 3, true);
    return y;
}

// -----------------------------------------------------------------------------
// Audio tab
// -----------------------------------------------------------------------------
// Device picker: header row (current device) + dropdown list when expanded.
// KIND 0 = output, 1 = input. (A template so CardOf can call it like the others.)
template <int KIND> static float DevicePickerRows(Graphics* g, float x, float y, float w) {
    Channel& c = KIND == 0 ? A.out : A.in;
    bool exp = gExpanded == c.key;
    float hHdr = Px(62);
    AddHit(x, y, w, hHdr, H_DEVHDR, c.kind, c.key);
    if (g) {
        RectF hr(x + Px(6), y + Px(6), w - Px(12), hHdr - Px(12));
        bool hot = IsHover(H_DEVHDR, c.kind, c.key);
        if (Styled()) { if (exp) StyleBox(*g, hr, -1, SF_SELECTED); else if (hot) StyleBox(*g, hr, Px(12), SF_HOVER); }
        else if (exp) Inset(*g, hr, Px(12), C_ACTIVE, Px(2));
        else if (hot) FillRound(*g, hr, Px(12), C_ACTIVE);
        DrawIcon(*g, c.kind ? IC_MIC : IC_SPK, x + Px(30), y + hHdr / 2, Px(20), exp ? C_ACCENT : C_MUTED);
        Text(g, c.kind ? L"Input device" : L"Output device", fBody, C_TEXT, x + Px(52), y + Px(12), w - Px(96));
        Text(g, c.sub, fSub, C_MUTED, x + Px(52), y + Px(34), w - Px(96));
        DrawIcon(*g, exp ? IC_CHEV_UP : IC_CHEV_DOWN, x + w - Px(28), y + hHdr / 2, Px(20), C_MUTED);
    }
    y += hHdr;
    if (exp) {
        std::vector<std::wstring> names; int cur = -1;
        for (size_t i = 0; i < gPick.size(); i++) { names.push_back(gPick[i].name); if (gPick[i].id == c.devId) cur = (int)i; }
        if (names.empty()) names.push_back(L"No devices found");
        y = PickList(g, x, y, w, names, cur, H_DEVPICK);
    }
    return y;
}
// MIDI device picker row (param 0 = controller input, 1 = feedback output).
static float PickerRow(Graphics* g, float x, float y, float w, const wchar_t* title, const std::wstring& sub,
                       Color subC, const wchar_t* expKey, int param, bool sep, const std::wstring& current) {
    float h = Px(62); bool exp = gExpanded == expKey;
    if (sep) Sep(g, x, y, w);
    AddHit(x, y, w, h, H_MIDIHDR, param);
    HoverRow(g, H_MIDIHDR, param, exp, RectF(x + Px(6), y + Px(6), w - Px(12), h - Px(12)));
    if (g) {
        Text(g, title, fBody, C_TEXT, x + Px(16), y + Px(12), w - Px(64));
        Text(g, sub, fSub, subC, x + Px(16), y + Px(34), w - Px(64));
        DrawIcon(*g, exp ? IC_CHEV_UP : IC_CHEV_DOWN, x + w - Px(28), y + h / 2, Px(20), C_MUTED);
    }
    y += h;
    if (exp) {
        int cur = 0;
        for (size_t i = 1; i < gMidiPick.size(); i++) if (gMidiPick[i] == current) cur = (int)i;
        y = PickList(g, x, y, w, gMidiPick, cur, H_MIDIPICK);
    }
    return y;
}
static int MappedCount() {
    int n = 0; for (auto& kv : cfg.maps) n += (kv.second.vol.type ? 1 : 0) + (kv.second.mute.type ? 1 : 0); return n;
}
// MIDI card: controller, feedback output, mappings count + "Clear all".
// Sub-line colour: green = connected, warning = chosen but not plugged in, grey = none.
static float MidiRows(Graphics* g, float x, float y, float w) {
    std::wstring inSub = cfg.midiIn.empty() ? L"None" : (hMidiIn ? cfg.midiIn : cfg.midiIn + L" · not connected");
    std::wstring outSub = cfg.midiOut.empty() ? L"None · sends levels back for LEDs or motor faders"
                                              : (hMidiOut ? cfg.midiOut : cfg.midiOut + L" · not connected");
    Color inC = !cfg.midiIn.empty() && !hMidiIn ? C_WARN : (hMidiIn ? C_GREEN : C_MUTED);
    Color outC = !cfg.midiOut.empty() && !hMidiOut ? C_WARN : (hMidiOut ? C_GREEN : C_MUTED);
    y = PickerRow(g, x, y, w, L"Controller", inSub, inC, L"midiin", 0, false, cfg.midiIn);
    y = PickerRow(g, x, y, w, L"Feedback output", outSub, outC, L"midiout", 1, true, cfg.midiOut);
    float h = Px(62);
    Sep(g, x, y, w);
    int n = MappedCount();
    std::wstring sub = n ? std::to_wstring(n) + (n == 1 ? L" control mapped" : L" controls mapped")
                         : L"Right-click a channel in the mixer to learn";
    if (g) {
        Text(g, L"Mappings", fBody, C_TEXT, x + Px(16), y + Px(12), w - Px(110));
        Text(g, sub, fSub, C_MUTED, x + Px(16), y + Px(34), w - Px(110));
    }
    if (n) {
        float lw = Measure(L"Clear all", fBtn), rx = x + w - Px(16) - lw;
        AddHit(rx - Px(8), y, lw + Px(16), h, H_CLEARMAP);
        if (g) Text(g, L"Clear all", fBtn, IsHover(H_CLEARMAP) ? C_ACCENT_HI : C_ACCENT, rx, y + h / 2 - FH(fBtn) / 2);
    }
    return y + h;
}

// -----------------------------------------------------------------------------
// The whole page
// -----------------------------------------------------------------------------
float DrawSettings(Graphics* g, float x, float y, float w) {
    y = Tabs(g, x, y, w);
    if (gTab == 0) {            // General
        y = Section(g, L"LAYOUT", x, y);
        y = CardOf(g, x, y, w, LayoutRows) + Px(20 + T.cardGap);
        y = Section(g, L"SHORTCUT", x, y);
        y = CardOf(g, x, y, w, ShortcutRows) + Px(20 + T.cardGap);
        y = Section(g, L"BEHAVIOUR", x, y);
        y = CardOf(g, x, y, w, BehaviourRows) + Px(22 + T.cardGap);
        float pad = 0;
        if (Skin(L"plate")) {       // theme picture behind the last lines (they have no card of their own)
            pad = Px(12);
            if (g) DrawNine(*g, L"plate", RectF(x, y, w, Px(40) + Px(12) + FH(fSub) + 2 * pad));
            y += pad;
        }
        float qw = GhostButton(g, L"Quit LiteMixer", x + pad, y, H_QUIT);
        GhostButton(g, L"Sound settings", x + pad + qw + Px(12), y, H_SOUNDSET);
        if (g) Text(g, L"v1.4", fVal, C_MUTED, x + w - Px(4) - pad, y + Px(20) - FH(fVal) / 2, Px(60), true);
        y += Px(40) + (pad > 0 ? Px(12) : Px(18));
        // Credit: "Made by Hane Axal", centred under the buttons
        if (g) {
            std::wstring a = L"Made by ", b = L"Hane Axal";
            float wa = Measure(a, fSub), wb = Measure(b, fKey), cx = x + w / 2 - (wa + wb) / 2;
            Text(g, a, fSub, C_MUTED, cx, y);
            Text(g, b, fKey, C_TEXT2, cx + wa, y + (FH(fSub) - FH(fKey)) / 2);
        }
        return y + FH(fSub) + (pad > 0 ? pad : Px(6));
    }
    if (gTab == 1) {            // Audio
        y = Section(g, L"OUTPUT", x, y);
        y = CardOf(g, x, y, w, DevicePickerRows<0>) + Px(20 + T.cardGap);
        y = Section(g, L"INPUT", x, y);
        y = CardOf(g, x, y, w, DevicePickerRows<1>) + Px(20 + T.cardGap);
        y = Section(g, L"MIDI CONTROLLER", x, y);
        return CardOf(g, x, y, w, MidiRows);
    }
    return DrawDesign(g, x, y, w);   // Design
}
