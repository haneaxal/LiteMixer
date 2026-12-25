// =============================================================================
//  input.cpp — what happens when you click, drag, or when the timer ticks
// =============================================================================
//  The raw Windows messages (mouse down, key down...) arrive in WndProc
//  (main.cpp). It finds the Hit under the mouse and calls OnClick() here.
//
//  Contents
//    1. Dragging (volume sliders, colour wheel, brightness)
//    2. Clicks (one case per HitKind)
//    3. Right-click MIDI menu
//    4. Timer tick (30x per second while visible)
// =============================================================================
#include "app.h"

// -----------------------------------------------------------------------------
// 1. Dragging
// -----------------------------------------------------------------------------
// Called on mouse-down and every mouse move while the button is held.
void DragTo(int x, int y) {
    if (gDragKind == 1) {           // volume slider: position along the track -> 0..1
        Channel* c = FindChan(gDragKey);
        if (!c || !c->ok || c->t1 == c->t0) return;
        float p = c->vert ? (float)y : (float)x;
        c->SetVol((p - c->t0) / (c->t1 - c->t0));
        SendFeedback(false);
    } else if (gDragKind == 2) {    // colour wheel: angle -> hue, distance -> saturation
        float dx = x - gWheelCx, dy = y - gWheelCy;
        gHue = fmodf(atan2f(dy, dx) * 57.2957795f + 450.f, 360.f);
        gSat = std::min(1.f, sqrtf(dx * dx + dy * dy) / gWheelR);
        if (gVal < 0.05f) gVal = 1.f;               // picking a hue on black would show nothing
        SetSelColor(FromHSV(gHue, gSat, gVal));
    } else if (gDragKind == 3) {    // brightness slider
        gVal = std::min(1.f, std::max(0.f, (x - gBrX0) / (gBrX1 - gBrX0)));
        SetSelColor(FromHSV(gHue, gSat, gVal));
    }
    Redraw();
}

