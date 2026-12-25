// =============================================================================
//  main.cpp — program start (wWinMain) and the window's message handler (WndProc)
// =============================================================================
//  START HERE when reading the code.
//
//  A Windows program is a loop that receives "messages" (mouse moved, key
//  pressed, timer fired, ...). wWinMain sets everything up and runs that loop;
//  WndProc receives each message and passes the work to the other files.
//
//  Contents
//    1. WndProc: painting, timers, tray, mouse, keyboard
//    2. --snapshot mode (renders a screen to a PNG, for previews/testing)
//    3. wWinMain: start-up
// =============================================================================
#include "app.h"

// -----------------------------------------------------------------------------
// 1. WndProc
// -----------------------------------------------------------------------------
static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == gTaskbarMsg && gTaskbarMsg) { AddTray(); return 0; }    // Explorer restarted
    switch (msg) {

    // ---- Painting: copy the cache to the screen, then draw the meters ----
    case WM_APP_PRESENT: Present(); return 0;           // shaped windows don't use WM_PAINT
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        if (T.shaped) { EndPaint(h, &ps); return 0; }
        RECT rc; GetClientRect(h, &rc);
        EnsureCache(std::max(1L, rc.right), std::max(1L, rc.bottom));
        if (gDirty) RenderCache();
        PaintWindow(dc, ps.rcPaint);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;       // we paint everything ourselves (no flicker)

    // ---- Timers ----
    case WM_TIMER:
        if (wp == T_TICK) OnTick();
        else if (wp == T_IDLE) { KillTimer(h, T_IDLE); if (!gVisible) { ReleaseAudio(); TrimMem(); } }
        else if (wp == T_MIDIRESCAN) {
            KillTimer(h, T_MIDIRESCAN);
            if (!cfg.midiIn.empty() || !cfg.midiOut.empty()) { OpenMidi(); if (A.loaded) SendFeedback(true); Redraw(); }
        }
        return 0;
    case WM_DEVICECHANGE:   // USB device plugged/unplugged: re-open MIDI after 1.5 s
        if (wp == 0x0007 /*DBT_DEVNODES_CHANGED*/) SetTimer(h, T_MIDIRESCAN, 1500, nullptr);
        return TRUE;

    // ---- Opening the window ----
    case WM_HOTKEY:
        if (wp == HK_MAIN) Toggle();
        return 0;
    case WM_APP_SHOW: ShowMixer(V_MIXER); return 0;      // the exe was started again
    case WM_APP_MIDI: OnMidi((DWORD)wp); return 0;
    case WM_APP_RELOADTHEME:                              // another copy imported a theme
        LoadSettings(); LoadThemes(); UseTheme(cfg.theme, false); MakeFonts(); CommitPalette();
        if (gVisible) Relayout(false);
        return 0;
    case WM_APP_TRAY:
        if (lp == WM_LBUTTONUP) {
            if (GetTickCount() - gLastHide < 350) return 0;  // that click just closed it
            if (gVisible) HideMixer(); else ShowMixer(V_MIXER);
        } else if (lp == WM_RBUTTONUP) {                     // tray right-click menu
            POINT pt; GetCursorPos(&pt);
            HMENU m = CreatePopupMenu();
            AppendMenuW(m, MF_STRING, 1, L"Open mixer");
            AppendMenuW(m, MF_STRING, 2, L"Settings");
            AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(m, MF_STRING, 3, L"Quit LiteMixer");
            SetForegroundWindow(h);
            gMenuOpen = true;
            int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, h, nullptr);
            gMenuOpen = false;
            PostMessageW(h, WM_NULL, 0, 0);
            DestroyMenu(m);
            if (cmd == 1) ShowMixer(V_MIXER);
            else if (cmd == 2) ShowMixer(V_SETTINGS);
            else if (cmd == 3) DestroyWindow(h);
        }
        return 0;
    case WM_ACTIVATE:       // "Hide when I click away"
        if (LOWORD(wp) == WA_INACTIVE && gVisible && cfg.hideOnBlur && !gMenuOpen) HideMixer();
        return 0;

    // ---- Mouse ----
    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        if (gDragKind) { DragTo(x, y); return 0; }
        // hover effects: redraw only when the thing under the mouse changes
        const Hit* t = HitAt(x, y);
        Hit nh = t ? *t : Hit{ {}, H_NONE, 0, L"" };
        if (nh.kind != gHover.kind || nh.param != gHover.param || nh.key != gHover.key) { gHover = nh; Redraw(); }
        TRACKMOUSEEVENT tme{ sizeof tme, TME_LEAVE, h, 0 }; TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (gHover.kind != H_NONE) { gHover = Hit{ {}, H_NONE, 0, L"" }; Redraw(); }
        return 0;
    case WM_SETCURSOR:      // hand cursor over clickable things
        if (LOWORD(lp) == HTCLIENT) {
            int k = gHover.kind;
            bool hand = k != H_NONE && k != H_TITLE && k != H_ROW;
            SetCursor(LoadCursor(nullptr, hand ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        const Hit* t = HitAt(x, y);
        if (!gLearnKey.empty()) { gLearnKey.clear(); Redraw(); }                  // any click cancels MIDI learn
        if (gHexEdit && (!t || t->kind != H_HEX)) { gHexEdit = false; Redraw(); } // and hex typing
        if (t) { Hit hh = *t; OnClick(hh, x, y); }
        return 0;
    }
    case WM_LBUTTONUP:
        if (gDragKind) {
            bool colour = gDragKind >= 2;
            gDragKind = 0; gDragKey.clear(); ReleaseCapture();
            if (colour) CommitPalette();     // save colour + update tray icon once, at the end
        }
        return 0;
    case WM_CAPTURECHANGED:
        if (gDragKind >= 2) CommitPalette();
        gDragKind = 0; gDragKey.clear();
        return 0;
    case WM_RBUTTONUP: {    // right-click a channel -> MIDI menu
        const Hit* t = HitAt(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (gView == V_MIXER && t && !t->key.empty() && (t->kind == H_ROW || t->kind == H_SLIDER || t->kind == H_MUTE)) {
            std::wstring key = t->key; POINT pt; GetCursorPos(&pt); ChannelMenu(key, pt);
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        // Over a channel: change its volume by 2% per notch.
        // In the console with too many apps: scroll sideways (unless over a fader).
        // Otherwise: scroll up/down.
        POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; ScreenToClient(h, &pt);
        int d = GET_WHEEL_DELTA_WPARAM(wp);
        const Hit* t = HitAt(pt.x, pt.y);
        const Hit* row = nullptr;
        for (size_t i = gHits.size(); i-- > 0;)
            if (gHits[i].kind == H_ROW && PtInRect(&gHits[i].rc, pt)) { row = &gHits[i]; break; }
        bool console = gView == V_MIXER && cfg.layout == L_CONSOLE;
        bool overFader = t && t->kind == H_SLIDER;
        if (gView == V_MIXER && row && pt.y > TitleH() && (!console || overFader || gMaxScrollX == 0)) {
            Channel* c = FindChan(row->key);
            if (c && c->ok) { c->SetVol(c->vol + d / 120.f * 0.02f); SendFeedback(false); Redraw(); }
        } else if (console && gMaxScrollX > 0) {
            gScrollX = std::min(gMaxScrollX, std::max(0, gScrollX - (int)(d / 120.f * Px(70))));
            Redraw();
        } else if (gMaxScroll > 0) {
            gScroll = std::min(gMaxScroll, std::max(0, gScroll - (int)(d / 120.f * Px(56))));
            Redraw();
        }
        return 0;
    }
    case WM_MOUSEHWHEEL:    // tilt wheel / touchpad sideways scroll
        if (gMaxScrollX > 0) {
            gScrollX = std::min(gMaxScrollX, std::max(0, gScrollX + (int)(GET_WHEEL_DELTA_WPARAM(wp) / 120.f * Px(70))));
            Redraw();
        }
        return 0;

    // ---- Keyboard ----
    case WM_KEYDOWN: case WM_SYSKEYDOWN: {
        UINT vk = (UINT)wp;
        // (a) Typing in the hex field
        if (gHexEdit) {
            if (vk == VK_ESCAPE) { gHexEdit = false; Redraw(); }
            else if (vk == VK_RETURN) ApplyHex();
            else if (vk == VK_BACK) { if (!gHexBuf.empty()) gHexBuf.pop_back(); Redraw(); }
            return 0;
        }
        // (b) Recording a new shortcut (Settings > Change)
        if (gCapturing) {
            if (vk == VK_ESCAPE) { gCapturing = false; RegHotkey(); Relayout(false); return 0; }
            // modifier keys alone: keep waiting for the real key
            if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN ||
                vk == VK_LCONTROL || vk == VK_RCONTROL || vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_LMENU || vk == VK_RMENU) return 0;
            UINT mods = 0;
            if (GetKeyState(VK_CONTROL) < 0) mods |= MOD_CONTROL;
            if (GetKeyState(VK_MENU) < 0) mods |= MOD_ALT;
            if (GetKeyState(VK_SHIFT) < 0) mods |= MOD_SHIFT;
            if (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) mods |= MOD_WIN;
            bool fkey = vk >= VK_F1 && vk <= VK_F24;
            if (!mods && !fkey) { gHotkeyErr = L"Add Ctrl, Alt, Shift or Win to the key."; Relayout(false); return 0; }
            gCapturing = false;
            // try it first, so we never save a shortcut another app owns
            if (RegisterHotKey(h, HK_TEST, mods | MOD_NOREPEAT, vk)) {
                UnregisterHotKey(h, HK_TEST);
                cfg.mods = mods; cfg.vk = vk; SaveSettings(); RegHotkey();
            } else {
                RegHotkey();
                gHotkeyErr = KeyText(mods, vk) + L" is taken by another app. Choose another key.";
            }
            Relayout(false);
            return 0;
        }
        // (c) Escape closes the innermost thing that is open
        if (vk == VK_ESCAPE) {
            if (!gLearnKey.empty()) { gLearnKey.clear(); Redraw(); }
            else if (!gExpanded.empty()) { gExpanded.clear(); Relayout(false); }
            else if (gColorSel >= 0 && gView == V_SETTINGS && gTab == 2) { gColorSel = -1; Relayout(false); }
            else if (gView == V_SETTINGS) { gView = V_MIXER; ResetViewState(); Relayout(false); }
            else HideMixer();
            return 0;
        }
        break;
    }
    case WM_CHAR:           // characters for the hex field
        if (gHexEdit) {
            wchar_t c = (wchar_t)wp;
            if (iswxdigit(c) && gHexBuf.size() < 6) { gHexBuf += (wchar_t)towupper(c); Redraw(); }
        }
        return 0;
    case WM_SYSCHAR: return 0;  // no "ding" sound for Alt+key

    // ---- Window life ----
    case WM_CLOSE: HideMixer(); return 0;   // Alt+F4 just hides
    case WM_DPICHANGED: {                   // moved to a monitor with different scaling
        float s = LOWORD(wp) / 96.f;
        if (s != S && gVisible) { S = s; MakeFonts(); Relayout(false); }
        return 0;
    }
    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &gNid);
        CloseMidi();
        ReleaseAudio();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// -----------------------------------------------------------------------------
// 2. --snapshot <file.png> [list|console|general|audio|design|dark] [theme id]
// -----------------------------------------------------------------------------
// Renders one screen to a PNG without showing a window (used to check the design).
//   "list+demo9"    the same with 9 made-up apps
//   "list+demo"     adds made-up apps and louder meters, so every part of a theme shows
//   "list+desk"     shaped windows on a grey desktop instead of a transparent picture
//   "list+bench"    also writes redraw times to <file>.txt
//   "list@2"        draws at 200% display scaling
static bool PngClsid(CLSID* id) {
    UINT n = 0, sz = 0; GetImageEncodersSize(&n, &sz);
    if (!sz) return false;
    std::vector<BYTE> buf(sz); ImageCodecInfo* ci = (ImageCodecInfo*)buf.data();
    GetImageEncoders(n, sz, ci);
    for (UINT i = 0; i < n; i++) if (!wcscmp(ci[i].MimeType, L"image/png")) { *id = ci[i].Clsid; return true; }
    return false;
}
static int Snapshot(const wchar_t* path, std::wstring what) {
    float scale = 0; bool demo = false, bench = false, desk = false; int apps = 4;
    size_t mg = what.find(L"+msg"); if (mg != std::wstring::npos) { gThemeMsg = L"Imported a theme (test message)"; what.erase(mg, 4); }
    size_t dk = what.find(L"+desk"); if (dk != std::wstring::npos) { desk = true; what.erase(dk, 5); }
    size_t at = what.find(L'@'); if (at != std::wstring::npos) { scale = (float)_wtof(what.c_str() + at + 1); what.resize(at); }
    size_t bp = what.find(L"+bench"); if (bp != std::wstring::npos) { bench = true; what.resize(bp); }
    size_t pl = what.find(L"+demo"); if (pl != std::wstring::npos) { demo = true; int n = _wtoi(what.c_str() + pl + 5); if (n > 0) apps = std::min(n, 30); what.resize(pl); }
    gView = V_MIXER;
    if (what == L"list") cfg.layout = L_LIST;
    else if (what == L"console" || what == L"dark") cfg.layout = L_CONSOLE;
    else { gView = V_SETTINGS; gTab = what == L"audio" ? 1 : what == L"design" ? 2 : 0; }
    if (what == L"design" && ColorsEditable()) SelectColor(2);
    if (what == L"dark") { for (int i = 0; i < NCOL; i++) cfg.colors[i] = PRESETS[1][i]; ApplyPalette(); }
    ComputeScale(); Refresh();
    if (scale >= 0.5f && scale <= 4) { S = scale; MakeFonts(); }
    for (auto& a : A.apps) a.shown = 0.35f;     // fake meter levels so they show up
    A.out.shown = 0.5f; A.in.shown = 0.2f;
    if (demo) {
        const wchar_t* names[4] = { L"Music", L"Web browser", L"Game", L"Voice chat" };
        const float vol[4] = { 0.72f, 0.45f, 0.9f, 0.3f }, lvl[4] = { 0.45f, 0.06f, 0.95f, 0.02f };
        A.apps.clear();
        for (int n = 0; n < apps; n++) {
            int i = n % 4; Channel c; c.kind = 2; c.key = std::wstring(L"app:demo") + std::to_wstring(n); c.name = names[i];
            c.ok = true; c.vol = vol[i]; c.shown = lvl[i]; c.mute = i == 3; A.apps.push_back(c);
        }
        A.out.ok = A.in.ok = true; A.out.vol = 0.8f; A.in.vol = 0.55f; A.out.mute = A.in.mute = false; A.out.shown = 0.9f; A.in.shown = 0.12f;
    }
    int w = (int)Px(WinW());
    if (gView == V_MIXER && cfg.layout == L_CONSOLE) { RenderAll(nullptr, 100000.f, 100000.f); w = (int)ceilf(gContentW); }
    RenderAll(nullptr, (float)w, 100000.f);
    int H = WindowH();
    EnsureCache(w, H); RenderCache();
    if (bench) {        // "+bench": how long one full redraw and one animation frame take
        LARGE_INTEGER f, a, b, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
        for (int i = 0; i < 20; i++) { gDirty = true; RenderCache(); }
        QueryPerformanceCounter(&b);
        HDC sdc = CreateCompatibleDC(CacheDC()); HBITMAP sb = CreateCompatibleBitmap(CacheDC(), w, H), so = (HBITMAP)SelectObject(sdc, sb);
        RECT rc{ 0, 0, w, H }; for (int i = 0; i < 20; i++) { if (T.shaped) ComposeFrame(); else PaintWindow(sdc, rc); }
        QueryPerformanceCounter(&c); SelectObject(sdc, so); DeleteObject(sb); DeleteDC(sdc);
        if (FILE* o = _wfopen((std::wstring(path) + L".txt").c_str(), L"w")) {
            fprintf(o, "redraw %.1f ms, frame %.2f ms\n", (b.QuadPart - a.QuadPart) * 50.0 / f.QuadPart, (c.QuadPart - b.QuadPart) * 50.0 / f.QuadPart); fclose(o); }
    }
    CLSID png; if (!PngClsid(&png)) return 1;
    if (T.shaped) return SaveCache(path, &png, desk) ? 0 : 1;
    PaintMeters(CacheDC());
    if (Animated() || AnimDecos()) { Graphics g(CacheDC()); DrawAnimDecos(g, (float)w, (float)H, 7.f); if (Animated()) DrawParticles(g, (float)w, (float)H, 7.f); }
    Bitmap b(CacheBitmap(), nullptr);
    return b.Save(path, &png, nullptr) == Ok ? 0 : 1;
}

// -----------------------------------------------------------------------------
// 3. wWinMain — start-up
// -----------------------------------------------------------------------------
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    gInst = inst;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);   // sharp on high-DPI screens

    int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool snapshot = argc >= 3 && !wcscmp(argv[1], L"--snapshot");
    bool import = argc >= 3 && !wcscmp(argv[1], L"--import");   // LiteMixer.exe --import theme.litetheme
    bool exportT = argc >= 3 && !wcscmp(argv[1], L"--export");  // LiteMixer.exe --export out.litetheme [theme id]

    // Only one copy may run. A second launch just tells the first one to show itself.
    HANDLE mtx = nullptr;
    if (!snapshot && !import && !exportT) {
        mtx = CreateMutexW(nullptr, TRUE, L"LiteMixer.SingleInstance");
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            HWND other = FindWindowW(L"LiteMixerWnd", nullptr);
            if (other) { AllowSetForegroundWindow(ASFW_ANY); PostMessageW(other, WM_APP_SHOW, 0, 0); }
            return 0;
        }
    }
    // Libraries: COM (for audio) and GDI+ (for drawing)
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    GdiplusStartupInput gsi; ULONG_PTR gtok; GdiplusStartup(&gtok, &gsi, nullptr);
    InitIniPath(); LoadSettings(); LoadThemes(); InitFonts();
    UseTheme(cfg.theme, false);     // the saved theme, with the user's own colours

    if (import) {                                   // copy a theme in and make it the current one
        bool ok = ImportTheme(argv[2]);
        if (FindWindowW(L"LiteMixerWnd", nullptr)) PostMessageW(FindWindowW(L"LiteMixerWnd", nullptr), WM_APP_RELOADTHEME, 0, 0);
        return ok ? 0 : 1;
    }
    if (exportT) {                                  // write a theme out (a starting point for a new one)
        if (argc >= 4) UseTheme(argv[3], true);
        return ExportTheme(argv[2]) ? 0 : 1;
    }
    if (snapshot) {
        if (argc >= 5) UseTheme(argv[4], true);     // optional: render in another theme
        return Snapshot(argv[2], argc >= 4 ? argv[3] : L"list");
    }

    UINT dpi = GetDpiForSystem();
    gIconBig = MakeIcon(GetSystemMetricsForDpi(SM_CXICON, dpi));
    gIconSm = MakeIcon(GetSystemMetricsForDpi(SM_CXSMICON, dpi));

    // The window: borderless popup, always on top, not in the taskbar (TOOLWINDOW)
    WNDCLASSEXW wc{ sizeof wc };
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = WndProc; wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = gIconBig; wc.hIconSm = gIconSm;
    wc.lpszClassName = L"LiteMixerWnd";
    RegisterClassExW(&wc);
    gWnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"LiteMixerWnd", L"LiteMixer", WS_POPUP,
                           0, 0, 392, 400, nullptr, nullptr, inst, nullptr);
    // Windows 11: rounded corners and a border in our line colour
    int corner = 2; DwmSetWindowAttribute(gWnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof corner);
    COLORREF border = RGB(C_LINE.GetR(), C_LINE.GetG(), C_LINE.GetB());
    DwmSetWindowAttribute(gWnd, 34 /*DWMWA_BORDER_COLOR*/, &border, sizeof border);

    gTaskbarMsg = RegisterWindowMessageW(L"TaskbarCreated");
    ComputeScale();
    AddTray();
    bool hk = RegHotkey();
    OpenMidi();
    if (gFirstRun) { SaveSettings(); Balloon(L"LiteMixer is running", L"Press " + KeyText(cfg.mods, cfg.vk) + L" to open the mixer."); }
    else if (!hk) Balloon(L"Shortcut unavailable", gHotkeyErr + L" Open Settings from the tray icon.");
    TrimMem();

    // The message loop: runs until Quit
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0)) { TranslateMessage(&m); DispatchMessageW(&m); }

    GdiplusShutdown(gtok);
    CoUninitialize();
    if (mtx) CloseHandle(mtx);
    return 0;
}
