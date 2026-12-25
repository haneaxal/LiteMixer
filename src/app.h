// =============================================================================
//  app.h — the one shared header for LiteMixer
// =============================================================================
//
//  Every .cpp file includes this header. It holds:
//    1. Windows / GDI+ includes and the libraries we link
//    2. Small shared types (Channel, Settings, Hit, ...)
//    3. "extern" declarations of the global state (defined in one .cpp each)
//    4. Function prototypes, grouped by the file that implements them
//
//  If you want to know WHERE something lives, look at the section headers
//  below: each one names the .cpp file. See ARCHITECTURE.md for the big picture.
// =============================================================================
#pragma once

// ---- Windows headers --------------------------------------------------------
#define NOMINMAX                    // stop windows.h from defining min/max macros
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <windowsx.h>               // GET_X_LPARAM etc.
#include <algorithm>
namespace Gdiplus { using std::min; using std::max; }   // GDI+ needs min/max (we disabled the macros)
#include <objidl.h>
#include <gdiplus.h>                // 2D drawing (anti-aliased shapes, text, gradients)
#include <mmdeviceapi.h>            // Core Audio: list audio devices
#include <endpointvolume.h>         // Core Audio: master volume of a device
#include <audiopolicy.h>            // Core Audio: per-app volume ("sessions")
#include <shellapi.h>               // tray icon
#include <shellscalingapi.h>        // DPI per monitor
#include <dwmapi.h>                 // rounded window corners, border colour
#include <mmsystem.h>               // MIDI (WinMM)
#include <wrl/client.h>             // ComPtr: smart pointer that releases COM objects
#include <commdlg.h>                // Open / Save dialogs (theme import / export)
#include <string>
#include <vector>
#include <map>
#include <tuple>
#include <cmath>
#include <cwchar>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "version.lib")
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "comdlg32.lib")

using namespace Gdiplus;
using Microsoft::WRL::ComPtr;


// =============================================================================
//  Constants
// =============================================================================
enum { WM_APP_TRAY = WM_APP + 1,    // tray icon was clicked
       WM_APP_SHOW,                 // a second copy of the exe asked us to show the window
       WM_APP_MIDI,                 // a MIDI message arrived (posted from the MIDI thread)
       WM_APP_PRESENT,              // shaped window: show a new frame
       WM_APP_RELOADTHEME };        // "LiteMixer.exe --import" added a theme: reload settings + themes
enum { T_TICK = 1,                  // 30 fps timer while the window is open (meters, sync)
       T_IDLE = 2,                  // releases audio objects a few seconds after MIDI use
       T_MIDIRESCAN = 3 };          // re-opens MIDI devices after USB plug/unplug
enum { HK_MAIN = 1, HK_TEST = 2 };  // hotkey ids (TEST = used to check if a combo is free)
enum { V_MIXER = 0, V_SETTINGS = 1 };   // which page the window shows
enum { L_LIST = 0, L_CONSOLE = 1 };     // mixer layout


// =============================================================================
//  DPI scaling (window.cpp)
// =============================================================================
//  All sizes in the code are written for a 100% display (96 DPI).
//  Px(16) turns "16 design pixels" into real pixels for the current monitor.
extern float S;
inline float Px(float v) { return v * S; }


// =============================================================================
//  Palette — palette.cpp
// =============================================================================
//  The user can edit 8 colours (Settings > Design). Every other colour
//  (shadows, borders, knob gradients...) is DERIVED from those 8 by ApplyPalette().
static const int NCOL = 8;
static const int NPRESET = 4;
extern const wchar_t* COLOR_NAMES[NCOL];
extern const wchar_t* PRESET_NAMES[NPRESET];
extern const DWORD PRESETS[NPRESET][NCOL];

