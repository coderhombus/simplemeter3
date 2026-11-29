# Manual DAW checks

Automated tests cover the measurement maths, settings/state handling and editor lifecycle
(`xmake test`, `simplemeter3_HostTests`). These need a real host. REAPER first.

| # | Check | Expected |
| --- | --- | --- |
| 1 | Mono and stereo tracks; signal on one channel only | Bar count matches (M, or L/R); only that channel's bar moves |
| 2 | Track with more than `kMaxChannels` (2) channels | Plugin offers mono/stereo only; first pair metered |
| 3 | Change project sample rate, buffer size, channel pins with the editor open, while playing | No crash; RMS window (ms) unchanged |
| 4 | Four instances with editors open; close two | Remaining editors respond to mouse and keyboard |
| 5 | Open A and B; close only A's window; open B's Settings menu | Menu opens (regression for the old shared "backend active" flag) |
| 6 | Open/close an FX window rapidly; dock/undock it; hide/show the FX chain | No hang, fonts still drawn |
| 7 | Change meter settings, editor size and layout; save project; reopen | All restored. Same with an FX preset save/load |
| 8 | Single-sample impulse every 100 ms at a 32-sample buffer | Peak readout/bar shows every impulse (was missed before) |
| 9 | Upstream plugin outputting NaN/Inf, then clean audio | Meter keeps working, recovers within one window |
| 10 | Resize to minimum/maximum, especially vertically | No assert, no clipped meters, no freeze (was: brief freeze on vertical resize) |
| 11 | Retina display | Text sharp at the same size as before |