// -----------------------------------------------------------------------------
// 2. Clicks
// -----------------------------------------------------------------------------
// Opens/closes a dropdown ("out", "in", "midiin", "midiout") and loads its list.
void OpenPicker(const std::wstring& key) {
    if (gExpanded == key) { gExpanded.clear(); }
    else {
        gExpanded = key;
        if (key == L"out") gPick = ListDevs(eRender);
        else if (key == L"in") gPick = ListDevs(eCapture);
        else {
            gMidiPick = { L"None" };
            auto n = key == L"midiin" ? MidiInNames() : MidiOutNames();
            gMidiPick.insert(gMidiPick.end(), n.begin(), n.end());
        }
    }
    Relayout(false);
}
static void SetLayout(int l) {
    if (cfg.layout == l) return;
    cfg.layout = l; SaveSettings(); gScrollX = 0;
    Relayout(false);
}
// Applies what was typed in the hex field ("F80" is expanded to "FF8800").
void ApplyHex() {
    std::wstring b = gHexBuf;
    if (b.size() == 3) b = { b[0], b[0], b[1], b[1], b[2], b[2] };
    gHexEdit = false;
    if (b.size() == 6 && gColorSel >= 0) {
        DWORD v = wcstoul(b.c_str(), nullptr, 16) & 0xFFFFFF;
        cfg.colors[gColorSel] = v; ApplyPalette(); CommitPalette();
        ToHSV(RGBc(v), gHue, gSat, gVal);
    }
    Redraw();
}
// One place for every clickable thing. h = what was clicked, (x, y) = mouse.
void OnClick(const Hit& h, int x, int y) {
    switch (h.kind) {
    // --- Title bar ---
    case H_CLOSE: HideMixer(); break;
    case H_GEAR: gView = V_SETTINGS; ResetViewState(); Relayout(false); break;
    case H_LAYOUTBTN: SetLayout(cfg.layout == L_LIST ? L_CONSOLE : L_LIST); break;
    case H_BACK:
        if (gCapturing) { gCapturing = false; RegHotkey(); }
        gView = V_MIXER; ResetViewState(); Relayout(false); break;

    // --- Mixer ---
    case H_MUTE: { Channel* c = FindChan(h.key); if (c && c->ok) { c->SetMute(!c->mute); SendFeedback(false); Redraw(); } break; }
    case H_SLIDER: gDragKind = 1; gDragKey = h.key; SetCapture(gWnd); DragTo(x, y); break;

    // --- Settings: tabs, General ---
    case H_TAB: gTab = h.param; ResetViewState(); Relayout(false); break;
    case H_LAYOUTSEG: SetLayout(h.param); break;
    case H_TOGGLE:      // param = which switch (see ShortcutRows / BehaviourRows)
        if (h.param == 0) { cfg.hotkeyOn = !cfg.hotkeyOn; RegHotkey(); }
        else if (h.param == 1) cfg.hideOnBlur = !cfg.hideOnBlur;
        else if (h.param == 2) cfg.atMouse = !cfg.atMouse;
        else if (h.param == 4) cfg.animate = !cfg.animate;
        else SetStartup(!StartupOn());
        SaveSettings(); Relayout(false); break;
    case H_CHANGEKEY:   // start/stop waiting for a new shortcut (keys handled in WndProc)
        gCapturing = !gCapturing;
        if (gCapturing) { UnregisterHotKey(gWnd, HK_MAIN); gHotkeyErr.clear(); } else RegHotkey();
        Relayout(false); break;
    case H_QUIT: DestroyWindow(gWnd); break;
    case H_SOUNDSET: HideMixer(); ShellExecuteW(nullptr, L"open", L"ms-settings:sound", nullptr, nullptr, SW_SHOWNORMAL); break;

    // --- Settings: Audio ---
    case H_DEVHDR: OpenPicker(h.key); break;
    case H_DEVPICK:
        if (h.param < (int)gPick.size()) SetDefaultDev(gPick[h.param].id);
        gExpanded.clear(); RefreshAndLayout(); Relayout(false); break;
    case H_MIDIHDR: OpenPicker(h.param == 0 ? L"midiin" : L"midiout"); break;
    case H_MIDIPICK: {
        std::wstring v = h.param <= 0 || h.param >= (int)gMidiPick.size() ? L"" : gMidiPick[h.param];   // 0 = None
        if (gExpanded == L"midiin") cfg.midiIn = v; else cfg.midiOut = v;
        gExpanded.clear(); SaveSettings(); OpenMidi();
        if (!A.loaded) Refresh();
        SendFeedback(true); Relayout(false); break;
    }
    case H_CLEARMAP: cfg.maps.clear(); SaveSettings(); Relayout(false); break;

    // --- Settings: Design ---
    case H_COLORROW: SelectColor(h.param); Relayout(false); break;
    case H_WHEEL: gDragKind = 2; SetCapture(gWnd); DragTo(x, y); break;
    case H_BRIGHT: gDragKind = 3; SetCapture(gWnd); DragTo(x, y); break;
    case H_HEX: gHexEdit = !gHexEdit; gHexBuf.clear(); Redraw(); break;
    case H_PRESET: case H_RESETCOLORS: {     // "Reset all" = the theme's own colours
        for (int i = 0; i < NCOL; i++) cfg.colors[i] = h.kind == H_PRESET ? PRESETS[h.param][i] : T.colors[i];
        ApplyPalette(); CommitPalette();
        if (gColorSel >= 0) ToHSV(RGBc(cfg.colors[gColorSel]), gHue, gSat, gVal);
        Redraw(); break;
    }
    // --- Settings: Design > Themes ---
    case H_THEME:
        if (h.param < (int)gThemes.size() && gThemes[h.param].id != cfg.theme) {
            UseTheme(gThemes[h.param].id, true);
            MakeFonts(); CommitPalette();       // CommitPalette also saves the theme id
            gColorSel = -1; gThemeMsg.clear();
            Relayout(false);
        }
        break;
    case H_IMPORTTHEME: ImportThemeDialog(); break;
    case H_EXPORTTHEME: ExportThemeDialog(); break;
    case H_REMOVETHEME:
        gMenuOpen = true;       // keep the window open while the question is up
        if (MessageBoxW(gWnd, (L"Remove the theme “" + T.name + L"” from LiteMixer?").c_str(), L"LiteMixer",
                        MB_YESNO | MB_ICONQUESTION) == IDYES) {
            RemoveTheme(cfg.theme); MakeFonts(); CommitPalette(); gColorSel = -1;
        }
        gMenuOpen = false;
        Relayout(false);
        break;
    }
}

// -----------------------------------------------------------------------------
// Theme files: the standard Windows Open / Save dialogs
// -----------------------------------------------------------------------------
static const wchar_t* THEME_FILTER = L"LiteMixer theme (*.litetheme)\0*.litetheme\0All files\0*.*\0";