// The 8 editable colours (index order matches COLOR_NAMES)
extern Color C_BG, C_PANEL, C_ACCENT, C_FILL, C_TEXT, C_MUTED, C_GREEN, C_WARN;
// Derived colours
extern Color C_LINE, C_SEP, C_INSET, C_ACTIVE, C_SH, C_SH2, C_OFF, C_HILITE, C_ACCENT_HI,
             C_TEXT2, C_WARN_BG, C_WARN_TX, C_KNOB_T, C_KNOB_B, C_HOVER_TB;
inline const Color C_WHITE(255, 255, 255, 255);
// Plain GDI brushes for the level meters (drawn 30x per second, GDI is cheaper)
extern HBRUSH gBrGreen, gBrFill, gBrAccent;

Color RGBc(DWORD v);                               // 0xRRGGBB  -> Color
Color Mix(Color a, Color b, float t);              // blend a -> b by t (0..1)
float Lum(Color c);                                // relative luminance (0 dark .. 1 light)
float Contrast(Color a, Color b);                  // WCAG contrast ratio (1..21)
void  ToHSV(Color c, float& h, float& s, float& v);
DWORD FromHSV(float h, float s, float v);          // -> 0xRRGGBB
void  ApplyPalette();                              // recompute every colour from cfg.colors
void  CommitPalette();                             // save + update tray icon & window border


// =============================================================================
//  Themes — theme.cpp (loading, import/export) and style.cpp (drawing styles)
// =============================================================================
//  A theme changes the WHOLE look: drawing style, colours, fonts, knobs,
//  switches, paper and decorations. Every theme — built-in or imported — is a
//  plain-text ".litetheme" file (format: see "How to make a LiteMixer theme").
//  The current theme is `T`. Widgets ask Soft()/Sketch()/Flat() to decide how to draw.
enum { SURF_SOFT, SURF_SKETCH, SURF_FLAT };       // style of every box, button and card
enum { FILL_SOLID, FILL_CRAYON };                 // how coloured areas are filled
enum { KNOB_SOFT, KNOB_BALL };                    // slider handles
enum { SWK_SOFT, SWK_BALL, SWK_SMILEY };          // switch handles
enum { SEL_INSET, SEL_CIRCLE };                   // how a chosen option is marked
enum { PAPER_PLAIN, PAPER_RULED, PAPER_GRID };    // window background pattern
enum { A_TITLE_LEFT, A_TITLE_CENTER, A_TITLE_RIGHT,                       // decoration anchors
       A_FOOTER_LEFT, A_FOOTER_CENTER, A_FOOTER_RIGHT, A_FOOTER_FILL,
       A_BACK_TOP_LEFT, A_BACK_TOP_RIGHT, A_BACK_BOTTOM_LEFT, A_BACK_BOTTOM_RIGHT,   // behind the content
       A_BACK_CENTER,
       A_FRONT_TOP_LEFT, A_FRONT_TOP_CENTER, A_FRONT_TOP_RIGHT,                 // over the content, fixed to the window
       A_FRONT_BOTTOM_LEFT, A_FRONT_BOTTOM_CENTER, A_FRONT_BOTTOM_RIGHT,
       A_FRONT_BOTTOM_FILL };                                                    // repeated between the pillars (fire, waves)

struct Deco {                       // one decoration (sticker) on the window
    bool image = false;             // true: PNG file from the theme folder; false: built-in doodle
    std::wstring what;              // doodle name ("sun") or image file name
    DWORD color = 0; bool hasColor = false;
    int anchor = A_FOOTER_LEFT;
    float x = 0, y = 0, size = 24;  // offset and height, in design pixels
    float opacity = 1;              // 0..1
    float fps = 0;                  // its own speed (0 = meter_fps)
    int frames = 1;                 // more than 1: animated, the picture holds the frames side by side
};
// A picture used for one part of the UI ("skin"), from the theme's [skin] section.
//   slice  = border width in image pixels that must not be stretched (9-slice frames,
//            or the two ends of a slider track). 0 = stretch the whole picture.
//   tile   = repeat the middle instead of stretching it (wood grain, paper...).
//   edges  = repeat the border pieces too (knotwork, Greek key...); they are fitted to a
//            whole number of repeats so the pattern always closes.
//   out    = how far the picture sticks out past the part (design px): top, right, bottom, left.
struct SkinImg { std::wstring file; float s[4] = {}; float out[4] = {}; bool tile = false, edges = false;
                 bool Sliced() const { return s[0] + s[1] + s[2] + s[3] > 0; } };
