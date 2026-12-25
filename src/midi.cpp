// =============================================================================
//  midi.cpp — external MIDI controller (e.g. your ESP32 box)
// =============================================================================
//  How it works
//    * Input:  the controller sends MIDI messages (fader moved, button pressed).
//              Windows calls MidiProc on a background thread; we immediately
//              post the message to the window, and OnMidi handles it on the
//              main thread (so no locking is needed anywhere).
//    * Learn:  right-click a channel > "Learn ...". The next fader/button you
//              touch is bound to that channel and saved in cfg.maps.
//    * Feedback: when a volume or mute changes, the new value is sent back to
//              the controller (for LEDs or motorised faders).
//
//  MIDI message types we understand
//    Control Change (CC)  0xB0  data1 = controller number, data2 = value 0..127
//    Note On / Off        0x90 / 0x80   (buttons)
//    Pitch bend           0xE0  14-bit value, used by some faders for precision
// =============================================================================
#include "app.h"

HMIDIIN hMidiIn;
HMIDIOUT hMidiOut;

// Runs on a Windows MIDI thread: just forward the raw message to the UI thread.
static void CALLBACK MidiProc(HMIDIIN, UINT msg, DWORD_PTR, DWORD_PTR p1, DWORD_PTR) {
    if (msg == MIM_DATA) PostMessageW(gWnd, WM_APP_MIDI, (WPARAM)p1, 0);
}

