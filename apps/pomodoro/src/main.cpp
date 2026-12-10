// Pomodoro (Pomodoro.exe): a focus timer in the tray. The icon is a tomato while nothing runs and the minutes left
// (then the seconds) on a red, green or blue tile while a focus session or a break counts down; outlined while paused.
// A widget on the taskbar shows the time left as minutes and seconds next to a progress ring (shared/taskbar_widget.h).
// A click on either starts, pauses and resumes; the wheel over the widget gives a minute more or less; the right-click
// menu holds skip, stop and the settings. A Windows notification and a sound say when a phase ends. It wakes only
// while counting: once a second while the widget shows seconds, else once a minute (each second in the last one).
// Answers the other Krispy apps per shared/krispy_sync.h. See apps/pomodoro/README.md.
#include <windows.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <dwmapi.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "i18n.h"
#include "krispy_sync.h"
#include "memory_trim.h"
#include "pomodoro_model.h"
#include "settings_page.h"
#include "taskbar_widget.h"
#include "tray_basics.h"
#include "tray_draw.h"

// libstdc++'s default terminate handler prints the demangled exception type: ~55 KB of demangler this app does not
// need (as in the hub).
namespace __gnu_cxx {
void __verbose_terminate_handler() { std::abort(); }
}  // namespace __gnu_cxx

namespace {

using pomodoro::Phase;
using tray_draw::Rgb;

constexpr krispy::AppId kSelf = krispy::AppId::Pomodoro;
constexpr const wchar_t* kAppName = L"Pomodoro";
constexpr const wchar_t* kRunValue = L"KrispyPomodoro";
constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT WM_TOGGLE = WM_APP + 2;  // a second start of Pomodoro.exe: start or pause
constexpr UINT ICON_ID = 1;
constexpr UINT_PTR TIMER_TICK = 1, TIMER_PROMOTE = 2;

enum : UINT {
    ID_TOGGLE = 100, ID_SKIP, ID_STOP, ID_SETTINGS, ID_EXIT, ID_W_SHOW,
    ID_WIDGET_FIRST = 800,  // + 0..63: taskbar_widget's position and look items
};
// How the taskbar timer looks.
enum Style : int { kStyleMinimal = 0, kStylePill = 1 };
// What plays when a phase ends.
enum Sound : int { kSoundOff = 0, kSoundNotification = 1, kSoundChime = 2, kSoundAlarm = 3 };

HINSTANCE g_inst;
HWND g_hwnd;
UINT g_taskbarCreatedMsg;
bool g_light = false;
tray_basics::Tray g_tray;
HICON g_icon = nullptr;
std::wstring g_iconKey;  // what the icon shows (redrawn only when it changes)
int g_promoteTries = 0;

pomodoro::Settings g_set;
pomodoro::Timer g_timer;
pomodoro::Today g_today;
int g_sound = kSoundNotification;
int g_goal = 0;            // focus sessions a day; 0: no goal
pomodoro::History g_history;  // focus minutes a day, for the settings window's chart

// The shortcut that starts / pauses from anywhere. -1 (never chosen): the first start takes the first free one.
struct Hotkey { UINT mods, key; const wchar_t* name; };
constexpr Hotkey kHotkeys[] = { { 0, 0, L"" }, { MOD_CONTROL | MOD_ALT, 'P', L"Ctrl+Alt+P" }, { MOD_WIN | MOD_ALT, 'P', L"Win+Alt+P" },
                                { MOD_CONTROL | MOD_ALT, VK_SPACE, L"Ctrl+Alt+Space" } };
constexpr int HOTKEY_ID = 1;
int g_hotkey = -1;
bool g_hotkeyOk = false;
bool g_iconTime = true;    // the time on the tray icon (else always the tomato)
struct WidgetSettings {
    bool show = true;      // on the taskbar
    bool seconds = true;   // minutes and seconds (else minutes, seconds in the last one)
    int style = kStyleMinimal;
    bool name = false;     // the phase's name after the time
    bool hideStopped = false;
} g_w;

// ---- settings -------------------------------------------------------------------------------------

using tray_basics::LoadDword;
using tray_basics::SaveDword;

void LoadSettings() {
    pomodoro::Settings s;
    s.focusMin = (int)LoadDword(L"PomodoroFocus", 25);
    s.shortMin = (int)LoadDword(L"PomodoroShortBreak", 5);
    s.longMin = (int)LoadDword(L"PomodoroLongBreak", 15);
    s.longEvery = (int)LoadDword(L"PomodoroLongEvery", 4);
    s.autoBreak = LoadDword(L"PomodoroAutoBreak", 1) != 0;
    s.autoFocus = LoadDword(L"PomodoroAutoFocus", 0) != 0;
    g_set = pomodoro::Sanitized(s);
    g_sound = (int)LoadDword(L"PomodoroSoundKind", LoadDword(L"PomodoroSound", 1) ? kSoundNotification : kSoundOff);
    if (g_sound < kSoundOff || g_sound > kSoundAlarm) g_sound = kSoundNotification;
    g_goal = pomodoro::Clamp((int)LoadDword(L"PomodoroDailyGoal", 0), 0, 12);  // the settings window's range
    g_iconTime = LoadDword(L"PomodoroIconTime", 1) != 0;
    g_w.show = LoadDword(L"PomodoroWidget", 1) != 0;
    g_w.seconds = LoadDword(L"PomodoroWidgetSeconds", 1) != 0;
    g_w.style = LoadDword(L"PomodoroWidgetStyle", kStyleMinimal) == kStylePill ? kStylePill : kStyleMinimal;
    g_w.name = LoadDword(L"PomodoroWidgetPhase", 0) != 0;
    g_w.hideStopped = LoadDword(L"PomodoroWidgetHideStopped", 0) != 0;

    g_hotkey = (int)LoadDword(L"PomodoroHotkey", (DWORD)-1);
    if (g_hotkey >= (int)ARRAYSIZE(kHotkeys)) g_hotkey = -1;
    {
        wchar_t buf[1024] = {};
        DWORD sz = sizeof(buf);
        if (RegGetValueW(HKEY_CURRENT_USER, krispy::kSettingsKey, L"PomodoroHistory", RRF_RT_REG_SZ, nullptr, buf, &sz) == ERROR_SUCCESS)
            g_history = pomodoro::History::Load(buf);
    }
    g_today.day = LoadDword(L"PomodoroDay", 0);
    g_today.sessions = LoadDword(L"PomodoroToday", 0);
    g_today.minutes = LoadDword(L"PomodoroTodayMinutes", 0);
    if (g_today.minutes && !g_history.On(g_today.day) && (g_history.days.empty() || g_history.days.front().day < g_today.day))
        g_history.Add(g_today.day, g_today.minutes);  // today's sessions from before the history was kept
}

void SaveSettings() {
    SaveDword(L"PomodoroFocus", (DWORD)g_set.focusMin);
    SaveDword(L"PomodoroShortBreak", (DWORD)g_set.shortMin);
    SaveDword(L"PomodoroLongBreak", (DWORD)g_set.longMin);
    SaveDword(L"PomodoroLongEvery", (DWORD)g_set.longEvery);
    SaveDword(L"PomodoroAutoBreak", g_set.autoBreak);
    SaveDword(L"PomodoroAutoFocus", g_set.autoFocus);
    SaveDword(L"PomodoroSoundKind", (DWORD)g_sound);
    SaveDword(L"PomodoroDailyGoal", (DWORD)g_goal);
    SaveDword(L"PomodoroIconTime", g_iconTime);
    SaveDword(L"PomodoroWidget", g_w.show);
    SaveDword(L"PomodoroWidgetSeconds", g_w.seconds);
    SaveDword(L"PomodoroWidgetStyle", (DWORD)g_w.style);
    SaveDword(L"PomodoroWidgetPhase", g_w.name);
    SaveDword(L"PomodoroWidgetHideStopped", g_w.hideStopped);
    if (g_hotkey >= 0) SaveDword(L"PomodoroHotkey", (DWORD)g_hotkey);
}

void SaveHistory() {
    std::wstring v = g_history.Save();
    RegSetKeyValueW(HKEY_CURRENT_USER, krispy::kSettingsKey, L"PomodoroHistory", REG_SZ, v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
}

// Registers the chosen start / pause shortcut (none: off). On the first start it takes the first one that is free.
void RegisterToggleHotkey() {
    UnregisterHotKey(g_hwnd, HOTKEY_ID);
    g_hotkeyOk = false;
    if (g_hotkey < 0) {
        for (int k = 1; k < (int)ARRAYSIZE(kHotkeys); ++k)
            if (RegisterHotKey(g_hwnd, HOTKEY_ID, kHotkeys[k].mods | MOD_NOREPEAT, kHotkeys[k].key)) {
                g_hotkey = k, g_hotkeyOk = true;
                SaveDword(L"PomodoroHotkey", (DWORD)k);
                return;
            }
        g_hotkey = 0;
        SaveDword(L"PomodoroHotkey", 0);
        return;
    }
    const Hotkey& k = kHotkeys[g_hotkey];
    g_hotkeyOk = k.key && RegisterHotKey(g_hwnd, HOTKEY_ID, k.mods | MOD_NOREPEAT, k.key);
}

unsigned TodayStamp() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return t.wYear * 10000u + t.wMonth * 100u + t.wDay;
}

void SaveToday() {
    SaveDword(L"PomodoroDay", g_today.day);
    SaveDword(L"PomodoroToday", g_today.sessions);
    SaveDword(L"PomodoroTodayMinutes", g_today.minutes);
}

// ---- words ----------------------------------------------------------------------------------------

const wchar_t* PhaseName(Phase p) {
    switch (p) {
        case Phase::Focus: return T(L"Focus");
        case Phase::ShortBreak: return T(L"Short break");
        case Phase::LongBreak: return T(L"Long break");
    }
    return L"";
}

std::wstring Minutes(int m) { return TF(L"{minutes} min", { { L"minutes", std::to_wstring(m) } }); }

std::wstring EndsAt(std::uint64_t leftMs) {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u{ { ft.dwLowDateTime, ft.dwHighDateTime } };
    u.QuadPart += leftMs * 10000ULL;
    FILETIME end{ u.LowPart, u.HighPart }, local;
    SYSTEMTIME st;
    FileTimeToLocalFileTime(&end, &local);
    FileTimeToSystemTime(&local, &st);
    wchar_t buf[64];
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &st, nullptr, buf, ARRAYSIZE(buf));
    return buf;
}

