#pragma once
// Pomodoro's timer, without Windows calls (tests/pomodoro_model_test.cpp): focus, short break, focus, ... with a long
// break after every few focus sessions. Times are milliseconds of a monotonic clock (GetTickCount64 in the app).
#include <cstdint>
#include <string>
#include <vector>

namespace pomodoro {

enum class Phase : int { Focus = 0, ShortBreak = 1, LongBreak = 2 };

struct Settings {
    int focusMin = 25, shortMin = 5, longMin = 15;
    int longEvery = 4;       // a long break after this many focus sessions; 0: never
    bool autoBreak = true;   // a break starts by itself when a focus session ends
    bool autoFocus = false;  // the next focus session starts by itself when a break ends
};

inline int Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// Values read from the registry may be anything: keep them to what the menu offers.
inline Settings Sanitized(Settings s) {
    s.focusMin = Clamp(s.focusMin, 1, 180);
    s.shortMin = Clamp(s.shortMin, 1, 60);
    s.longMin = Clamp(s.longMin, 1, 60);
    s.longEvery = Clamp(s.longEvery, 0, 12);
    return s;
}

inline std::uint64_t Length(Phase p, const Settings& s) {
    int min = p == Phase::Focus ? s.focusMin : p == Phase::ShortBreak ? s.shortMin : s.longMin;
    return (std::uint64_t)min * 60000;
}

struct Timer {
    Phase phase = Phase::Focus;  // the phase under way, or the one a start begins
    bool running = false;        // counting down or paused
    bool paused = false;
    std::uint64_t endMs = 0;     // running and not paused: when it ends
    std::uint64_t leftMs = 0;    // paused: what was left
    std::uint64_t fullMs = 0;    // running: the phase's whole length, wheel changes included (for credit and progress)
    int done = 0;                // focus sessions finished since the last long break
    std::uint64_t endedMs = 0;   // the whole length of the phase Advance last ended (what a finished focus counts)

    std::uint64_t Left(std::uint64_t now, const Settings& s) const {
        if (!running) return Length(phase, s);
        if (paused) return leftMs;
        return endMs > now ? endMs - now : 0;
    }
    bool Counting() const { return running && !paused; }
    // The phase's whole length: as it started (and was changed with the wheel) while running, else the setting.
    std::uint64_t Full(const Settings& s) const { return running && fullMs ? fullMs : Length(phase, s); }

    void Start(std::uint64_t now, const Settings& s) {
        running = true;
        paused = false;
        fullMs = Length(phase, s);
        endMs = now + fullMs;
    }
    void Pause(std::uint64_t now, const Settings& s) {
        if (!Counting()) return;
        leftMs = Left(now, s);
        paused = true;
    }
    void Resume(std::uint64_t now) {
        if (!running || !paused) return;
        endMs = now + leftMs;
        paused = false;
    }
    // The tray icon's click: start, pause or resume.
    void Toggle(std::uint64_t now, const Settings& s) {
        if (!running) Start(now, s);
        else if (paused) Resume(now);
        else Pause(now, s);
    }
    // Back to a fresh focus session, not started.
    void Reset() { *this = Timer(); }

    // Ends the phase (it ran out, or Skip) and moves to the next, which starts by itself when the settings say so.
    // Returns the phase that ended.
    Phase Advance(std::uint64_t now, const Settings& s) {
        Phase ended = phase;
        endedMs = Full(s);
        if (phase == Phase::Focus) {
            ++done;
            phase = s.longEvery > 0 && done % s.longEvery == 0 ? Phase::LongBreak : Phase::ShortBreak;
        } else {
            if (phase == Phase::LongBreak) done = 0;
            phase = Phase::Focus;
        }
        running = paused = false;
        if (phase == Phase::Focus ? s.autoFocus : s.autoBreak) Start(now, s);
        return ended;
    }

    // On each timer tick: true when the phase has just run out (and Advance moved on); `ended` says which.
    bool Tick(std::uint64_t now, const Settings& s, Phase& ended) {
        if (!Counting() || now < endMs) return false;
        ended = Advance(now, s);
        return true;
    }