// Drifting pictures over the window: petals, embers, sand, sparks ([particles] section).
enum { PF_NONE, PF_PATH, PF_TWINKLE };             // fade: never / fades along its way / blinks in place
struct Particles {
    std::vector<std::wstring> images;
    int count = 0; float size = 12, speed = 20, drift = 0, sway = 12, opacity = 1, content = 0.5f;
    bool spin = true; int fade = PF_NONE;
    bool free = false;              // area = window: may float over the see-through parts of a shaped window
};
struct Theme {
    std::wstring id, name, author, desc;
    std::wstring dir;               // folder with the theme's fonts/images ("res:<id>" = inside the exe)
    bool builtin = false;
    DWORD colors[NCOL];             // the theme's own colours
    int surface = SURF_SOFT, fill = FILL_SOLID, knob = KNOB_SOFT, switchKnob = SWK_SOFT;
    int selection = SEL_INSET, paper = PAPER_PLAIN;
    float corners = 1, inkWidth = 1.3f, wobble = 1, footer = 0;
    bool hasInk = false, hasHighlight = false, hasSwitchOn = false;
    DWORD ink = 0, highlight = 0, switchOn = 0;
    std::vector<DWORD> sectionColors;   // colours cycled through section headings
    bool upperLabels = true;            // "MASTER" vs "Master"
    bool bold = true;                   // bold labels/numbers/buttons
    std::vector<std::wstring> fontText, fontTitle, fontNum, fontFiles;
    float fontScale = 1, titleSize = 12, labelSize = 11;
    std::wstring bgImage, bgWide, preview;   // bgWide: optional background for the Console layout
    int bgMode = 0;                     // background_mode: 0 tile, 1 stretch, 2 cover
    std::vector<Deco> decos;
    // --- v1.3: picture skins and sizes ---
    std::map<std::wstring, SkinImg> skin;   // "card", "button", "knob", "meter_low"...
    float skinScale = 2;                // skin pictures are drawn at 1/skinScale of their pixel size (100% DPI)
    bool hasTitleColor = false; DWORD titleColor = 0;
    bool hasGlow = false; DWORD glow = 0; float glowSize = 6;
    float meterH = 4, meterStep = 11;   // List layout meter: thickness, segment pitch (design px)
    float meterV = 7, meterStepV = 8;   // Console layout meter
    // --- v1.4: scenery around the content, animation ---
    float side = 0;                     // empty space left and right of the content (pillars)
    float header = 0;                   // space between the title bar and the content (roof, scene)
    float labelGap = 0, cardGap = 0, stripGap = 0;   // extra room: heading->card, card->next heading, between strips
    int meterFrames = 1; float meterFps = 10;        // meter pictures hold this many frames side by side
    Particles part;
    // --- v1.4: the window can be cut to the shape of its frame ---
    bool shaped = false;                // window_shape = frame: transparent wherever no picture is drawn
    float inner[4] = {};                // frame_inner: where the background may show, as distances from the window edges (t, r, b, l)
    float sideTop = -1, sideBottom = 0; // pillars: distance from the top / bottom of the window (-1 = below the title bar)
    bool footerBehind = false;          // footer picture goes behind the pillars instead of in front
    bool titleCenter = false; float titleH = 36, titleX = 14, titleY = -1;     // title area height; where the lettering goes (centre y, -1 = middle)
    float btnW = 44, btnRight = 0, btnY = -1;        // title buttons: spacing, distance from the right edge, centre y
    float backX = 20;                   // centre x of the Back button (Settings)
    float minH = 0;                     // window is never lower than this
};
extern Theme T;                                    // the theme in use
extern std::vector<Theme> gThemes;                 // every theme that can be picked
extern std::wstring gThemeMsg; extern bool gThemeMsgErr;   // result line under Import/Export