// One line on what is going on: "Focus: 12:34 left (ends at 14:35)", "Focus paused: 12:34 left", "Ready: focus, 25 min".
std::wstring StateLine() {
    std::uint64_t left = g_timer.Left(GetTickCount64(), g_set);
    std::wstring name = PhaseName(g_timer.phase);
    if (!g_timer.running) return TF(L"Ready: {phase}, {length}", { { L"phase", name }, { L"length", Minutes((int)(left / 60000)) } });
    if (g_timer.paused) return TF(L"{phase} paused: {time} left", { { L"phase", name }, { L"time", pomodoro::Clock(left) } });
    return TF(L"{phase}: {time} left (ends at {end})", { { L"phase", name }, { L"time", pomodoro::Clock(left) }, { L"end", EndsAt(left) } });
}

// "Today: 3 of 8 focus sessions (1 h 15 min)"
std::wstring TodayLine() {
    g_today.Roll(TodayStamp());
    unsigned h = g_today.minutes / 60, min = g_today.minutes % 60;
    std::wstring total = h ? TF(L"{hours} h {minutes} min", { { L"hours", std::to_wstring(h) }, { L"minutes", std::to_wstring(min) } }) : Minutes((int)min);
    if (g_goal > 0)
        return TF(L"Today: {count} of {goal} focus sessions ({time})",
                  { { L"count", std::to_wstring(g_today.sessions) }, { L"goal", std::to_wstring(g_goal) }, { L"time", total } });
    return g_today.sessions == 1 ? TF(L"Today: 1 focus session ({time})", { { L"time", total } })
                                 : TF(L"Today: {count} focus sessions ({time})", { { L"count", std::to_wstring(g_today.sessions) }, { L"time", total } });
}

// ---- tray icon -----------------------------------------------------------------------------------

Rgb PhaseColor(Phase p) {
    switch (p) {
        case Phase::Focus: return { 229, 57, 53 };
        case Phase::ShortBreak: return { 46, 160, 67 };
        case Phase::LongBreak: return { 47, 129, 247 };
    }
    return { 128, 128, 128 };
}

// A tomato: a red round fruit with a green leaf on top.
HICON DrawTomato(int S) {
    tray_draw::Image img(S);
    float u = S / 16.0f;
    img.FillCircle(8 * u, 9.3f * u, 6.4f * u, { 229, 57, 53 });
    img.FillCircle(5.6f * u, 7.2f * u, 1.6f * u, { 255, 255, 255 }, 0.35f);  // a highlight
    Rgb leaf{ 67, 160, 71 };
    img.FillRound(4.2f * u, 2.0f * u, 11.8f * u, 4.4f * u, 1.2f * u, leaf);
    img.FillRound(7.2f * u, 0.3f * u, 8.8f * u, 3.4f * u, 0.8f * u, leaf);
    return img.ToIcon();
}

// The time left on a rounded tile in the phase's colour (outlined while paused).
HICON DrawCountdown(int S, int number, bool seconds, Phase phase, bool paused) {
    tray_draw::Image img(S);
    Rgb c = PhaseColor(phase);
    float rad = S * 0.24f;
    Rgb text{ 255, 255, 255 };
    if (paused) {
        img.StrokeRound(0, 0, (float)S, (float)S, rad, std::max(1.0f, S / 10.0f), c);
        text = g_light ? Rgb{ 0, 0, 0 } : Rgb{ 255, 255, 255 };
    } else {
        img.FillRound(0, 0, (float)S, (float)S, rad, c);
    }
    std::wstring n = std::to_wstring(number);
    float pad = S * (n.size() > 2 ? 0.08f : 0.14f);
    float h = S * (seconds ? 0.50f : 0.62f);  // seconds a little smaller: the last minute reads differently
    img.Text(n.c_str(), L"Segoe UI", FW_BOLD, pad, (S - h) / 2, S - pad * 2, h, text);
    return img.ToIcon();
}

void UpdateIcon(bool force = false) {
    const int S = tray_basics::TrayIconSize();
    std::uint64_t left = g_timer.Left(GetTickCount64(), g_set);
    bool seconds = false;
    int number = pomodoro::IconNumber(left, seconds);
    std::wstring key = std::to_wstring(S) + (g_light ? L"L" : L"D");
    const bool countdown = g_timer.running && g_iconTime;
    if (countdown) key += L"|" + std::to_wstring((int)g_timer.phase) + (g_timer.paused ? L"p" : L"r") + std::to_wstring(number) + (seconds ? L"s" : L"m");
    std::wstring tip = std::wstring(kAppName) + L"\n" + StateLine();
    if (!g_timer.running) tip += L"\n" + std::wstring(T(L"Click to start"));
    if (!force && g_tray.added && key == g_iconKey) {
        g_tray.Show(g_icon, tip);  // the tooltip's seconds
        return;
    }
    HICON icon = countdown ? DrawCountdown(S, number, seconds, g_timer.phase, g_timer.paused) : DrawTomato(S);
    g_tray.Show(icon, tip);
    if (g_icon) DestroyIcon(g_icon);
    g_icon = icon;
    g_iconKey = key;
}

// ---- taskbar widget ------------------------------------------------------------------------------
// Two styles (the menu's "Style"): Minimal, a dot, the time and a thin progress line (the default); Pill, a pill in
// the phase colour that fills as the phase goes on. Each has its own hover card.

const wchar_t* kFont = L"Segoe UI";

// What the widget shows as the time: "24:13", or with seconds off "24 min" (then "0:45" in the last minute).
std::wstring WidgetTime(std::uint64_t left) {
    if (g_w.seconds) return pomodoro::Clock(left);
    bool seconds = false;
    int n = pomodoro::IconNumber(left, seconds);
    return seconds ? pomodoro::Clock(left) : Minutes(n);
}

std::wstring WidgetName() {
    if (!g_timer.running) return T(L"Ready");
    if (g_timer.paused) return T(L"Paused");
    return PhaseName(g_timer.phase);
}

// Digits as zeros: the widget keeps its width while the time counts down (Segoe UI's digits are all as wide).
std::wstring Zeroed(std::wstring s) {
    for (auto& c : s)
        if (c >= L'0' && c <= L'9') c = L'0';
    return s;
}

// The phase after this one: a break after focus (the long one at the end of a round), focus after a break.
Phase NextPhase() {
    if (g_timer.phase != Phase::Focus) return Phase::Focus;
    return g_set.longEvery > 0 && g_timer.Round(g_set) == g_set.longEvery ? Phase::LongBreak : Phase::ShortBreak;
}