// ---- Devices ----------------------------------------------------------------
std::vector<std::wstring> MidiInNames() {
    std::vector<std::wstring> r; UINT n = midiInGetNumDevs();
    for (UINT i = 0; i < n; i++) { MIDIINCAPSW c{}; if (midiInGetDevCapsW(i, &c, sizeof c) == MMSYSERR_NOERROR) r.push_back(c.szPname); }
    return r;
}
std::vector<std::wstring> MidiOutNames() {
    std::vector<std::wstring> r; UINT n = midiOutGetNumDevs();
    for (UINT i = 0; i < n; i++) { MIDIOUTCAPSW c{}; if (midiOutGetDevCapsW(i, &c, sizeof c) == MMSYSERR_NOERROR) r.push_back(c.szPname); }
    return r;
}
void CloseMidi() {
    if (hMidiIn) { midiInStop(hMidiIn); midiInReset(hMidiIn); midiInClose(hMidiIn); hMidiIn = nullptr; }
    if (hMidiOut) { midiOutClose(hMidiOut); hMidiOut = nullptr; }
}
// Opens the devices chosen in Settings. Devices are remembered by NAME, because
// their index number changes when USB devices are plugged in or out.
void OpenMidi() {
    CloseMidi();
    if (!cfg.midiIn.empty()) {
        auto names = MidiInNames();
        for (UINT i = 0; i < names.size(); i++) if (names[i] == cfg.midiIn) {
            if (midiInOpen(&hMidiIn, i, (DWORD_PTR)MidiProc, 0, CALLBACK_FUNCTION) == MMSYSERR_NOERROR) midiInStart(hMidiIn);
            else hMidiIn = nullptr;
            break;
        }
    }
    if (!cfg.midiOut.empty()) {
        auto names = MidiOutNames();
        for (UINT i = 0; i < names.size(); i++) if (names[i] == cfg.midiOut) {
            if (midiOutOpen(&hMidiOut, i, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) hMidiOut = nullptr;
            break;
        }
    }
    for (auto& kv : cfg.maps) kv.second.sentVol = kv.second.sentMute = -1;   // re-send everything
}

// ---- Feedback (app -> controller) ---------------------------------------------
static void SendMidi(int st, int d1, int d2) {
    if (hMidiOut) midiOutShortMsg(hMidiOut, (DWORD)(st | ((d1 & 0x7F) << 8) | ((d2 & 0x7F) << 16)));
}
// Sends every mapped volume/mute that changed since last time (or all if force).
void SendFeedback(bool force) {
    if (!hMidiOut || !A.loaded) return;
    for (auto& kv : cfg.maps) {
        Mapping& m = kv.second; Channel* c = FindChan(kv.first);
        if (!c || !c->ok) continue;
        int v = (int)lroundf(c->vol * 127);
        if (m.vol.type && (force || v != m.sentVol)) {
            if (m.vol.type == 3) { int pb = (int)lroundf(c->vol * 16383); SendMidi(0xE0 | m.vol.ch, pb & 0x7F, pb >> 7); }
            else SendMidi(0xB0 | m.vol.ch, m.vol.num, v);
            m.sentVol = v;
        }
        int mv = c->mute ? 127 : 0;
        if (m.mute.type && (force || mv != m.sentMute)) {
            SendMidi((m.mute.type == 2 ? 0x90 : 0xB0) | m.mute.ch, m.mute.num, mv);
            m.sentMute = mv;
        }
    }
}

// ---- Incoming messages (controller -> app) ------------------------------------
static bool Same(const Binding& a, const Binding& b) { return a.type && a.type == b.type && a.ch == b.ch && a.num == b.num; }
static bool Match(const Binding& b, int bt, int ch, int d1) { return b.type == bt && b.ch == ch && (bt == 3 || b.num == d1); }

void OnMidi(DWORD msg) {
    // Decode the 3-byte message: status (type + channel), data1, data2
    int st = msg & 0xFF;
    if (st < 0x80 || st >= 0xF0) return;                 // not a channel message
    int type = st & 0xF0, ch = st & 0x0F, d1 = (msg >> 8) & 0x7F, d2 = (msg >> 16) & 0x7F;
    if (type == 0x80) { type = 0x90; d2 = 0; }           // Note Off == Note On with velocity 0
    int bt = type == 0xB0 ? 1 : type == 0x90 ? 2 : type == 0xE0 ? 3 : 0;
    if (!bt) return;

    // --- Learn mode: bind this control to the channel being learned ---
    if (!gLearnKey.empty()) {
        bool okv = gLearnWhat == 0 && (bt == 1 || bt == 3);             // volume: CC or pitch bend
        bool okm = gLearnWhat == 1 && (bt == 1 || (bt == 2 && d2 > 0)); // mute: CC or note press
        if (!okv && !okm) return;
        Binding b; b.type = bt; b.ch = ch; b.num = bt == 3 ? 0 : d1;
        // A physical control can only drive one thing: remove it from other mappings
        for (auto& kv : cfg.maps) {
            if (Same(kv.second.vol, b)) kv.second.vol = Binding();
            if (Same(kv.second.mute, b)) kv.second.mute = Binding();
        }
        Mapping& m = cfg.maps[gLearnKey];
        if (gLearnWhat == 0) m.vol = b; else m.mute = b;
        m.lastCC = d2; m.sentVol = m.sentMute = -1;
        gLearnKey.clear();
        SaveSettings();
        SendFeedback(true);
        if (gVisible) Relayout(false);
        return;
    }

    // --- Normal mode: apply to every channel bound to this control ---
    bool any = false;
    for (auto& kv : cfg.maps) {
        Mapping& m = kv.second;
        if (Match(m.vol, bt, ch, d1)) {
            float v = bt == 3 ? (float)((d2 << 7) | d1) / 16383.f : d2 / 127.f;
            EnsureAudio();                               // works even while the window is hidden
            Channel* c = FindChan(kv.first);
            if (c && c->ok) { c->SetVol(v); m.sentVol = (int)lroundf(v * 127); any = true; }
        }
        if (Match(m.mute, bt, ch, d1)) {
            // Toggle on press only: a Note with velocity > 0, or a CC rising past 64
            bool press;
            if (bt == 2) press = d2 > 0;
            else { press = d2 >= 64 && m.lastCC < 64; m.lastCC = d2; }
            if (press) {
                EnsureAudio();
                Channel* c = FindChan(kv.first);
                if (c && c->ok) { c->SetMute(!c->mute); any = true; }
            }
        }
    }
    if (any) { SendFeedback(false); Redraw(); }
}