inline bool Soft()   { return T.surface == SURF_SOFT; }
inline bool Sketch() { return T.surface == SURF_SKETCH; }
inline bool Flat()   { return T.surface == SURF_FLAT; }
inline bool Styled() { return !Soft() || !T.skin.empty(); }   // use style.cpp instead of the soft look
const SkinImg* Skin(const wchar_t* part);          // the theme's picture for a part, or nullptr
Bitmap* SkinBitmap(const wchar_t* part);           // ...loaded
void DrawNine(Graphics& g, const wchar_t* part, RectF r, float opacity = 1);       // 9-slice frame
void DrawBar(Graphics& g, const wchar_t* part, RectF r, bool vertical, float opacity = 1);   // 3-slice bar
void DrawSkinCentered(Graphics& g, const wchar_t* part, float cx, float cy, float opacity = 1);
void DrawColumn(Graphics& g, const wchar_t* part, RectF r);                         // 3-slice, top to bottom (pillars)
void DrawWide(Graphics& g, const wchar_t* part, float x, float y, float w, bool bottom);   // 3-slice, left to right, natural height
inline float TitleH() { return Px(T.titleH); }
int WindowH();                                     // window height for the content just measured
bool AnimDecos();                                  // any animated stickers?
void DrawAnimDecos(Graphics& g, float w, float h, float seconds);
inline bool Framed() { return T.shaped || T.side > 0 || T.header > 0 || Skin(L"header") || Skin(L"footer") || Skin(L"side_left") || Skin(L"side_right"); }
inline float WinW()  { return 392 + 2 * T.side; }  // window width in design px (List layout, Settings)
bool ThemeMoves();                                 // does the theme have anything animated?
bool Animated();                                   // ...and is animation allowed (setting + Windows option)?
void DrawParticles(Graphics& g, float w, float h, float seconds);
float GlowSpaced(Graphics* g, const std::wstring& s, Font* f, Color c, float x, float y, float sp);

void LoadThemes();                                 // built-in + %APPDATA%\LiteMixer\themes\*
const Theme* FindTheme(const std::wstring& id);
bool UseTheme(const std::wstring& id, bool applyColors);   // switch theme (fonts, colours, style)
bool ColorsEditable();                             // only Soft lets the user change colours
bool ImportTheme(const std::wstring& file);        // sets gThemeMsg
bool ExportTheme(const std::wstring& file);        // sets gThemeMsg
bool RemoveTheme(const std::wstring& id);          // imported themes only
std::wstring UpperIf(const std::wstring& s);       // uppercase if the theme wants "MASTER" labels
Bitmap* ThemeImage(const std::wstring& dir, const std::wstring& file);   // cached PNG/JPG
void ReleaseThemeImages();
void ReleaseCuts();                                // cut-out pieces of those pictures (style.cpp)

// style.cpp — drawing in the theme's style
Color Ink(BYTE alpha = 255);                       // pencil colour (sketch) / line colour
Color Highlight();                                 // crayon highlight / selection tint
void SketchLine(Graphics& g, PointF a, PointF b, Color c, float w, int salt);
void SketchBox(Graphics& g, RectF r, Color c, float w = 0, int salt = 0, bool onePass = false);
void SketchRound(Graphics& g, RectF r, float rad, Color c, float w = 0, int salt = 0);
void MarkerCircle(Graphics& g, RectF r, Color c, int salt = 0);
void Crayon(Graphics& g, RectF r, Color c, float strength = 1.f, int salt = 0);
void Ball(Graphics& g, float cx, float cy, float r, Color c);
void WavyLine(Graphics& g, float x0, float x1, float y, Color c, float w);
void Smiley(Graphics& g, float cx, float cy, float r);
float DoodleAspect(const std::wstring& name);      // width / height (0 = unknown doodle)
void Doodle(Graphics& g, const std::wstring& name, RectF b, const Color* color);

