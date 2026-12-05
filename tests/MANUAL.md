# Manual DAW checks

Automated tests cover the measurement maths, settings/state handling and editor lifecycle
(`xmake test`, `simplemeter3_HostTests`). These need a real host. REAPER first.

| # | Check | Expected |
| --- | --- | --- |
| 1 | Mono and stereo tracks; signal on one channel only | Bar count matches (M, or L/R); only that channel's bar moves |
| 2 | Track with 6 (5.1), 12 (7.1.4), 16 and 64 channels; then 66 | One bar per channel; the meters keep their width (bars get narrower; per-channel values and labels are hidden when they don't fit); with Channel labels on, names match the host's layout (discrete: 1..N). Above 64 the plugin refuses the layout |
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
| 16 | REAPER loudness: render a reference file (EBU 3341 cases from the EBU site) through the track; compare M/S/I/LRA with REAPER's own LUFS meter (JS: Loudness Meter) | Within 0.1 LU (I, M, S), 1 LU (LRA). True peak within 0.2 dB of REAPER's true-peak readout |
| 17 | Playback: "Reset holds" on, "Reset loudness" off (default); stop/start, loop, seek while playing | Holds reset on each start only (not on loop wraps or seeks); integrated keeps accumulating. With "Reset loudness" on, integrated restarts on each start. Render (offline): resets once at the start |
| 18 | Click one meter; right-click a meter: Reset Holds / Reset Loudness; Settings menu: same items; Playback > Reset Loudness Now | Every one of them resets both meters: holds and maxima clear; Reset Loudness clears I, LRA and M/S maxima (bars keep moving) |
| 19 | Frame rate 30 / 60 / 120 / Display (Meter Settings > Display) | Animation rate changes (120 only on a display of 120 Hz or more); peak readouts still catch single-sample impulses (check 8) at 30 fps |
| 21 | Loudness bar M / S / I with channel labels on; watch it next to the peak bars | Letter under the bar matches; the M and S bars move as smoothly as the level bars (updated every 10 ms) |
| 22 | Meter Settings: change settings on two tabs; "Reset to Defaults" on one tab; then "Reset All" | Only the current tab resets; Reset All resets every tab (menu items and window size kept) |
| 23 | Meter Settings > Scale > Value size 60 % and 160 % | The scale's dB values (and channel labels) change size and the scale's width follows; the readouts keep their size. dB values are dimmer than the LUFS readouts |
| 24 | Meter Settings: tabs; sliders and button rows | Tabs in alphabetical order; every slider and button row starts at the same horizontal position |
| 25 | Bottom panel: drag Input gain to +6 dB; Output gain to -6 dB; double-click a knob; right-click > Reset; Cmd+click and type `-3` | Output meter follows (+6 dB in, -6 dB out); double-click and Reset return to 0.0 dB; typed value applies |
| 26 | Automation: arm Input Gain for write (REAPER: Latch), drag the knob, play back | One automation pass per drag, no stray points after release; playback moves the knob |
| 27 | Plugin Bypass on/off while playing; then REAPER's own FX bypass | Plugin Bypass: click-free 10 ms fade, output = input, meters keep running. Host bypass is separate and switches the whole plugin |
| 28 | REAPER: the plugin's automation/parameter list (envelope button); then the FX window's bypass checkbox; then the same in another VST3 host if available | Parameters: Input Gain, Output Gain, Plugin Bypass, plus REAPER's own Bypass/Wet entries; no second anonymous "Bypass" and no "Host Bypass" in the automatable list. REAPER's bypass checkbox still bypasses the plugin |
| 29 | Bottom panel: the "Channel Strip" tab; save the project and reopen | Tab shown with Input, Output and Bypass groups; still selected after reopening |
| 20 | Independent hold times: set peak 0.5 s, loudness Inf | Peak hold falls quickly; loudness hold line stays until clicked |
| 15 | Retina: compare text edges with a zoomed screenshot; drag the window between a Retina and a non-Retina display | Text crisp at both; UI fills the window; clicks land where drawn |

## Diagnosing resize behaviour

Launch the host from a terminal with a frame log:

    SIMPLEMETER3_FRAME_LOG=/tmp/frames.log /Applications/REAPER.app/Contents/MacOS/REAPER

Each frame logs the time (ms), the thread that drew it (`main` = JUCE's synchronous resize
frame on macOS, `render` = render thread), the GL viewport and the component size; resize
start/settle events are logged too. A frame whose viewport doesn't match the component size
points at a stale frame. Component painting is always on (JUCE only allows setting it before
the context is attached), so render-thread frames wait for the message thread during a resize.