// How much of the phase is done, 0..1 (0 while stopped).
float DonePart(std::uint64_t left, std::uint64_t full) {
    if (!g_timer.running || !full) return 0;
    return 1 - std::min(1.0f, (float)left / (float)std::max(left, full));
}

struct WidgetLayout {
    int pad, timePx, namePx, timeW, nameW;
    int lead;  // Minimal: the dot; Pill: the play/pause sign
    int gap;
};
WidgetLayout MakeWidgetLayout(int dpi) {
    WidgetLayout L;
    const bool pill = g_w.style == kStylePill;
    L.pad = MulDiv(pill ? 4 : 8, dpi, 96);
    L.timePx = MulDiv(pill ? 14 : 15, dpi, 96);
    L.namePx = MulDiv(12, dpi, 96);
    L.lead = MulDiv(pill ? 12 : 8, dpi, 96);
    L.gap = MulDiv(pill ? 6 : 7, dpi, 96);
    std::uint64_t now = GetTickCount64(), left = g_timer.Left(now, g_set), full = g_timer.Full(g_set);
    std::wstring a = Zeroed(WidgetTime(left)), b = Zeroed(WidgetTime(std::max(left, full)));
    L.timeW = std::max(tray_draw::Image::Measure(a.c_str(), kFont, FW_SEMIBOLD, L.timePx), tray_draw::Image::Measure(b.c_str(), kFont, FW_SEMIBOLD, L.timePx)) + 1;
    L.nameW = 0;
    if (g_w.name)
        for (const wchar_t* n : { T(L"Ready"), T(L"Paused"), PhaseName(Phase::Focus), PhaseName(Phase::ShortBreak), PhaseName(Phase::LongBreak) })
            L.nameW = std::max(L.nameW, tray_draw::Image::Measure(n, kFont, FW_NORMAL, L.namePx) + MulDiv(6, dpi, 96));
    return L;
}

SIZE WidgetSize(int dpi, bool vertical, int thickness) {
    WidgetLayout L = MakeWidgetLayout(dpi);
    const int across = std::max(MulDiv(24, dpi, 96), thickness - MulDiv(8, dpi, 96));
    if (vertical) return { across, MulDiv(g_w.name ? 46 : 32, dpi, 96) };
    const int inner = L.lead + L.gap + L.timeW + L.nameW;
    if (g_w.style == kStylePill) return { L.pad + MulDiv(10, dpi, 96) + inner + MulDiv(12, dpi, 96) + L.pad, std::min(across, MulDiv(40, dpi, 96)) };
    return { L.pad + inner + L.pad, std::min(across, MulDiv(40, dpi, 96)) };
}

// The phase colour a little lighter on a dark taskbar, so text in it stays readable.
Rgb Readable(Rgb c, bool light) {
    if (light) return c;
    return { (BYTE)(c.r + (255 - c.r) / 3), (BYTE)(c.g + (255 - c.g) / 3), (BYTE)(c.b + (255 - c.b) / 3) };
}

// Play while stopped or paused; pause while counting: what a click does.
// Drawn rather than taken from the icon font, whose signs are thin outlines at this size.
void PlayPause(tray_draw::Image& img, float cx, float cy, float size, Rgb c, float alpha) {
    if (g_timer.Counting()) {  // two rounded bars
        const float bw = size * 0.24f, bh = size * 0.72f, gap = size * 0.2f, r = bw * 0.35f;
        img.FillRound(cx - gap / 2 - bw, cy - bh / 2, cx - gap / 2, cy + bh / 2, r, c, alpha);
        img.FillRound(cx + gap / 2, cy - bh / 2, cx + gap / 2 + bw, cy + bh / 2, r, c, alpha);
        return;
    }
    // a triangle pointing right, a little right of centre so it looks centred
    const float ax = cx - size * 0.26f, ay = cy - size * 0.38f, bx = ax, by = cy + size * 0.38f, tx = cx + size * 0.38f, ty = cy;
    auto edge = [](float x0, float y0, float x1, float y1, float px, float py) { return (x1 - x0) * (py - y0) - (y1 - y0) * (px - x0); };
    img.Shape(c, alpha, [&](float px, float py) {
        return edge(ax, ay, tx, ty, px, py) >= 0 && edge(tx, ty, bx, by, px, py) >= 0 && edge(bx, by, ax, ay, px, py) >= 0;
    }, false, ax - 1, ay - 1, tx + 1, by + 1);
}

// Minimal (the default):   * 24:13  Focus        a dot in the phase colour, the time, the phase (optional),
//                           ========-----        and a thin line of the time done under them.
// Stopped, the dot is a ring in the colour of the phase a click starts; over the widget it becomes play / pause.
void PaintMinimal(tray_draw::Image& img, int dpi, POINT hot, const WidgetLayout& L) {
    const bool light = taskbar_widget::LightTaskbar(), hovered = hot.x >= 0, vertical = img.h > img.w;
    const Rgb fg = light ? Rgb{ 0, 0, 0 } : Rgb{ 255, 255, 255 };
    const std::uint64_t left = g_timer.Left(GetTickCount64(), g_set), full = g_timer.Full(g_set);
    const bool counting = g_timer.Counting();
    const Rgb pc = PhaseColor(g_timer.phase);  // while stopped: the phase a click starts
    const Rgb timeColor = counting && left < 60000 ? Readable(pc, light) : fg;
    const float textAlpha = counting ? 1.0f : 0.7f, part = DonePart(left, full);
    const std::wstring time = WidgetTime(left), name = WidgetName();
    const int lineH = MulDiv(3, dpi, 96), timeH = L.timePx + MulDiv(4, dpi, 96), gapV = MulDiv(3, dpi, 96);

    auto lead = [&](float cx, float cy) {
        if (hovered || g_timer.paused) PlayPause(img, cx, cy, L.lead * 1.5f, fg, hovered ? 1.0f : 0.85f);
        else if (counting) img.FillCircle(cx, cy, L.lead / 2.0f, pc);
        else img.Arc(cx, cy, L.lead / 2.0f - 0.5f, std::max(1.5f, L.lead / 5.0f), 1, pc, 0.9f);
    };
    auto line = [&](int x0, int x1, int y) {
        img.FillRound((float)x0, (float)y, (float)x1, (float)(y + lineH), lineH / 2.0f, fg, 0.18f);
        if (part > 0) img.FillRound((float)x0, (float)y, x0 + std::max((float)lineH, (x1 - x0) * part), (float)(y + lineH), lineH / 2.0f, pc,
                                    g_timer.paused ? 0.55f : 1.0f);
    };

    if (vertical) {
        const int m = MulDiv(4, dpi, 96);
        int y = (img.h - timeH - gapV - lineH - (g_w.name ? L.namePx + gapV : 0)) / 2;
        img.Label(time.c_str(), kFont, FW_SEMIBOLD, std::min(L.timePx, MulDiv(13, dpi, 96)), 0, y, img.w, timeH, timeColor, DT_CENTER, textAlpha);
        y += timeH + gapV;
        line(m, img.w - m, y);
        y += lineH + gapV;
        if (g_w.name) img.Label(name.c_str(), kFont, FW_NORMAL, MulDiv(10, dpi, 96), 0, y, img.w, L.namePx + 2, fg, DT_CENTER, 0.7f);
        return;
    }
    const int top = (img.h - timeH - gapV - lineH) / 2;
    const int x = L.pad, tx = x + L.lead + L.gap;
    lead(x + L.lead / 2.0f, top + timeH / 2.0f);
    img.Label(time.c_str(), kFont, FW_SEMIBOLD, L.timePx, tx, top, L.timeW + 2, timeH, timeColor, DT_LEFT, textAlpha);
    if (g_w.name) img.Label(name.c_str(), kFont, FW_NORMAL, L.namePx, tx + L.timeW + MulDiv(6, dpi, 96), top + MulDiv(1, dpi, 96), L.nameW, timeH, fg, DT_LEFT, 0.7f);
    line(tx, img.w - L.pad, top + timeH + gapV);
}