void ImportThemeDialog() {
    wchar_t file[MAX_PATH] = {};
    OPENFILENAMEW o{ sizeof o };
    o.hwndOwner = gWnd; o.lpstrFilter = THEME_FILTER; o.lpstrFile = file; o.nMaxFile = MAX_PATH;
    o.lpstrTitle = L"Import a LiteMixer theme";
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    gMenuOpen = true;
    BOOL ok = GetOpenFileNameW(&o);
    gMenuOpen = false;
    if (ok && ImportTheme(file)) { MakeFonts(); CommitPalette(); gColorSel = -1; }
    if (gVisible) { SetForegroundWindow(gWnd); Relayout(false); }
}
void ExportThemeDialog() {
    wchar_t file[MAX_PATH] = {};
    std::wstring base = T.name; for (auto& c : base) if (wcschr(L"\\/:*?\"<>|", c)) c = L'_';
    wcsncpy_s(file, (base + L".litetheme").c_str(), _TRUNCATE);
    OPENFILENAMEW o{ sizeof o };
    o.hwndOwner = gWnd; o.lpstrFilter = THEME_FILTER; o.lpstrFile = file; o.nMaxFile = MAX_PATH;
    o.lpstrTitle = L"Export this theme"; o.lpstrDefExt = L"litetheme";
    o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    gMenuOpen = true;
    BOOL ok = GetSaveFileNameW(&o);
    gMenuOpen = false;
    if (ok) ExportTheme(file);
    if (gVisible) { SetForegroundWindow(gWnd); Relayout(false); }
}

// -----------------------------------------------------------------------------
// 3. Right-click MIDI menu on a channel
// -----------------------------------------------------------------------------
void ChannelMenu(const std::wstring& key, POINT screen) {
    HMENU m = CreatePopupMenu();
    if (!hMidiIn) AppendMenuW(m, MF_STRING, 10, L"Set up a MIDI controller…");
    else {
        AppendMenuW(m, MF_STRING, 1, L"Learn fader / knob (volume)");
        AppendMenuW(m, MF_STRING, 2, L"Learn button (mute)");
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (HasMidi(key) ? 0 : MF_GRAYED), 3, L"Forget MIDI for this channel");
    gMenuOpen = true;           // stops the window hiding while the menu has focus
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, gWnd, nullptr);
    gMenuOpen = false;
    DestroyMenu(m);
    if (cmd == 1 || cmd == 2) { gLearnKey = key; gLearnWhat = cmd - 1; Redraw(); }      // wait for MIDI (midi.cpp)
    else if (cmd == 3) { cfg.maps.erase(key); SaveSettings(); Relayout(false); }
    else if (cmd == 10) { gView = V_SETTINGS; gTab = 1; ResetViewState(); Relayout(false); OpenPicker(L"midiin"); }
}

// -----------------------------------------------------------------------------
// 4. Timer tick (every 33 ms while the window is visible)
// -----------------------------------------------------------------------------
//  * every tick: read volumes/levels; meters fall back slowly (x0.86 per tick)
//  * every 45 ticks (~1.5 s): look for new/closed apps and device changes
//  * repaint only what changed: everything if a volume changed outside the app,
//    otherwise just the meters
void OnTick() {
    static int tick = 0;
    tick++;
    if (tick % 45 == 0 && !gDragKind) RefreshAndLayout();
    bool changed = false;
    auto upd = [&](Channel& c) {
        float ov = c.vol; bool om = c.mute;
        c.Read();
        if (fabsf(ov - c.vol) > 0.0005f || om != c.mute) changed = true;
        c.shown = std::max(c.peak, c.shown * 0.86f);
    };
    upd(A.out); upd(A.in);
    for (auto& a : A.apps) upd(a);
    unsigned sig = 0;
    for (auto& m : gMeters) { Channel* c = FindChan(m.key); if (c) sig = sig * 31 + MeterLit(c->shown, (int)m.segs.size()) + 1; }
    if (changed) { gDirty = true; SendFeedback(false); }
    if (Animated() && (gView == V_MIXER || !T.part.images.empty() || AnimDecos())) {      // moving theme: next frame
        gMeterSig = sig; Repaint(); return;
    }
    if (changed && gView == V_MIXER) { gMeterSig = sig; Repaint(); }
    else if (sig != gMeterSig) {
        gMeterSig = sig;
        for (auto& m : gMeters) if (!m.segs.empty()) {
            RECT r = m.segs.front(); for (auto& s : m.segs) UnionRect(&r, &r, &s);
            r.right++; r.bottom++;
            Repaint(&r);
        }
    }
}
