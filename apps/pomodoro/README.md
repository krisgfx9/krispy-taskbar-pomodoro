# Pomodoro

[![Support me on Ko-fi](https://img.shields.io/badge/Ko--fi-Support%20me-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/krisgfx)
[![Donate with PayPal](https://img.shields.io/badge/PayPal-Donate-00457C?logo=paypal&logoColor=white)](https://www.paypal.com/paypalme/krisgfx)
[![GitHub Sponsors](https://img.shields.io/badge/GitHub-Sponsor-EA4AAA?logo=githubsponsors&logoColor=white)](https://github.com/sponsors/krisgfx9)
[![Join our Discord](https://img.shields.io/badge/Discord-Join%20us-5865F2?logo=discord&logoColor=white)](https://discord.gg/ZgDDUPP8ye)
[![Star on GitHub](https://img.shields.io/github/stars/krisgfx9/krispy-taskbar-pomodoro?style=flat&logo=github&label=Star)](https://github.com/krisgfx9/krispy-taskbar-pomodoro)
[![Share on Reddit](https://img.shields.io/badge/Reddit-Share-FF4500?logo=reddit&logoColor=white)](https://www.reddit.com/submit?url=https%3A%2F%2Fgithub.com%2Fkrisgfx9%2Fkrispy-taskbar-pomodoro&title=Pomodoro%3A%20a%20tiny%20focus%20timer%20in%20the%20Windows%20tray%20and%20on%20the%20taskbar)
[![Report a bug](https://img.shields.io/badge/Report-a%20bug-2EA44F?logo=github&logoColor=white)](https://github.com/krisgfx9/krispy-taskbar-pomodoro/issues/new)
[![Help translate](https://img.shields.io/badge/Help-translate-6F42C1?logo=googletranslate&logoColor=white)](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor/pull/129)

`Pomodoro.exe`, part of [Krispy Tools](../../docs/krispy-tools.md): a focus timer in the tray and on the taskbar.
About 340 KB. It wakes only while a timer counts: once a second while the taskbar timer shows seconds, else once
a minute (once a second in the last minute).

<!-- Screenshot: save it as docs/pomodoro.png and uncomment:
![Pomodoro](../../docs/pomodoro.png)
-->

## Download

- **[Latest release](https://github.com/krisgfx9/krispy-taskbar-pomodoro/releases/latest)**: `Pomodoro-<version>-portable.zip`.
  Unzip it anywhere and run `Pomodoro.exe`; no installer, no administrator rights. The release's `SHA256SUMS.txt`
  lists the zip's SHA-256.
- Or install it with the [Krispy Tools](https://github.com/krisgfx9/krispy-tools) hub, next to the other apps.

- **Tray icon**: a tomato while nothing runs. While a phase counts down, the minutes left (then the seconds in the
  last minute) on a tile: red for focus, green for a short break, blue for a long break. Outlined while paused.
  The tooltip says the phase, the time left and when it ends.
  - **Click** (or select it and press Enter or Space): start, pause, resume.
  - **Right click**: the menu below.
- **Taskbar timer** (on by default): a small widget on the taskbar, left of the tray icons, with the time left as
  minutes and seconds (`24:13`). Two styles, under *Taskbar timer*:
  - **Minimal** (default): a dot in the phase's colour, the time, and a thin line under them that fills as the
    phase goes on. Stopped, the dot is a ring in the colour of the phase a click starts; over the widget (and while
    paused) it becomes a play or pause sign.
  - **Pill**: a rounded pill in the phase's colour that fills from the left as the phase goes on, with a play or
    pause sign and the time inside. Stopped, it is a quiet outline in the colour of the phase a click starts.

  Click it to start, pause or resume; right-click for the menu. **Scroll** over it for a minute more or less: on the
  running phase, or on the length of the next one while stopped (any length from 1 to 180 minutes). In the last
  minute (Minimal) the time turns the phase's colour. It sits next to other Krispy strips (Now Playing, BatteryHub)
  without covering them and comes back after an Explorer restart.
  - **Hover card**, matching the style. Minimal: the phase and round (*2 of 4*), the time in large type, a bar of
    the time done, what comes next and when (*Then a 5 min break, at 9:02 PM*), and today's sessions and minutes
    with one dot per session of the daily goal. Pill: a ring of the time done with the time and the phase inside,
    what comes next, the goal's dots and today's total, centred.
  - **Where it goes**, under *Position (or drag it)*: next to the tray icons (default), at the left end of the
    taskbar, after the taskbar apps, in the middle of the free space, or floating on the desktop. **Drag it** to any
    spot on any taskbar (it snaps to the nearest free place and stays there, *Where you dragged it*), onto another
    monitor's taskbar (it moves there), or off the taskbar onto the desktop (it floats there, on a plate; drag it
    around). With several monitors: *Main taskbar*, one display only, or *Every taskbar*. *Lock position* stops
    dragging; *Reset position* goes back.
  - *Size*: small, normal or large. *Background behind it* puts a plate behind it, for see-through taskbars.
  - *Show details on hover* (on by default): a card above it while the mouse rests on it.
- **When a phase ends**: a Windows notification and the chosen sound. After a focus session the break starts by itself (an option). After
  a break, focus waits for a click (or starts by itself, also an option). Clicking the notification starts the next
  phase when it is waiting.
- **Menu**: what is going on now, *Start focus* / *Pause* / *Resume*, *Skip to the break* / *Skip to focus*,
  *Stop and reset*, *Settings...*, *Taskbar timer position* (show it, and the position and look items above),
  today's focus sessions and their time, *Exit*.
- **Settings window** (*Settings...*, or `Pomodoro.exe --settings`): everything on one page, applied as you change
  it, in the Windows app theme.
  - *Timer*: presets (*Classic* 25/5, *Short* 15/3, *Deep work* 50/10) and a **(-) value (+)** stepper for each of
    *Focus* (1 to 180 min), *Short break* (1 to 60), *Long break* (1 to 60) and *Long break after* (1 to 12 focus
    sessions, or never). Focus and long breaks step by 5 minutes from 10 up, by 1 below; holding a button keeps
    stepping, and the mouse wheel over a row steps by 1. Under them, one round drawn to scale in the phases'
    colours, with its total time.
  - *Start breaks by themselves*, *Start the next focus by itself*, *Start with Windows*.
  - *Daily goal*: 1 to 12 focus sessions a day, or off. The menu and the timer's tooltip count towards it, and the
    notification says when it is reached.
  - *Sound when a phase ends*: *Off*, *Notification*, *Chime*, *Alarm* (Windows' looping alarm sound, which also
    plays with Do not disturb on). Choosing one plays it.
  - *Taskbar*: show the timer, *Minimal* / *Pill*, *Show seconds* (off: `24 min`, seconds in the last minute),
    *Show the phase name*, *Hide it while stopped*, *Time on the tray icon* (off: always the tomato).
  - *Shortcut to start / pause*: Ctrl+Alt+P, Win+Alt+P, Ctrl+Alt+Space or off, from anywhere (the first start takes
    the first free one; a red line says when another app has it). The menu shows it beside *Start focus*.
  - *Focus, last 7 days*: a bar of focus minutes for each day, today's in full colour, the daily goal as a dotted
    line, and the week's total. The last four weeks are kept.

Starting `Pomodoro.exe` while it runs starts or pauses the timer (pin it to Start or bind it to a key in a launcher).
`Pomodoro.exe --settings` opens the settings window; `Pomodoro.exe --quit` closes a running copy. The timer is not kept across restarts.

## Settings

`HKCU\Software\WirelessBattery` (DWORDs): `PomodoroFocus`, `PomodoroShortBreak`, `PomodoroLongBreak` (minutes),
`PomodoroLongEvery` (0: no long breaks), `PomodoroAutoBreak`, `PomodoroAutoFocus`, `PomodoroSoundKind` (0 none,
1 the notification's, 2 chime, 3 alarm; read from the older `PomodoroSound` when missing), `PomodoroDailyGoal`
(0: none), `PomodoroIconTime`, `PomodoroWidget`, `PomodoroWidgetSeconds`, `PomodoroWidgetStyle` (0 minimal, 1 pill), `PomodoroWidgetPhase`,
`PomodoroWidgetHideStopped`, `PomodoroHotkey` (0 off, 1 Ctrl+Alt+P, 2 Win+Alt+P, 3 Ctrl+Alt+Space),
`PomodoroHistory` (a string: `20261209=75,20261208=50`, focus minutes a day); the widget's place and look: `PomodoroWidgetSpot` (0 next to the tray, 1 far left,
2 after the apps, 3 middle, 4 floating, 5 where it was dragged), `PomodoroWidgetAlong`, `PomodoroWidgetMonitor`,
`PomodoroWidgetFloatX` / `FloatY` / `FloatMonitor`, `PomodoroWidgetLocked`, `PomodoroWidgetSize`,
`PomodoroWidgetPlate`, `PomodoroWidgetCard`,
`PomodoroDay` / `PomodoroToday` / `PomodoroTodayMinutes` (today's count, `yyyymmdd`), `PomodoroIconPromoted`.

Start with Windows: `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`, value `KrispyPomodoro`.
Install state for the hub: `HKCU\Software\KrispyTools\Apps\pomodoro`, written at each start.

## Sync (`shared/krispy_sync.h`)

In: `Quit` exits, `OpenSettings` opens the settings window, `SettingsChanged` from the hub re-reads the settings.
Out: `Started` / `Exiting`.

## Code

- `src/pomodoro_model.h`: the timer, phases, icon number and wake-up times (tested in `tests/pomodoro_model_test.cpp`).
- `src/main.cpp`: the hidden main window, tray icon, taskbar timer, menu, notifications and sounds.
- `shared/taskbar_widget.h`: the taskbar widget window (placed with `shared/taskbar.h`, like the Now Playing strip).
- `shared/tray_basics.h`, `shared/tray_draw.h`: the tray app basics and the hand-drawn icon and widget.
- `res/`: icon (`make_icon.py` draws `app.ico`), manifest, version.

Build: `build.bat pomodoro` (or `make Pomodoro.exe`).

## Build from source

MinGW-w64 (`g++`, `windres`, `ar` on `PATH`; MSYS2's `mingw-w64-x86_64-gcc` works) and Windows PowerShell, from the
repository root:

```powershell
build.bat pomodoro
```

or `make Pomodoro.exe` from an MSYS2 shell. `build.bat pomodoro 1.2.3 stable` stamps a version. The shared code
(`shared/`) and the translations (`lang/`) come with the repository.

## Issues and contributions

Found a bug in Pomodoro or have an idea? [Open an issue](https://github.com/krisgfx9/krispy-taskbar-pomodoro/issues) here.
[Pull requests](https://github.com/krisgfx9/krispy-taskbar-pomodoro/pulls) are welcome here too.

How a pull request gets in: every Krispy app is developed in [Wireless-Device-Battery-Monitor](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor), and this
repository is updated from it automatically. A pull request here is reviewed here, then applied to the main
repository with you as the author. The PR closes with a link to that commit, and your change shows up here at the
next sync.

Changes to `shared/` (code several apps use) or to more than one app: please open them on the
[main repository](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor) instead, so their effect on every app can be seen. BatteryHub's issues live there too.

## Support

Pomodoro is free and open source. If it's useful to you, you can support it on [Ko-fi](https://ko-fi.com/krisgfx),
[PayPal](https://www.paypal.com/paypalme/krisgfx) or [GitHub Sponsors](https://github.com/sponsors/krisgfx9). It helps
me keep my apps free alongside my studies. Not able to donate? A ⭐ star, sharing it, or reporting a bug helps just as
much. Questions and ideas are welcome on [Discord](https://discord.gg/ZgDDUPP8ye).

## Part of Krispy Tools

Pomodoro is one of the [Krispy Tools](https://github.com/krisgfx9/krispy-tools): small Windows taskbar apps that work
alone and together.

| | App | Repository |
|---|---|---|
| | Krispy Tools (hub) | [krispy-tools](https://github.com/krisgfx9/krispy-tools) |
| | BatteryHub | [Wireless-Device-Battery-Monitor](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor) |
| | Now Playing | [krispy-now-playing-on-taskbar](https://github.com/krisgfx9/krispy-now-playing-on-taskbar) |
| | Volume Mixer | [krispy-taskbar-volume-mixer](https://github.com/krisgfx9/krispy-taskbar-volume-mixer) |
| **▶** | **Pomodoro** | **[krispy-taskbar-pomodoro](https://github.com/krisgfx9/krispy-taskbar-pomodoro)** |
| | To-do | [krispy-taskbar-todo](https://github.com/krisgfx9/krispy-taskbar-todo) |

All of them: [topic `krispy-tools`](https://github.com/topics/krispy-tools) · GPL-3.0