// Pill:  ( || 24:13 Focus )   a rounded pill in the phase colour that fills from the left as the phase goes on.
// Stopped it is a quiet outline in the colour of the phase a click starts, with a play sign.
void PaintPill(tray_draw::Image& img, int dpi, POINT hot, const WidgetLayout& L) {
    const bool light = taskbar_widget::LightTaskbar(), hovered = hot.x >= 0, vertical = img.h > img.w;
    const Rgb fg = light ? Rgb{ 0, 0, 0 } : Rgb{ 255, 255, 255 };
    const std::uint64_t left = g_timer.Left(GetTickCount64(), g_set), full = g_timer.Full(g_set);
    const bool counting = g_timer.Counting();
    const Rgb pc = PhaseColor(g_timer.phase);
    const float part = DonePart(left, full);
    const std::wstring time = WidgetTime(left), name = WidgetName();

    const float m = (float)L.pad, ph = std::min((float)img.h - 2 * MulDiv(6, dpi, 96), (float)MulDiv(vertical ? 40 : 26, dpi, 96));
    const float x0 = m, x1 = img.w - m, y0 = (img.h - ph) / 2, y1 = y0 + ph, rad = std::min(ph, x1 - x0) / 2;
    if (g_timer.running) {
        img.FillRound(x0, y0, x1, y1, rad, pc, hovered ? 0.34f : 0.26f);  // the time still to go
        if (part > 0) {  // the time done, clipped to the pill
            const float fx = x0 + (x1 - x0) * part;
            img.Shape(pc, g_timer.paused ? 0.5f : 0.85f,
                      [&](float px, float py) { return px < fx && tray_draw::Image::RoundDist(px, py, x0, y0, x1, y1, rad) <= 0; }, false, x0, y0, fx + 1, y1);
        }
    } else {
        img.FillRound(x0, y0, x1, y1, rad, fg, hovered ? 0.14f : 0.08f);
        img.StrokeRound(x0, y0, x1, y1, rad, std::max(1.0f, MulDiv(1, dpi, 96) * 1.2f), pc, 0.8f);
    }
    const Rgb text = g_timer.running && !light ? Rgb{ 255, 255, 255 } : fg;
    const float ta = counting ? 1.0f : 0.8f;
    if (vertical) {
        img.Label(time.c_str(), kFont, FW_SEMIBOLD, std::min(L.timePx, MulDiv(12, dpi, 96)), (int)x0, (int)y0, (int)(x1 - x0), (int)ph, text, DT_CENTER, ta);
        return;
    }
    int x = (int)x0 + MulDiv(10, dpi, 96);
    PlayPause(img, x + L.lead / 2.0f, img.h / 2.0f, L.lead * 1.1f, text, hovered ? 1.0f : 0.8f);
    x += L.lead + L.gap;
    img.Label(time.c_str(), kFont, FW_SEMIBOLD, L.timePx, x, (int)y0, L.timeW + 2, (int)ph, text, DT_LEFT, ta);
    if (g_w.name) img.Label(name.c_str(), kFont, FW_NORMAL, L.namePx, x + L.timeW + MulDiv(6, dpi, 96), (int)y0, L.nameW, (int)ph, text, DT_LEFT, 0.75f);
}

void PaintWidget(tray_draw::Image& img, int dpi, POINT hot) {
    const WidgetLayout L = MakeWidgetLayout(dpi);
    if (g_w.style == kStylePill) PaintPill(img, dpi, hot, L);
    else PaintMinimal(img, dpi, hot, L);
}

// ---- the hover card ----
// Minimal:                               Pill:
//  * Focus                     2 of 4          .--------.
//  24:13                                      /  24:13   \     a ring of the time done,
//  ====================------------           \ Focus 2/4 /     the time inside it
//  Then a 5 min break, at 17:45                '--------'
//  ---------------------------------       Then a 5 min break, at 17:45
//  Today            3 of 8 · 1 h 15 min         * * * o o o o o
//  * * * o o o o o                          Today 3 of 8 · 1 h 15 min

int CardPx(int v, int dpi) { return MulDiv(v, dpi, 96); }

SIZE CardSize(int dpi) {
    if (g_w.style == kStylePill) return { CardPx(248, dpi), CardPx(g_goal ? 192 : 176, dpi) };
    return { CardPx(272, dpi), CardPx(g_goal ? 150 : 132, dpi) };
}

// "Then a 5 min break, at 17:45" / "Paused" / "25 min. Click the timer to start."
std::wstring CardStatus(std::uint64_t left, std::uint64_t full) {
    if (!g_timer.running) return TF(L"{length}. Click the timer to start.", { { L"length", Minutes((int)(full / 60000)) } });
    if (g_timer.paused) return T(L"Paused. Click the timer to go on.");
    const Phase next = NextPhase();
    const std::wstring then = next == Phase::Focus ? std::wstring(T(L"Then focus"))
                            : TF(next == Phase::LongBreak ? L"Then a {length} long break" : L"Then a {length} break",
                                 { { L"length", Minutes((int)(pomodoro::Length(next, g_set) / 60000)) } });
    return then + L", " + TF(L"at {end}", { { L"end", EndsAt(left) } });
}

std::wstring CardToday() {
    g_today.Roll(TodayStamp());
    unsigned h = g_today.minutes / 60, min = g_today.minutes % 60;
    std::wstring total = h ? TF(L"{hours} h {minutes} min", { { L"hours", std::to_wstring(h) }, { L"minutes", std::to_wstring(min) } }) : Minutes((int)min);
    std::wstring done = g_goal ? TF(L"{count} of {goal} sessions", { { L"count", std::to_wstring(g_today.sessions) }, { L"goal", std::to_wstring(g_goal) } })
                               : (g_today.sessions == 1 ? std::wstring(T(L"1 session")) : TF(L"{count} sessions", { { L"count", std::to_wstring(g_today.sessions) } }));
    return done + L" \x00B7 " + total;
}

// One dot per session of the daily goal, filled for those done, from `x` (or centred in [x, x + w) when `centre`).
void GoalDots(tray_draw::Image& img, int dpi, int x, int w, int y, bool centre, Rgb fg) {
    const int n = std::min(g_goal, 12), step = CardPx(14, dpi), r = CardPx(4, dpi);
    int start = centre ? x + (w - (n - 1) * step) / 2 : x + r + 1;
    for (int i = 0; i < n; ++i) {
        float cx = (float)(start + i * step), cy = (float)(y + r + 1);
        if (i < (int)g_today.sessions) img.FillCircle(cx, cy, (float)r, PhaseColor(Phase::Focus));
        else img.Arc(cx, cy, (float)r, std::max(1.0f, (float)CardPx(1, dpi)), 1, fg, 0.3f);
    }
}