    // The mouse wheel on the widget: more or less time for the phase under way (running or paused), at least one
    // second and at most three hours left.
    void Adjust(std::uint64_t now, std::int64_t deltaMs) {
        if (!running) return;
        std::int64_t left = paused ? (std::int64_t)leftMs : (std::int64_t)endMs - (std::int64_t)now;
        left += deltaMs;
        if (left < 1000) left = 1000;
        if (left > 180LL * 60000) left = 180LL * 60000;
        std::int64_t was = paused ? (std::int64_t)leftMs : (std::int64_t)endMs - (std::int64_t)now;
        std::int64_t full = (std::int64_t)fullMs + (left - was);  // the phase grows or shrinks by what was added
        fullMs = (std::uint64_t)(full < left ? left : full);
        if (paused) leftMs = (std::uint64_t)left;
        else endMs = now + (std::uint64_t)left;
    }

    // Whole minutes of the phase that just ended, rounded (what Today and the chart are credited).
    unsigned EndedMinutes() const { return (unsigned)((endedMs + 30000) / 60000); }

    // Focus sessions until the long break, counting this one ("2 of 4"); 0 when long breaks are off.
    int Round(const Settings& s) const { return s.longEvery > 0 ? done % s.longEvery + 1 : 0; }
};

// The number on the tray icon: whole minutes left, rounded up, while a minute or more remains; then the seconds.
inline int IconNumber(std::uint64_t leftMs, bool& seconds) {
    std::uint64_t secs = (leftMs + 999) / 1000;
    seconds = secs < 60;
    return (int)(seconds ? secs : (secs + 59) / 60);
}

// How long until the icon's number changes (so the app wakes once a minute, then once a second).
inline std::uint64_t UntilNextChange(std::uint64_t leftMs) {
    if (leftMs == 0) return 1000;
    std::uint64_t secs = (leftMs + 999) / 1000;
    if (secs <= 60) {
        std::uint64_t r = leftMs % 1000;
        return r ? r : 1000;
    }
    // minutes shown = ceil(secs / 60): it drops once leftMs reaches the next lower whole minute
    std::uint64_t mins = (secs + 59) / 60;
    std::uint64_t target = (mins - 1) * 60000;
    std::uint64_t wait = leftMs > target ? leftMs - target : 1000;
    return wait ? wait : 1000;
}

// "12:05"
inline std::wstring Clock(std::uint64_t leftMs) {
    std::uint64_t secs = (leftMs + 999) / 1000;
    unsigned m = (unsigned)(secs / 60), sec = (unsigned)(secs % 60);
    std::wstring out = std::to_wstring(m) + L":";
    if (sec < 10) out += L"0";
    return out + std::to_wstring(sec);
}

// Today's statistics: kept per calendar day (yyyymmdd); a new day starts from zero.
struct Today {
    unsigned day = 0, sessions = 0, minutes = 0;
    void Roll(unsigned today) {
        if (day != today) day = today, sessions = 0, minutes = 0;
    }
    void Add(unsigned today, unsigned focusMinutes) {
        Roll(today);
        ++sessions;
        minutes += focusMinutes;
    }
};

// Focus minutes per day for the last weeks, for the settings window's chart. Saved as "20261209=75,20261208=50".
struct History {
    struct Day { unsigned day = 0, minutes = 0; };
    std::vector<Day> days;  // newest first, at most kKeep
    static constexpr size_t kKeep = 28;

    void Add(unsigned day, unsigned minutes) {
        if (!days.empty() && days.front().day == day) days.front().minutes += minutes;
        else days.insert(days.begin(), Day{ day, minutes });
        if (days.size() > kKeep) days.resize(kKeep);
    }
    unsigned On(unsigned day) const {
        for (const Day& d : days)
            if (d.day == day) return d.minutes;
        return 0;
    }
    std::wstring Save() const {
        std::wstring out;
        for (const Day& d : days) {
            if (!out.empty()) out += L',';
            out += std::to_wstring(d.day) + L'=' + std::to_wstring(d.minutes);
        }
        return out;
    }
    static History Load(const std::wstring& s) {
        History h;
        size_t i = 0;
        while (i < s.size() && h.days.size() < kKeep) {
            unsigned day = 0, minutes = 0;
            bool any = false;
            while (i < s.size() && s[i] >= L'0' && s[i] <= L'9') day = day * 10 + (s[i++] - L'0'), any = true;
            if (i < s.size() && s[i] == L'=') ++i;
            while (i < s.size() && s[i] >= L'0' && s[i] <= L'9') minutes = minutes * 10 + (s[i++] - L'0');
            while (i < s.size() && s[i] != L',') ++i;
            if (i < s.size()) ++i;
            if (any && day >= 19700101 && day <= 99991231 && minutes < 24 * 60) h.days.push_back({ day, minutes });
        }
        return h;
    }
};

}  // namespace pomodoro
