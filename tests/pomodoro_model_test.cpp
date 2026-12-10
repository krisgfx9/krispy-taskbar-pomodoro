// Pomodoro's timer (apps/pomodoro/src/pomodoro_model.h).
#include <cassert>
#include <cstdio>

#include "../apps/pomodoro/src/pomodoro_model.h"

using namespace pomodoro;

int main() {
    Settings s;  // 25 / 5 / 15, long break every 4, breaks start by themselves
    Timer t;
    const std::uint64_t min = 60000;

    // Not started: the full focus length, nothing counts.
    assert(!t.running && t.Left(0, s) == 25 * min);
    Phase ended;
    assert(!t.Tick(100 * min, s, ended));

    // Start, pause, resume: the pause does not count.
    t.Toggle(1000, s);
    assert(t.Counting() && t.Left(1000 + 5 * min, s) == 20 * min);
    t.Toggle(1000 + 5 * min, s);
    assert(t.paused && t.Left(1000 + 50 * min, s) == 20 * min);
    t.Toggle(1000 + 50 * min, s);
    assert(t.Counting() && t.Left(1000 + 60 * min, s) == 10 * min);
    assert(!t.Tick(1000 + 60 * min, s, ended));

    // It runs out: the short break starts by itself.
    std::uint64_t end = 1000 + 70 * min;
    assert(t.Tick(end, s, ended) && ended == Phase::Focus);
    assert(t.phase == Phase::ShortBreak && t.Counting() && t.done == 1 && t.Left(end, s) == 5 * min);

    // The break ends: focus waits for a click (autoFocus off).
    assert(t.Tick(end + 5 * min, s, ended) && ended == Phase::ShortBreak);
    assert(t.phase == Phase::Focus && !t.running && t.Round(s) == 2);

    // After the 4th focus session: the long break; after it the count starts over.
    t.Reset();
    for (int i = 0; i < 3; ++i) {
        t.Advance(0, s);  // focus -> short break
        assert(t.phase == Phase::ShortBreak);
        t.Advance(0, s);  // short break -> focus
    }
    assert(t.Round(s) == 4);
    t.Advance(0, s);
    assert(t.phase == Phase::LongBreak && t.done == 4);
    t.Advance(0, s);
    assert(t.phase == Phase::Focus && t.done == 0 && t.Round(s) == 1);

    // No long breaks; nothing starts by itself.
    Settings off = s;
    off.longEvery = 0;
    off.autoBreak = false;
    t.Reset();
    for (int i = 0; i < 6; ++i) {
        t.Advance(0, off);
        assert(t.phase == Phase::ShortBreak && !t.running);
        t.Advance(0, off);
    }
    assert(t.Round(off) == 0);

    // autoFocus: the next focus starts when the break ends.
    Settings flow = s;
    flow.autoFocus = true;
    t.Reset();
    t.Advance(0, flow);
    t.Advance(10, flow);
    assert(t.phase == Phase::Focus && t.Counting() && t.Left(10, flow) == 25 * min);

    // Sanitized keeps registry values in range.
    Settings bad;
    bad.focusMin = 0;
    bad.shortMin = 1000;
    bad.longEvery = -3;
    bad = Sanitized(bad);
    assert(bad.focusMin == 1 && bad.shortMin == 60 && bad.longEvery == 0);

    // The icon's number: minutes rounded up, then seconds.
    bool secs;
    assert(IconNumber(25 * min, secs) == 25 && !secs);
    assert(IconNumber(24 * min + 1, secs) == 25 && !secs);
    assert(IconNumber(24 * min, secs) == 24 && !secs);
    assert(IconNumber(60000, secs) == 1 && !secs);
    assert(IconNumber(59001, secs) == 1 && !secs);  // rounds up to 60 s: still "1" minute
    assert(IconNumber(59000, secs) == 59 && secs);
    assert(IconNumber(0, secs) == 0 && secs);

    // Wake-ups: at the next whole minute while minutes show, then each second.
    assert(UntilNextChange(25 * min) == 1 * min);
    assert(UntilNextChange(24 * min + 500) == 500);
    assert(UntilNextChange(90 * 1000) == 30 * 1000);
    assert(UntilNextChange(30500) == 500);
    assert(UntilNextChange(30000) == 1000);

    assert(Clock(25 * min) == L"25:00");
    assert(Clock(65 * 1000) == L"1:05");
    assert(Clock(400) == L"0:01");

    // The wheel: a minute more or less, never under a second.
    {
        Settings st;
        Timer t;
        t.Adjust(0, 60000);
        assert(!t.running && t.Left(0, st) == 25 * min);  // not started: nothing to adjust
        t.Start(0, st);
        t.Adjust(1000, 60000);
        assert(t.Left(1000, st) == 26 * min - 1000);
        t.Adjust(1000, -30 * min);
        assert(t.Left(1000, st) == 1000);
        t.Pause(1000, st);
        t.Adjust(5000, 2 * min);
        assert(t.paused && t.Left(9000, st) == 2 * min + 1000);
    }

    // Today's count starts over on a new day.
    Today today;
    today.Add(20261209, 25);
    today.Add(20261209, 25);
    assert(today.sessions == 2 && today.minutes == 50);
    today.Add(20261210, 30);
    assert(today.sessions == 1 && today.minutes == 30);

    {  // the last weeks' focus minutes
        History h;
        h.Add(20261208, 25);
        h.Add(20261209, 25);
        h.Add(20261209, 50);
        assert(h.days.size() == 2 && h.On(20261209) == 75 && h.On(20261208) == 25 && h.On(20261207) == 0);
        assert(h.Save() == L"20261209=75,20261208=25");
        History back = History::Load(h.Save());
        assert(back.days.size() == 2 && back.On(20261209) == 75);
        assert(History::Load(L"garbage,=5,20261201=x").days.size() == 1);
        for (unsigned d = 1; d <= 40; ++d) h.Add(20270100 + d, 10);
        assert(h.days.size() == History::kKeep);
    }

    {  // the wheel or a settings change mid-phase: credit and progress follow the phase's real length
        Settings s2;
        s2.autoBreak = false;
        Timer w;
        assert(w.Full(s2) == 25 * min);  // stopped: the setting
        w.Start(0, s2);
        w.Adjust(10 * min, 5 * min);  // 15 left + 5 = 20 left: the phase is now 30 minutes
        assert(w.Full(s2) == 30 * min && w.Left(10 * min, s2) == 20 * min);
        s2.focusMin = 50;  // changed in Settings while it runs: this phase keeps its length
        assert(w.Full(s2) == 30 * min);
        w.Pause(12 * min, s2);
        w.Adjust(12 * min, -3 * min);  // paused: 18 - 3 = 15 left, 27 in all
        assert(w.Full(s2) == 27 * min && w.Left(99 * min, s2) == 15 * min);
        w.Resume(20 * min);
        assert(w.Tick(35 * min, s2, ended) && ended == Phase::Focus && w.EndedMinutes() == 27);
        assert(!w.running && w.Full(s2) == 5 * min);  // the break waits, at its own length
        // shortened to almost nothing: whole length never less than what is left
        Timer z;
        z.Start(0, s2);
        z.Adjust(0, -200 * min);
        assert(z.Left(0, s2) == 1000 && z.Full(s2) >= 1000);
        // a skipped phase records its length too (the app credits only finished focus)
        Timer k;
        k.Start(0, s2);
        k.Advance(1 * min, s2);
        assert(k.EndedMinutes() == 50);
    }

    std::puts("pomodoro_model_test: all passed");
    return 0;
}