void CardPaint(tray_draw::Image& img, int dpi, RECT b) {
    auto P = [dpi](int v) { return CardPx(v, dpi); };
    const bool light = taskbar_widget::LightTaskbar();
    const Rgb fg = light ? Rgb{ 0, 0, 0 } : Rgb{ 255, 255, 255 };
    const std::uint64_t now = GetTickCount64(), left = g_timer.Left(now, g_set), full = g_timer.Full(g_set);
    const Rgb pc = PhaseColor(g_timer.phase);
    const float part = DonePart(left, full), timeAlpha = g_timer.Counting() ? 1.0f : 0.75f;
    const int x = b.left, w = b.right - b.left;
    int y = b.top;
    std::wstring head = PhaseName(g_timer.phase);
    if (!g_timer.running) head = TF(L"Next: {phase}", { { L"phase", head } });
    else if (g_timer.paused) head = TF(L"{phase} (paused)", { { L"phase", head } });
    std::wstring round = g_timer.phase == Phase::Focus && g_set.longEvery > 0
                             ? TF(L"{count} of {total}", { { L"count", std::to_wstring(g_timer.Round(g_set)) }, { L"total", std::to_wstring(g_set.longEvery) } })
                             : L"";

    if (g_w.style == kStylePill) {
        const int d = P(116), cx = x + w / 2, cy = y + d / 2, t = P(8);
        img.Arc((float)cx, (float)cy, d / 2.0f - t / 2.0f, (float)t, 1, fg, 0.12f);
        if (part > 0) img.Arc((float)cx, (float)cy, d / 2.0f - t / 2.0f, (float)t, part, pc, g_timer.paused ? 0.55f : 1.0f);
        else if (!g_timer.running) img.Arc((float)cx, (float)cy, d / 2.0f - t / 2.0f, (float)t, 1, pc, 0.35f);
        img.Label(pomodoro::Clock(left).c_str(), kFont, FW_SEMIBOLD, P(28), x, cy - P(22), w, P(36), fg, DT_CENTER, timeAlpha);
        std::wstring sub = round.empty() ? head : head + L" \x00B7 " + round;
        img.Label(sub.c_str(), kFont, FW_NORMAL, P(11), x + P(30), cy + P(12), w - P(60), P(16), fg, DT_CENTER, 0.65f);
        y += d + P(10);
        img.Label(CardStatus(left, full).c_str(), kFont, FW_NORMAL, P(12), x, y, w, P(18), fg, DT_CENTER, 0.75f);
        y += P(26);
        if (g_goal) { GoalDots(img, dpi, x, w, y, true, fg); y += P(16); }
        img.Label((std::wstring(T(L"Today")) + L"  " + CardToday()).c_str(), kFont, FW_NORMAL, P(12), x, y, w, P(18), fg, DT_CENTER, 0.65f);
        return;
    }

    img.FillCircle(x + P(5), y + P(10), (float)P(4), pc);
    img.Label(head.c_str(), kFont, FW_SEMIBOLD, P(13), x + P(16), y, w - P(16), P(20), fg);
    if (!round.empty()) img.Label(round.c_str(), kFont, FW_NORMAL, P(12), x, y, w, P(20), fg, DT_RIGHT, 0.6f);
    y += P(20);
    img.Label(pomodoro::Clock(left).c_str(), kFont, FW_SEMIBOLD, P(30), x - P(1), y, w, P(40), fg, DT_LEFT, timeAlpha);
    y += P(42);
    img.FillRound((float)x, (float)y, (float)(x + w), (float)(y + P(4)), (float)P(2), fg, 0.14f);
    if (part > 0) img.FillRound((float)x, (float)y, x + std::max((float)P(4), w * part), (float)(y + P(4)), (float)P(2), pc, g_timer.paused ? 0.55f : 1.0f);
    y += P(10);
    img.Label(CardStatus(left, full).c_str(), kFont, FW_NORMAL, P(12), x, y, w, P(18), fg, DT_LEFT, 0.75f);
    y += P(26);
    img.FillRound((float)x, (float)y, (float)(x + w), (float)(y + 1), 0, fg, 0.1f);
    y += P(8);
    img.Label(T(L"Today"), kFont, FW_NORMAL, P(12), x, y, w, P(18), fg, DT_LEFT, 0.6f);
    img.Label(CardToday().c_str(), kFont, FW_SEMIBOLD, P(12), x, y, w, P(18), fg, DT_RIGHT);
    y += P(22);
    if (g_goal) GoalDots(img, dpi, x, w, y, false, fg);
}

void Toggle();
void ShowMenu();
void Refresh();

void WidgetClick(POINT, RECT) { Toggle(); }
void WidgetMenu() { ShowMenu(); }

// The wheel: a minute more or less for the phase under way; while stopped, for the length of the next one.
void WidgetWheel(int notches) {
    std::uint64_t now = GetTickCount64();
    if (g_timer.running) {
        g_timer.Adjust(now, (std::int64_t)notches * 60000);
    } else {
        int& len = g_timer.phase == Phase::Focus ? g_set.focusMin : g_timer.phase == Phase::ShortBreak ? g_set.shortMin : g_set.longMin;
        len += notches;
        g_set = pomodoro::Sanitized(g_set);
        SaveSettings();
    }
    Refresh();
}

void UpdateWidget() {
    const bool want = g_w.show && !(g_w.hideStopped && !g_timer.running);
    if (!want) {
        taskbar_widget::Show(false);
        return;
    }
    if (!taskbar_widget::On()) taskbar_widget::Show(true);
    else taskbar_widget::Refresh();
}

// Wakes when what shows next changes, and only while counting: the icon's number, the widget's seconds, the end.
void Schedule() {
    KillTimer(g_hwnd, TIMER_TICK);
    if (!g_timer.Counting()) return;
    std::uint64_t left = g_timer.Left(GetTickCount64(), g_set);
    std::uint64_t wait = left;
    if (g_iconTime || (g_w.show && !g_w.seconds)) wait = std::min(wait, pomodoro::UntilNextChange(left));
    if (g_w.show && g_w.seconds) wait = std::min<std::uint64_t>(wait, left % 1000 ? left % 1000 : 1000);
    if (left == 0) wait = 50;
    SetTimer(g_hwnd, TIMER_TICK, (UINT)(std::max<std::uint64_t>(wait, 1) + 20), nullptr);
}

void Refresh() {
    UpdateIcon();
    UpdateWidget();
    Schedule();
}

void PlayEndSound() {
    const wchar_t* alias = g_sound == kSoundChime ? L"Notification.Reminder" : g_sound == kSoundAlarm ? L"Notification.Looping.Alarm" : nullptr;
    if (alias) PlaySoundW(alias, nullptr, SND_ALIAS | SND_ASYNC | SND_NODEFAULT);
}

void PhaseEnded(Phase ended) {
    bool goalReached = false;
    if (ended == Phase::Focus) {
        const unsigned minutes = g_timer.EndedMinutes();  // its real length: the wheel may have changed it
        g_today.Add(TodayStamp(), minutes);
        SaveToday();
        g_history.Add(TodayStamp(), minutes);
        SaveHistory();
        goalReached = g_goal > 0 && g_today.sessions == (unsigned)g_goal;
    }
    std::wstring title, text;
    const Phase next = g_timer.phase;
    if (ended == Phase::Focus) {
        title = T(L"Focus session done");
        text = g_timer.running ? TF(L"{phase} started: {length}.", { { L"phase", PhaseName(next) }, { L"length", Minutes((int)(pomodoro::Length(next, g_set) / 60000)) } })
                               : TF(L"Time for a {length} break. Click to start it.", { { L"length", Minutes((int)(pomodoro::Length(next, g_set) / 60000)) } });
    } else {
        title = T(L"Break is over");
        text = g_timer.running ? TF(L"Focus started: {length}.", { { L"length", Minutes(g_set.focusMin) } })
                               : std::wstring(T(L"Click to start the next focus session."));
    }
    if (goalReached)
        text += L"\n" + TF(L"Daily goal reached: {count} focus sessions today.", { { L"count", std::to_wstring(g_goal) } });
    g_tray.Notify(title, text, g_sound == kSoundNotification);
    PlayEndSound();
}

void Tick() {
    Phase ended;
    if (g_timer.Tick(GetTickCount64(), g_set, ended)) {
        UpdateIcon(true);
        PhaseEnded(ended);
    }
    Refresh();
}

void Toggle() {
    g_timer.Toggle(GetTickCount64(), g_set);
    Refresh();
}

// ---- menu ----------------------------------------------------------------------------------------

// The lengths to choose from; one set with the wheel (not in the list) is shown too, checked.
// ---- the settings window -------------------------------------------------------------------------
// Everything that can be set, on one page that applies each change at once (shared/settings_page.h):
//   Timer                                     Daily goal
//   [Classic 25/5] [Short 15/3] [Deep work]   (-) 8 sessions (+)
//   * Focus              (-) 25 min (+)       Sound when a phase ends   [Off][Notification][Chime][Alarm]
//   * Short / Long break, Long break after    Taskbar: show, style, seconds, phase name, hide, tray icon time
//   [=F==|s|=F==|s|=F==|=L=]  One round: ...  Shortcut to start / pause  [Off][Ctrl+Alt+P][Win+Alt+P][Ctrl+Alt+Space]
//   Start breaks / next focus by themselves, Start with Windows
//   Focus, last 7 days: a bar a day (and the daily goal as a line)
// Opened from the menu ("Settings..."), by the hub, and with --settings.

