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
| 10 | Resize to minimum/maximum, especially vertically, and drag-resize continuously (macOS first) | No assert, no clipped meters, no freeze, no shaking/scaling of the whole UI while dragging; meters resume animating as soon as the drag stops |
| 11 | Retina display | Text sharp at the same size as before |
| 12 | With "Send all keyboard input to plug-in" ON: Cmd+click a slider, Cmd+A, Cmd+C; paste elsewhere. Copy a number elsewhere, Cmd+V into a slider, twice without releasing Cmd | Copy and paste work both ways; the second paste also works |
| 12b | With the option OFF: right-click a slider in Meter Settings > Copy / Paste / Reset to Default | Works (mouse only, independent of host key routing). Cmd+C/V go to REAPER (expected: REAPER keeps them unless the option is on) |
| 12c | With the option OFF, plugin window focused, no text field active: press Space and other REAPER shortcuts | REAPER handles them (the plugin no longer swallows keys it isn't using) |
| 12d | Type digits into a slider (Cmd+click) with the option OFF | Digits arrive; Return applies (if REAPER takes Return, use the option or click outside) |
| 13 | Click anywhere on a meter (bars, scale, readouts) | Max holds and peak bars reset. With the Settings menu or Meter Settings dialog open, clicking the meter only closes them, without resetting |
| 13b | Meter Settings open: click inside it; click elsewhere in the plugin; press Esc | Inside: stays open. Elsewhere: closes. Esc: closes (unless typing a value, where Esc cancels the value) |
| 14 | Skew 10 and skew 0.5 with range -90..+30, tick steps 1/3/6/12, small and large editor sizes | Ticks and labels only at multiples of the tick step; labels never overlap (crowded ones are left out, their ticks remain) |
| 15 | Retina: compare text edges with a zoomed screenshot; drag the window between a Retina and a non-Retina display | Text crisp at both; UI fills the window; clicks land where drawn |

## Diagnosing resize behaviour

Launch the host from a terminal with a frame log:

    SM3_FRAME_LOG=/tmp/sm3-frames.log /Applications/REAPER.app/Contents/MacOS/REAPER

Each frame logs the time (ms), the thread that drew it (`main` = JUCE's synchronous resize
frame on macOS, `render` = render thread), the GL viewport and the component size; resize
start/settle events are logged too. A frame whose viewport doesn't match the component size,
or `render` frames between `resize started` and `resize settled`, point at stale frames.