enum { SF_CARD, SF_BUTTON, SF_BUTTON_HOT, SF_PRESSED, SF_FIELD, SF_SELECTED, SF_HOVER };
void StyleBox(Graphics& g, RectF r, float rad, int kind);            // sketch/flat boxes
void StyleTrack(Graphics& g, RectF r);                               // slider track
void StyleFill(Graphics& g, RectF r, float rad, Color c);            // slider fill
void StyleKnob(Graphics& g, float cx, float cy, float r, bool active);
void StyleKnobV(Graphics& g, RectF kb, bool active);
void StyleSwitch(Graphics& g, float x, float y, bool on);
void StyleMeterSeg(Graphics& g, RectF r, bool lit, Color c, int frame = 0);
bool HasMeterBar(bool vertical);                                     // one long meter picture instead of segments
void StyleMeterBar(Graphics& g, RectF r, bool vertical, bool lit, int frame = 0);
bool HasMeterSkin();
void StyleSwatch(Graphics& g, RectF r, Color c);
void StyleRadio(Graphics& g, float cx, float cy, float r, bool on);
void DrawBackground(Graphics& g, float w, float h);
void DrawFrame(Graphics& g, float w, float h);                       // pillars, header, footer, front stickers
void DrawDecos(Graphics& g, bool title, RectF area, float titleEnd, float rightLimit);
void ThemeThumb(Graphics& g, const Theme& t, RectF r);


// =============================================================================
//  Settings — settings.cpp
// =============================================================================
//  Stored in %APPDATA%\LiteMixer\settings.ini
struct Binding {                    // one MIDI control
    int type = 0;                   // 0 none, 1 Control Change, 2 Note, 3 Pitch bend
    int ch = 0;                     // MIDI channel 0..15
    int num = 0;                    // CC number or note number
};
struct Mapping {                    // MIDI controls bound to ONE mixer channel
    Binding vol, mute;
    int lastCC = 0;                 // last value of a CC mute button (to detect "press")
    int sentVol = -1, sentMute = -1;// last values sent back to the controller (feedback)
};
struct Settings {
    bool hotkeyOn = true; UINT mods = MOD_CONTROL | MOD_ALT; UINT vk = 'M';
    bool hideOnBlur = true, atMouse = false;
    int layout = L_LIST;
    bool animate = true;                           // let themes move (petals, flickering meters)
    std::wstring theme = L"soft";                  // theme id (see theme.cpp)
    DWORD colors[NCOL];                            // the user's colours (start as the theme's colours)
    std::wstring midiIn, midiOut;                  // MIDI device names ("" = none)
    std::map<std::wstring, Mapping> maps;          // channel key ("out", "in", "app:spotify.exe") -> mapping
};
extern Settings cfg;
extern bool gFirstRun;                             // true if no settings file existed yet

std::wstring AppDataDir();                         // %APPDATA%\LiteMixer
void InitIniPath();
void LoadSettings();
void SaveSettings();
bool StartupOn();                                  // "Start with Windows" (registry Run key)
void SetStartup(bool on);


// =============================================================================
//  Audio — audio.cpp
// =============================================================================
//  A Channel is one strip in the mixer: the master output, the microphone,
//  or one app. Apps can have several audio "sessions" (e.g. browser tabs);
//  they are grouped by program, and changes are applied to all of them.
struct Sess { ComPtr<ISimpleAudioVolume> vol; ComPtr<IAudioMeterInformation> meter; };
struct Channel {
    int kind = 0;                       // 0 output, 1 input, 2 app
    std::wstring key;                   // stable id: "out", "in" or "app:<exe name>"
    std::wstring name, sub, path;       // display name, device name, exe path
    bool system = false;                // Windows "System sounds"
    bool ok = false;                    // has a working volume control
    bool mute = false;
    bool vert = false;                  // slider is vertical (console layout)
    float vol = 0;                      // 0..1
    float peak = 0;                     // current audio level 0..1
    float shown = 0;                    // level shown on the meter (falls slowly)
    float t0 = 0, t1 = 1;               // slider track ends in pixels (set while drawing)
    // Output/input device objects
    ComPtr<IMMDevice> dev; ComPtr<IAudioEndpointVolume> ev; ComPtr<IAudioMeterInformation> meter;
    std::wstring devId;
    // App sessions
    std::vector<Sess> sess;