namespace settings {

namespace sp = settings_page;
constexpr int kPad = 20, kCol = 330, kRow = 44, kSmallRow = 40;
enum Id {
    kStepFocus, kStepShort, kStepLong, kStepEvery, kStepGoal,
    kSwAutoBreak, kSwAutoFocus, kSwShow, kSwSeconds, kSwName, kSwHide, kSwIconTime, kSwAutostart,
    kSegSound, kSegStyle, kSegHotkey, kPreset, kDone
};
struct Preset { const wchar_t* name; int focus, shortB, longB, every; };
constexpr Preset kPresets[] = { { L"Classic", 25, 5, 15, 4 }, { L"Short", 15, 3, 10, 4 }, { L"Deep work", 50, 10, 30, 3 } };
constexpr int kSoundOrder[] = { kSoundOff, kSoundNotification, kSoundChime, kSoundAlarm };

int Px(int v) { return sp::Px(v); }

int StepValue(int id) {
    switch (id) {
        case kStepFocus: return g_set.focusMin;
        case kStepShort: return g_set.shortMin;
        case kStepLong: return g_set.longMin;
        case kStepEvery: return g_set.longEvery;
        default: return g_goal;
    }
}
void StepRange(int id, int& lo, int& hi) {
    lo = id == kStepEvery || id == kStepGoal ? 0 : 1;
    hi = id == kStepFocus ? 180 : id == kStepEvery || id == kStepGoal ? 12 : 60;
}
std::wstring StepText(int id) {
    int v = StepValue(id);
    if (id == kStepEvery) return v ? TF(L"{count} sessions", { { L"count", std::to_wstring(v) } }) : std::wstring(T(L"Never"));
    if (id == kStepGoal) return v ? TF(L"{count} sessions", { { L"count", std::to_wstring(v) } }) : std::wstring(T(L"Off"));
    return Minutes(v);
}
// Focus and long breaks step by 5 minutes from 10 up (to the nearest 5), by 1 below; `fine`: always by 1.
void Step(int id, int dir, bool fine) {
    int v = StepValue(id);
    const bool fives = !fine && (id == kStepFocus || id == kStepLong);
    if (fives && (dir > 0 ? v >= 10 : v > 10)) v = dir > 0 ? (v / 5 + 1) * 5 : ((v - 1) / 5) * 5;
    else v += dir;
    switch (id) {
        case kStepFocus: g_set.focusMin = v; break;
        case kStepShort: g_set.shortMin = v; break;
        case kStepLong: g_set.longMin = v; break;
        case kStepEvery: g_set.longEvery = v; break;
        default: g_goal = pomodoro::Clamp(v, 0, 12); break;
    }
    g_set = pomodoro::Sanitized(g_set);
}

bool SwitchOn(int id) {
    switch (id) {
        case kSwAutoBreak: return g_set.autoBreak;
        case kSwAutoFocus: return g_set.autoFocus;
        case kSwShow: return g_w.show;
        case kSwSeconds: return g_w.seconds;
        case kSwName: return g_w.name;
        case kSwHide: return g_w.hideStopped;
        case kSwIconTime: return g_iconTime;
        default: return tray_basics::AutostartEnabled(kRunValue);
    }
}
void Flip(int id) {
    switch (id) {
        case kSwAutoBreak: g_set.autoBreak = !g_set.autoBreak; break;
        case kSwAutoFocus: g_set.autoFocus = !g_set.autoFocus; break;
        case kSwShow: g_w.show = !g_w.show; break;
        case kSwSeconds: g_w.seconds = !g_w.seconds; break;
        case kSwName: g_w.name = !g_w.name; break;
        case kSwHide: g_w.hideStopped = !g_w.hideStopped; break;
        case kSwIconTime: g_iconTime = !g_iconTime; UpdateIcon(true); break;
        default: tray_basics::SetAutostart(kRunValue, !tray_basics::AutostartEnabled(kRunValue)); break;
    }
}

int PresetOn() {
    for (int i = 0; i < (int)ARRAYSIZE(kPresets); ++i)
        if (g_set.focusMin == kPresets[i].focus && g_set.shortMin == kPresets[i].shortB && g_set.longMin == kPresets[i].longB && g_set.longEvery == kPresets[i].every)
            return i;
    return -1;
}

std::wstring HoursMinutes(int m) {
    return m >= 60 ? TF(L"{hours} h {minutes} min", { { L"hours", std::to_wstring(m / 60) }, { L"minutes", std::to_wstring(m % 60) } }) : Minutes(m);
}

// The days of the last week, oldest first, as yyyymmdd, with their short names ("Mon").
void LastWeek(unsigned (&days)[7], std::wstring (&names)[7]) {
    SYSTEMTIME now;
    GetLocalTime(&now);
    FILETIME ft;
    SystemTimeToFileTime(&now, &ft);
    ULARGE_INTEGER t{ { ft.dwLowDateTime, ft.dwHighDateTime } };
    for (int k = 0; k < 7; ++k) {
        ULARGE_INTEGER d = t;
        d.QuadPart -= (ULONGLONG)(6 - k) * 24 * 3600 * 10000000ULL;
        FILETIME f{ d.LowPart, d.HighPart };
        SYSTEMTIME st;
        FileTimeToSystemTime(&f, &st);
        days[k] = st.wYear * 10000u + st.wMonth * 100u + st.wDay;
        wchar_t n[16] = {};
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, L"ddd", n, ARRAYSIZE(n), nullptr);
        names[k] = n;
    }
}

// Focus minutes a day for the last 7 days: bars in the focus colour, today's labelled in full, the daily goal as a line.
void WeekChart(RECT card) {
    unsigned days[7];
    std::wstring names[7];
    LastWeek(days, names);
    unsigned mins[7], top = 60;
    for (int k = 0; k < 7; ++k) mins[k] = g_history.On(days[k]), top = std::max(top, mins[k]);
    const unsigned goal = (unsigned)(g_goal * g_set.focusMin);
    top = std::max(top, goal);
    const int inL = card.left + Px(16), inR = card.right - Px(16), labelH = Px(18), valueH = Px(16);
    const int base = card.bottom - Px(10) - labelH, roof = card.top + Px(12) + valueH, colW = (inR - inL) / 7, barW = std::min(Px(34), colW - Px(12));
    if (sp::Painting() && goal) {  // the goal: a dotted line across
        int y = base - (int)((long long)(base - roof) * goal / top);
        for (int x = inL; x < inR; x += Px(8)) sp::Round({ x, y, std::min(x + Px(4), inR), y + 1 }, 0, sp::g_t.dim, 0.7f);
    }
    for (int k = 0; k < 7; ++k) {
        const int cx = inL + colW * k + colW / 2, h = mins[k] ? std::max(Px(3), (int)((long long)(base - roof) * mins[k] / top)) : 0;
        const bool today = k == 6;
        RECT bar{ cx - barW / 2, base - h, cx + barW / 2, base };
        if (h) sp::Round(bar, Px(4), PhaseColor(Phase::Focus), today ? 1.0f : 0.75f);
        else sp::Round({ bar.left, base - Px(2), bar.right, base }, Px(1), sp::g_t.border);
        if (mins[k]) sp::Label(mins[k] >= 60 ? std::to_wstring(mins[k] / 60) + L":" + (mins[k] % 60 < 10 ? L"0" : L"") + std::to_wstring(mins[k] % 60)
                                              : std::to_wstring(mins[k]),
                               FW_NORMAL, 11, { cx - colW / 2, bar.top - valueH, cx + colW / 2, bar.top }, sp::g_t.dim, DT_CENTER);
        sp::Label(names[k], today ? FW_SEMIBOLD : FW_NORMAL, 12, { cx - colW / 2, base + Px(4), cx + colW / 2, base + Px(4) + labelH },
                  today ? sp::g_t.text : sp::g_t.dim, DT_CENTER);
    }
}

int WeekTotal() {
    unsigned days[7];
    std::wstring names[7];
    LastWeek(days, names);
    int total = 0;
    for (unsigned d : days) total += (int)g_history.On(d);
    return total;
}

