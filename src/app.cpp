// =============================================================================
//  app.cpp — app lifecycle: tray icon, global hotkey, showing and hiding
// =============================================================================
//  LiteMixer lives in the system tray. The window is created once and only
//  shown/hidden. When hidden it frees almost everything (audio objects, the
//  drawing cache) and asks Windows to trim its memory, so it idles at ~2.6 MB.
// =============================================================================
#include "app.h"

UINT gTaskbarMsg;                   // sent by Windows when Explorer restarts (re-add tray icon)
NOTIFYICONDATAW gNid;               // our tray icon
HICON gIconBig, gIconSm;

// -----------------------------------------------------------------------------
// Icon: accent-coloured rounded square with three white sliders.
// Generated in code so it follows the chosen accent colour.
// -----------------------------------------------------------------------------
HICON MakeIcon(int sz) {
    Bitmap bmp(sz, sz, PixelFormat32bppARGB);
    {
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        g.Clear(Color(0, 0, 0, 0));
        float k = sz / 16.f;        // drawn on a 16x16 grid
        LinearGradientBrush lb(PointF(0, -1), PointF(0, (REAL)sz + 1), C_ACCENT_HI, C_ACCENT);
        FillRound(g, RectF(0.5f * k, 0.5f * k, 15 * k, 15 * k), 4 * k, lb);
        Pen p(C_WHITE, std::max(1.f, 1.3f * k)); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound);
        SolidBrush w(C_WHITE);
        float xs[3] = { 4.6f, 8.f, 11.4f }, ks[3] = { 10.f, 6.f, 8.6f };
        for (int i = 0; i < 3; i++) {
            g.DrawLine(&p, xs[i] * k, 3.5f * k, xs[i] * k, 12.5f * k);
            g.FillEllipse(&w, (xs[i] - 1.8f) * k, (ks[i] - 1.8f) * k, 3.6f * k, 3.6f * k);
        }
    }
    HICON h = nullptr; bmp.GetHICON(&h);
    return h;
}

// -----------------------------------------------------------------------------
// Tray and hotkey
// -----------------------------------------------------------------------------
// Tooltip shows the shortcut, e.g. "LiteMixer — Ctrl + Alt + M".
void UpdateTray() {
    std::wstring tip = L"LiteMixer";
    if (cfg.hotkeyOn) tip += L" — " + KeyText(cfg.mods, cfg.vk);
    wcsncpy_s(gNid.szTip, tip.c_str(), _TRUNCATE);
    gNid.uFlags = NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &gNid);
}
// Registers the global shortcut. Fails if another app already owns that combo;
// the error text is then shown in Settings.
bool RegHotkey() {
    UnregisterHotKey(gWnd, HK_MAIN);
    bool ok = true;
    if (cfg.hotkeyOn) {
        ok = RegisterHotKey(gWnd, HK_MAIN, cfg.mods | MOD_NOREPEAT, cfg.vk) != FALSE;
        gHotkeyErr = ok ? L"" : KeyText(cfg.mods, cfg.vk) + L" is taken by another app. Choose another key.";
    } else gHotkeyErr.clear();
    UpdateTray();
    return ok;
}
// Windows notification bubble from the tray icon.
void Balloon(const wchar_t* title, const std::wstring& text) {
    NOTIFYICONDATAW n = gNid;
    n.uFlags = NIF_INFO; n.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON; n.hBalloonIcon = gIconBig;
    wcsncpy_s(n.szInfoTitle, title, _TRUNCATE);
    wcsncpy_s(n.szInfo, text.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &n);
}
void AddTray() {
    gNid = {}; gNid.cbSize = sizeof gNid; gNid.hWnd = gWnd; gNid.uID = 1;
    gNid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; gNid.uCallbackMessage = WM_APP_TRAY; gNid.hIcon = gIconSm;
    wcscpy_s(gNid.szTip, L"LiteMixer");
    Shell_NotifyIconW(NIM_ADD, &gNid);
    UpdateTray();
}
// Tells Windows it may move our unused memory out of RAM.
void TrimMem() { SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1); }

// -----------------------------------------------------------------------------
// Show / hide
// -----------------------------------------------------------------------------
void HideMixer() {
    if (!gVisible) return;
    gVisible = false;
    KillTimer(gWnd, T_TICK);
    ShowWindow(gWnd, SW_HIDE);
    if (gCapturing) { gCapturing = false; RegHotkey(); }
    gLearnKey.clear(); gDragKey.clear(); gDragKind = 0; gExpanded.clear(); gHexEdit = false;
    // free everything we can
    FreeCache();
    ReleaseAudio();
    TrimMem();
    gLastHide = GetTickCount();
}
// Forget scroll positions and open dropdowns (used when changing page/tab).
void ResetViewState() { gExpanded.clear(); gScroll = 0; gScrollX = 0; gHexEdit = false; }

// Shows the window on `view` (V_MIXER or V_SETTINGS), or switches page if already open.
void ShowMixer(int view) {
    KillTimer(gWnd, T_IDLE);
    if (gVisible) {
        if (gView != view) { gView = view; ResetViewState(); Relayout(false); }
        SetForegroundWindow(gWnd);
        return;
    }
    gView = view; ResetViewState(); gCapturing = false; gLearnKey.clear();
    gHover = Hit{ {}, H_NONE, 0, L"" };
    ComputeScale();
    Refresh();
    Relayout(true);
    ShowWindow(gWnd, SW_SHOW);
    SetForegroundWindow(gWnd);
    SetFocus(gWnd);
    gVisible = true;
    SetTimer(gWnd, T_TICK, 33, nullptr);   // ~30 fps for meters
    SendFeedback(false);
}
// Hotkey behaviour: open it; if open and focused, hide it; if open but behind, bring it forward.
void Toggle() {
    if (gVisible && GetForegroundWindow() == gWnd) HideMixer();
    else if (gVisible) SetForegroundWindow(gWnd);
    else ShowMixer(V_MIXER);
}