    void Read();                        // read volume, mute and level from Windows
    void SetVol(float v);
    void SetMute(bool m);
};
struct DevInfo { std::wstring id, name; };

struct AudioState {
    ComPtr<IMMDeviceEnumerator> en;
    Channel out, in;                    // master output + microphone
    std::vector<Channel> apps;          // one per program playing sound
    ComPtr<IAudioSessionManager2> mgr; std::wstring mgrDev;
    bool loaded = false; DWORD lastRefresh = 0;
};
extern AudioState A;

std::vector<DevInfo> ListDevs(EDataFlow f);        // eRender = outputs, eCapture = inputs
std::wstring DefaultId(EDataFlow f);
void SetDefaultDev(const std::wstring& id);        // switch Windows' default device
HICON AppIcon(const std::wstring& path);           // cached icon of an exe
void Refresh();                                    // (re)load devices and apps
void ReleaseAudio();                               // free every audio object (when hidden)
Channel* FindChan(const std::wstring& key);


// =============================================================================
//  MIDI — midi.cpp
// =============================================================================
extern HMIDIIN hMidiIn;
extern HMIDIOUT hMidiOut;
std::vector<std::wstring> MidiInNames();
std::vector<std::wstring> MidiOutNames();
void CloseMidi();
void OpenMidi();                                   // open the devices named in cfg
void SendFeedback(bool force);                     // send current values back to the controller
void OnMidi(DWORD msg);                            // handle one incoming MIDI message


// =============================================================================
//  UI state + hit testing — window.cpp
// =============================================================================
//  The UI is drawn by code (no buttons/controls from Windows). While drawing,
//  every clickable area is recorded as a "Hit". Mouse code then asks
//  HitAt(x, y) what is under the cursor.
enum HitKind { H_NONE, H_TITLE, H_CLOSE, H_GEAR, H_BACK, H_LAYOUTBTN, H_DEVHDR, H_DEVPICK, H_MUTE, H_SLIDER, H_ROW,
               H_TOGGLE, H_CHANGEKEY, H_MIDIHDR, H_MIDIPICK, H_CLEARMAP, H_QUIT, H_SOUNDSET,
               H_TAB, H_LAYOUTSEG, H_COLORROW, H_WHEEL, H_BRIGHT, H_HEX, H_PRESET, H_RESETCOLORS,
               H_THEME, H_IMPORTTHEME, H_EXPORTTHEME, H_REMOVETHEME };
struct Hit { RECT rc; int kind, param; std::wstring key; };
struct MeterSlot { std::wstring key; std::vector<RECT> segs; bool vert = false; };   // segs ordered low -> high
struct IconSlot { HICON h; RECT rc; };