// The page: lays out (and paints) every control; its height.
int Build() {
    const int pad = Px(kPad), colW = Px(kCol), left = pad, right = sp::Width() - pad - colW;
    // ---- left: the timer ----
    int y = pad;
    sp::Heading(T(L"Timer"), left, y, colW);
    const int on = PresetOn();
    if (on < 0) sp::Note(T(L"Your own lengths"), { left, y, left + colW, y + Px(22) }, DT_RIGHT);
    y += Px(30);
    {
        int x = left;
        for (int i = 0; i < (int)ARRAYSIZE(kPresets); ++i) {
            std::wstring s = std::wstring(T(kPresets[i].name)) + L"  " + std::to_wstring(kPresets[i].focus) + L"/" + std::to_wstring(kPresets[i].shortB);
            int w = tray_draw::Image::Measure(s.c_str(), sp::kFace, FW_NORMAL, Px(12)) + Px(22);
            sp::Button({ x, y, x + w, y + Px(28) }, kPreset, i, s, false, i == on);
            x += w + Px(6);
        }
    }
    y += Px(40);
    {
        RECT card{ left, y, left + colW, y + 4 * Px(kRow) };
        sp::Card(card);
        const Rgb dots[3] = { PhaseColor(Phase::Focus), PhaseColor(Phase::ShortBreak), PhaseColor(Phase::LongBreak) };
        const wchar_t* labels[4] = { T(L"Focus"), T(L"Short break"), T(L"Long break"), T(L"Long break after") };
        for (int k = 0; k < 4; ++k) {
            int lo, hi, v = StepValue(kStepFocus + k);
            StepRange(kStepFocus + k, lo, hi);
            RECT row{ card.left, card.top + k * Px(kRow), card.right, card.top + (k + 1) * Px(kRow) };
            sp::Stepper(row, kStepFocus + k, labels[k], StepText(kStepFocus + k), v > lo, v < hi, k < 3 ? &dots[k] : nullptr);
            if (k) sp::Divider(card, row.top);
        }
        y = card.bottom + Px(14);
    }
    {  // one round, to scale
        const int n = g_set.longEvery ? g_set.longEvery : 4;
        int total = 0;
        std::vector<std::pair<int, Rgb>> parts;
        for (int i = 0; i < n; ++i) {
            parts.push_back({ g_set.focusMin, PhaseColor(Phase::Focus) });
            bool lng = g_set.longEvery && i == n - 1;
            parts.push_back({ lng ? g_set.longMin : g_set.shortMin, PhaseColor(lng ? Phase::LongBreak : Phase::ShortBreak) });
        }
        for (auto& pr : parts) total += pr.first;
        const int gap = Px(2), avail = colW - gap * ((int)parts.size() - 1), h = Px(10);
        float x = (float)left;
        for (auto& pr : parts) {
            float w = std::max((float)Px(3), avail * (float)pr.first / (float)total);
            if (sp::g_img) sp::g_img->FillRound(x, (float)y, x + w, (float)(y + h), (float)Px(3), pr.second);
            x += w + gap;
        }
        y += h + Px(6);
        sp::Note(g_set.longEvery ? TF(L"One round: {time}", { { L"time", HoursMinutes(total) } })
                                 : TF(L"Focus and a break: {time}, no long breaks", { { L"time", HoursMinutes(g_set.focusMin + g_set.shortMin) } }),
                 { left, y, left + colW, y + Px(18) });
        y += Px(28);
    }
    {
        const int r = Px(kSmallRow);
        RECT card{ left, y, left + colW, y + 3 * r };
        sp::Card(card);
        sp::Switch({ card.left, card.top, card.right, card.top + r }, kSwAutoBreak, T(L"Start breaks by themselves"), SwitchOn(kSwAutoBreak));
        sp::Divider(card, card.top + r);
        sp::Switch({ card.left, card.top + r, card.right, card.top + 2 * r }, kSwAutoFocus, T(L"Start the next focus by itself"), SwitchOn(kSwAutoFocus));
        sp::Divider(card, card.top + 2 * r);
        sp::Switch({ card.left, card.top + 2 * r, card.right, card.bottom }, kSwAutostart, T(L"Start with Windows"), SwitchOn(kSwAutostart));
        y = card.bottom;
    }
    const int leftBottom = y;

    // ---- right: goal, sound, taskbar, shortcut ----
    y = pad;
    sp::Heading(T(L"Daily goal"), right, y, colW);
    y += Px(30);
    {
        RECT card{ right, y, right + colW, y + Px(kRow) };
        sp::Card(card);
        int lo, hi, v = StepValue(kStepGoal);
        StepRange(kStepGoal, lo, hi);
        sp::Stepper(card, kStepGoal, T(L"Focus sessions a day"), StepText(kStepGoal), v > lo, v < hi);
        y = card.bottom + Px(18);
    }
    sp::Heading(T(L"Sound when a phase ends"), right, y, colW);
    y += Px(30);
    {
        int cur = 0;
        for (int k = 0; k < 4; ++k)
            if (kSoundOrder[k] == g_sound) cur = k;
        sp::Segments({ right, y, right + colW, y + Px(32) }, kSegSound, { T(L"Off"), T(L"Notification"), T(L"Chime"), T(L"Alarm") }, cur);
        y += Px(32) + Px(18);
    }
    sp::Heading(T(L"Taskbar"), right, y, colW);
    y += Px(30);
    {
        const int r = Px(kSmallRow);
        RECT card{ right, y, right + colW, y + 6 * r };
        sp::Card(card);
        int ry = card.top;
        sp::Switch({ card.left, ry, card.right, ry + r }, kSwShow, T(L"Show the timer on the taskbar"), g_w.show);
        ry += r;
        sp::Divider(card, ry);
        sp::SegmentRow({ card.left, ry, card.right, ry + r }, T(L"Style"), Px(180), kSegStyle, { T(L"Minimal"), T(L"Pill") }, g_w.style, g_w.show);
        ry += r;
        const int ids[4] = { kSwSeconds, kSwName, kSwHide, kSwIconTime };
        const wchar_t* labels[4] = { T(L"Show seconds"), T(L"Show the phase name"), T(L"Hide it while stopped"), T(L"Time on the tray icon") };
        for (int k = 0; k < 4; ++k, ry += r) {
            sp::Divider(card, ry);
            sp::Switch({ card.left, ry, card.right, ry + r }, ids[k], labels[k], SwitchOn(ids[k]), ids[k] == kSwIconTime || g_w.show);
        }
        y = card.bottom + Px(18);
    }
    sp::Heading(T(L"Shortcut to start / pause"), right, y, colW);
    y += Px(30);
    {
        std::vector<std::wstring> names;
        for (const Hotkey& k : kHotkeys) names.push_back(k.key ? k.name : T(L"Off"));
        sp::Segments({ right, y, right + colW, y + Px(32) }, kSegHotkey, names, std::max(0, g_hotkey));
        y += Px(32) + Px(4);
        if (g_hotkey > 0 && !g_hotkeyOk) {
            sp::Label(T(L"Used by another app: pick another one."), FW_NORMAL, 12, { right, y, right + colW, y + Px(18) }, { 232, 64, 64 });
            y += Px(18);
        }
    }
    int bottom = std::max(leftBottom, y) + Px(18);

    // ---- the last week ----
    {
        const int full = sp::Width() - 2 * pad;
        sp::Heading(T(L"Focus, last 7 days"), left, bottom, full);
        int total = WeekTotal();
        sp::Note(total ? TF(L"{time} this week", { { L"time", HoursMinutes(total) } }) : std::wstring(T(L"No focus sessions yet this week")),
                 { left, bottom, left + full, bottom + Px(22) }, DT_RIGHT);
        bottom += Px(30);
        RECT card{ left, bottom, left + full, bottom + Px(130) };
        sp::Card(card);
        WeekChart(card);
        bottom = card.bottom + Px(16);
    }

    // ---- footer ----
    RECT done{ sp::Width() - pad - Px(110), bottom, sp::Width() - pad, bottom + Px(32) };
    sp::Button(done, kDone, 0, T(L"Done"), true);
    sp::Note(T(L"Changes apply right away."), { left, bottom, done.left - Px(12), bottom + Px(32) });
    return done.bottom + pad;
}

void Act(const sp::Ctl& c, bool fine) {
    switch (c.kind) {
        case sp::kMinus: Step(c.id, -1, fine); break;
        case sp::kPlus: Step(c.id, +1, fine); break;
        case sp::kSwitch: Flip(c.id); break;
        case sp::kSegment:
            if (c.id == kSegSound) {
                g_sound = kSoundOrder[c.sub];
                SaveSettings();
                PlayEndSound();  // a sample
                return;
            }
            if (c.id == kSegStyle) g_w.style = c.sub;
            if (c.id == kSegHotkey) { g_hotkey = c.sub; SaveSettings(); RegisterToggleHotkey(); return; }
            break;
        case sp::kButton:
            if (c.id == kDone) { sp::Close(); return; }
            if (c.id == kPreset) {
                const Preset& pr = kPresets[c.sub];
                g_set.focusMin = pr.focus, g_set.shortMin = pr.shortB, g_set.longMin = pr.longB, g_set.longEvery = pr.every;
            }
            break;
        default: return;
    }
    SaveSettings();
    Refresh();
}

void Open() {
    sp::Page page;
    page.cls = L"KrispyPomodoroSettings";
    page.title = T(L"Pomodoro settings");
    page.width = 720;
    page.inst = g_inst;
    page.icon = LoadIconW(g_inst, MAKEINTRESOURCEW(1));
    page.rtl = i18n::Rtl();
    page.build = Build;
    page.act = Act;
    sp::Open(page);
}