extern HINSTANCE gInst;
extern HWND gWnd;
extern bool gVisible, gDirty, gMenuOpen, gCapturing;
extern int gView, gTab;                           // page; settings tab (0 General, 1 Audio, 2 Design)
extern std::wstring gExpanded;                    // which dropdown is open: "out", "in", "midiin", "midiout"
extern std::vector<DevInfo> gPick;                // devices shown in an open device dropdown
extern std::vector<std::wstring> gMidiPick;       // MIDI devices in an open dropdown ([0] = None)
extern std::wstring gLearnKey; extern int gLearnWhat;   // MIDI learn: channel key, 0 volume / 1 mute
extern std::wstring gDragKey, gHotkeyErr;
extern int gDragKind;                             // 0 none, 1 volume slider, 2 colour wheel, 3 brightness
extern int gScroll, gMaxScroll, gScrollX, gMaxScrollX, gW, gH;
extern float gContentH, gContentW;
extern DWORD gLastHide;
extern std::vector<Hit> gHits;
extern Hit gHover;
extern std::vector<MeterSlot> gMeters;
extern std::vector<IconSlot> gIcons;
extern unsigned gMeterSig;
// Design tab editing state
extern int gColorSel;
extern float gHue, gSat, gVal;
extern float gWheelCx, gWheelCy, gWheelR, gBrX0, gBrX1;
extern bool gHexEdit; extern std::wstring gHexBuf;

void AddHit(float x, float y, float w, float h, int kind, int param = 0, const std::wstring& key = L"");
bool IsHover(int kind, int param = 0, const std::wstring& key = L"");
const Hit* HitAt(int x, int y);

// Rendering + window placement (window.cpp)
void RenderAll(Graphics* g, float w, float h);    // draw everything (g == nullptr: measure only)
HDC CacheDC();                                    // the off-screen picture of the window
HBITMAP CacheBitmap();
void EnsureCache(int w, int h);
void FreeCache();
void RenderCache();
void PaintMeters(HDC dc);
void PaintWindow(HDC dc, const RECT& rc);         // cache + meters + particles -> screen
HDC  ComposeFrame();                              // the same, into a picture with transparency (shaped windows)
void Present();                                   // shaped windows: show that picture
void Repaint(const RECT* rc = nullptr);           // ask for a repaint, whatever kind of window it is
bool SaveCache(const wchar_t* path, const CLSID* png, bool desk);
int  MeterLit(float peak, int n);
void ComputeScale();
void Relayout(bool reposition);                   // resize/move the window to fit the content
void Redraw();
void RefreshAndLayout();
void EnsureAudio();


// =============================================================================
//  Fonts + drawing primitives — draw.cpp
// =============================================================================
//  Convention used by EVERY drawing function in this project:
//    Graphics* g == nullptr  ->  don't draw, only compute sizes and record hits.
//  That lets us "dry-run" a page to learn its height before drawing it.
extern Font *fTitle, *fLabel, *fBody, *fName, *fSub, *fVal, *fKey, *fBtn, *fChip, *fTab, *fHex, *fSmallMono;
extern Graphics* gMG;                              // graphics used only for measuring text

void InitFonts();
void ApplyThemeFonts();                            // pick the theme's font families (+ its .ttf files)
void MakeFonts();                                  // (re)create fonts for the current DPI and theme
float FH(Font* f);                                 // font line height

void RoundPath(GraphicsPath& p, RectF r, float rad);
void FillRound(Graphics& g, RectF r, float rad, const Brush& b);
void FillRound(Graphics& g, RectF r, float rad, Color c);
void SoftShadow(Graphics& g, RectF r, float rad, float off, float blur, Color c, float strength = 1.f);
void Raised(Graphics& g, RectF r, float rad, float off, float blur, Color fill);   // looks pushed out
void Inset(Graphics& g, RectF r, float rad, Color fill, float d);                  // looks pressed in
void Text(Graphics* g, const std::wstring& s, Font* f, Color c, float x, float y, float maxW = 0, bool right = false, bool center = false);
float Measure(const std::wstring& s, Font* f);
float Spaced(Graphics* g, const std::wstring& s, Font* f, Color c, float x, float y, float sp);

enum { IC_SPK, IC_SPK_OFF, IC_MIC, IC_MIC_OFF, IC_CHEV_DOWN, IC_CHEV_UP, IC_CHEV_LEFT, IC_CLOSE, IC_GEAR, IC_WARN,
       IC_CHECK, IC_FADERS_V, IC_FADERS_H };
void DrawIcon(Graphics& g, int t, float cx, float cy, float s, Color c, float stroke = 2.f);