// After a change made elsewhere (the menu, the wheel on the widget, a session done): show it.
void Changed() { sp::Changed(); }

}  // namespace settings

UINT Check(bool on) { return MF_STRING | (on ? MF_CHECKED : 0); }

void ShowMenu() {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | MF_DISABLED, 0, StateLine().c_str());
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    const wchar_t* toggle = !g_timer.running ? (g_timer.phase == Phase::Focus ? T(L"Start focus") : T(L"Start break"))
                            : g_timer.paused ? T(L"Resume") : T(L"Pause");
    std::wstring toggleLabel = toggle;
    if (g_hotkey > 0 && g_hotkeyOk) toggleLabel += std::wstring(L"\t") + kHotkeys[g_hotkey].name;
    AppendMenuW(m, MF_STRING, ID_TOGGLE, toggleLabel.c_str());
    SetMenuDefaultItem(m, ID_TOGGLE, FALSE);
    AppendMenuW(m, MF_STRING, ID_SKIP, g_timer.phase == Phase::Focus ? T(L"Skip to the break") : T(L"Skip to focus"));
    bool fresh = !g_timer.running && g_timer.phase == Phase::Focus && g_timer.done == 0;
    AppendMenuW(m, MF_STRING | (fresh ? MF_GRAYED : 0), ID_STOP, T(L"Stop and reset"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);

    AppendMenuW(m, MF_STRING, ID_SETTINGS, T(L"Settings..."));
    HMENU widget = CreatePopupMenu();
    AppendMenuW(widget, Check(g_w.show), ID_W_SHOW, T(L"Show the timer on the taskbar"));
    AppendMenuW(widget, MF_SEPARATOR, 0, nullptr);
    taskbar_widget::AddMenu(widget, ID_WIDGET_FIRST);
    AppendMenuW(m, MF_POPUP, (UINT_PTR)widget, T(L"Taskbar timer position"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);

    AppendMenuW(m, MF_STRING | MF_DISABLED, 0, TodayLine().c_str());
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_EXIT, T(L"Exit"));

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    UINT flags = TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | (i18n::Rtl() ? TPM_LAYOUTRTL | TPM_RIGHTALIGN : 0);
    UINT cmd = TrackPopupMenu(m, flags, pt.x, pt.y, 0, g_hwnd, nullptr);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);

    std::uint64_t now = GetTickCount64();
    if (taskbar_widget::Command(cmd)) { memory_trim::Soon(); return; }
    switch (cmd) {
        case ID_TOGGLE: g_timer.Toggle(now, g_set); break;
        case ID_SKIP: g_timer.Advance(now, g_set); break;  // a skipped focus session is not counted for today
        case ID_STOP: g_timer.Reset(); break;
        case ID_W_SHOW: g_w.show = !g_w.show; SaveSettings(); break;
        case ID_SETTINGS: settings::Open(); return;
        case ID_EXIT: DestroyWindow(g_hwnd); return;
    }
    Refresh();
    settings::Changed();
    memory_trim::Soon();
}

// ---- main window ---------------------------------------------------------------------------------

LRESULT CALLBACK MainProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g_taskbarCreatedMsg && msg != 0) {  // Explorer restarted
        g_tray.added = false;
        UpdateIcon(true);
        return 0;
    }
    if (msg == krispy::SyncMessage()) {
        switch (static_cast<krispy::Event>(wp)) {
            case krispy::Event::Quit: DestroyWindow(h); break;
            case krispy::Event::OpenSettings: settings::Open(); break;
            case krispy::Event::SettingsChanged:
                if (static_cast<krispy::AppId>(lp) == krispy::AppId::Hub) { LoadSettings(); RegisterToggleHotkey(); taskbar_widget::ReloadSettings(); Refresh(); }
                break;
            default: break;
        }
        return 0;
    }
    switch (msg) {
        case WM_TRAY:
            switch (LOWORD(lp)) {
                case NIN_SELECT:
                case NIN_KEYSELECT: Toggle(); return 0;
                case NIN_BALLOONUSERCLICK:
                    if (!g_timer.running) Toggle();
                    return 0;
                case WM_CONTEXTMENU: ShowMenu(); return 0;
            }
            return 0;
        case WM_TOGGLE: if (wp == 1) settings::Open(); else Toggle(); return 0;
        case WM_HOTKEY:
            if (wp == HOTKEY_ID) { Toggle(); settings::Changed(); }
            return 0;
        case WM_TIMER:
            if (wp == TIMER_TICK) Tick();
            if (wp == TIMER_PROMOTE && (tray_basics::PromoteIcon(ICON_ID) || ++g_promoteTries >= 20)) {
                KillTimer(h, TIMER_PROMOTE);
                SaveDword(L"PomodoroIconPromoted", 1);
            }
            return 0;
        case WM_POWERBROADCAST:
            if (wp == PBT_APMRESUMEAUTOMATIC) Tick();  // a phase may have ended while the PC slept
            return TRUE;
        case WM_SETTINGCHANGE:
            if (lp && !lstrcmpW((LPCWSTR)lp, L"ImmersiveColorSet")) {
                bool light = tray_basics::LightTaskbar();
                if (light != g_light) {
                    g_light = light;
                    tray_basics::ApplyMenuTheme(light);
                    UpdateIcon(true);
                }
                taskbar_widget::Refresh();  // text colour of a light or dark taskbar
            }
            return 0;
        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED: UpdateIcon(true); taskbar_widget::Refresh(); return 0;
        case WM_ENDSESSION:
            if (wp) DestroyWindow(h);
            return 0;
        case WM_CLOSE: DestroyWindow(h); return 0;
        case WM_DESTROY:
            KillTimer(h, TIMER_TICK);
            taskbar_widget::Show(false);
            g_tray.Delete();
            if (g_icon) { DestroyIcon(g_icon); g_icon = nullptr; }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    if (cmdLine && wcsstr(cmdLine, L"--quit")) return tray_basics::QuitRunning(kSelf);

    // One instance: a second start starts or pauses the running one (with --settings: opens its settings).
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\KrispyTools.Pomodoro");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS || krispy::Running(kSelf)) {
        const bool openSettings = cmdLine && wcsstr(cmdLine, L"--settings");
        if (HWND w = krispy::FindApp(kSelf)) {
            if (openSettings) AllowSetForegroundWindow(ASFW_ANY);
            PostMessageW(w, WM_TOGGLE, openSettings ? 1 : 0, 0);
        }
        if (mutex) CloseHandle(mutex);
        return 0;
    }
    g_inst = inst;
    i18n::Init();
    g_light = tray_basics::LightTaskbar();
    tray_basics::ApplyMenuTheme(g_light);
    g_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");
    ChangeWindowMessageFilter(g_taskbarCreatedMsg, MSGFLT_ADD);
    ChangeWindowMessageFilter(krispy::SyncMessage(), MSGFLT_ADD);
    ChangeWindowMessageFilter(WM_TOGGLE, MSGFLT_ADD);

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = MainProc;
    wc.hInstance = inst;
    wc.lpszClassName = krispy::MainClass(kSelf);
    if (!RegisterClassExW(&wc)) return 1;
    // A hidden top-level window (not HWND_MESSAGE): FindWindowW, TaskbarCreated and the sync messages must reach it.
    g_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, kAppName, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    if (!g_hwnd) return 1;
    g_tray.wnd = g_hwnd;
    g_tray.id = ICON_ID;
    g_tray.callback = WM_TRAY;

    tray_basics::RegisterInstall(kSelf);
    LoadSettings();
    taskbar_widget::Callbacks cb;
    cb.size = WidgetSize;
    cb.paint = PaintWidget;
    cb.click = WidgetClick;
    cb.menu = WidgetMenu;
    cb.wheel = WidgetWheel;
    cb.cardSize = CardSize;
    cb.cardPaint = CardPaint;
    taskbar_widget::Init(inst, L"KrispyPomodoroWidget", L"PomodoroWidget", cb);
    UpdateIcon(true);
    UpdateWidget();
    RegisterToggleHotkey();
    if (!LoadDword(L"PomodoroIconPromoted", 0)) SetTimer(g_hwnd, TIMER_PROMOTE, 500, nullptr);
    krispy::PostAll(krispy::Event::Started, kSelf);
    memory_trim::Soon(3000);
    if (cmdLine && wcsstr(cmdLine, L"--settings")) settings::Open();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    krispy::PostAll(krispy::Event::Exiting, kSelf);
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    return 0;
}