// =============================================================================
//  Widgets (reusable UI pieces) — widgets.cpp
// =============================================================================
extern int gSectionIdx;                            // which section colour is next (reset per render)
void Card(Graphics* g, float x, float y, float w, float h);
void Sep(Graphics* g, float x, float y, float w);
float Section(Graphics* g, const wchar_t* label, float x, float y);
float SmallLabel(Graphics* g, const std::wstring& s, float x, float y, Color c);   // returns end x
void Knob(Graphics& g, RectF kb, float rad);
void Slider(Graphics* g, Channel* c, float x, float y, float w, float h);
void SliderV(Graphics* g, Channel* c, float x, float y, float w, float h);
void MuteBtn(Graphics* g, Channel* c, float x, float y, float s);
std::wstring ValueStr(Channel* c);
void ValueText(Graphics* g, Channel* c, float right, float cy);
void Meter(Graphics* g, Channel* c, float x, float y, float w, float h);
void MeterV(Graphics* g, Channel* c, float x, float y, float w, float h);
float Chip(Graphics* g, const wchar_t* label, float x, float cy);
bool HasMidi(const std::wstring& key);
float MidiChip(Graphics* g, const std::wstring& key, float right, float cy);
void LearnOutline(Graphics* g, const std::wstring& key, RectF r);
std::wstring LearnHint();
void Switch(Graphics* g, float x, float y, bool on);
float PickList(Graphics* g, float x, float y, float w, const std::vector<std::wstring>& names, int cur, int kind);
void ChannelIcon(Graphics* g, Channel& c, float ix, float iy, float is);
void HoverRow(Graphics* g, int kind, int param, bool expanded, RectF r);
float Segmented(Graphics* g, float x, float y, float w, const std::vector<std::wstring>& opts, int cur, int kind);
float ToggleRow(Graphics* g, float x, float y, float w, const wchar_t* title, const wchar_t* sub, bool on, int id, bool sep);
float GhostButton(Graphics* g, const wchar_t* label, float x, float y, int kind);

// Draws a raised card sized to whatever `rows` draws inside it.
// It calls `rows` twice: once to measure (g = nullptr), once to draw.
template <class F> float CardOf(Graphics* g, float x, float y, float w, F rows) {
    float h = rows(nullptr, x, y, w) - y;
    Card(g, x, y, w, h);
    return rows(g, x, y, w);
}


// =============================================================================
//  Pages — view_mixer.cpp, view_settings.cpp, view_design.cpp
// =============================================================================
float DrawList(Graphics* g, float x, float y, float w);      // mixer, List layout
PointF DrawConsole(Graphics* g, float x, float y);           // mixer, Console layout
float DrawSettings(Graphics* g, float x, float y, float w);  // settings (all tabs)
std::wstring KeyText(UINT mods, UINT vk);                    // "Ctrl + Alt + M"
float DrawDesign(Graphics* g, float x, float y, float w);    // settings > Design tab
void SelectColor(int i);
void SetSelColor(DWORD rgb);
void ReleaseWheelBitmap();


// =============================================================================
//  App lifecycle: tray, hotkey, show/hide — app.cpp
// =============================================================================
extern UINT gTaskbarMsg;
extern NOTIFYICONDATAW gNid;
extern HICON gIconBig, gIconSm;
HICON MakeIcon(int sz);
void UpdateTray();
bool RegHotkey();
void Balloon(const wchar_t* title, const std::wstring& text);
void AddTray();
void TrimMem();
void HideMixer();
void ResetViewState();
void ShowMixer(int view);
void Toggle();


// =============================================================================
//  Input: clicks, drags, keys, timer — input.cpp
// =============================================================================
void DragTo(int x, int y);
void OpenPicker(const std::wstring& key);
void ApplyHex();
void OnClick(const Hit& h, int x, int y);
void ChannelMenu(const std::wstring& key, POINT screen);
void ImportThemeDialog();
void ExportThemeDialog();
void OnTick();
