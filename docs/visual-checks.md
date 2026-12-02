# Looking at the game: frames of the port and of the original

This guide is for a contributor's agent on the **full path** (ONBOARDING.md): Unreal installed and
step 0 done, so the clone's main folder has a package in `build\package-play`. It describes how the
maintainer's sessions look at the game: they start the packaged port off screen at a chosen place,
time and weather, save frames, and take frames of the original game from the same camera to
compare. Follow the steps as written. If a command here fails or does something other than what
the guide says, stop and tell your human what you ran and what happened. Do not work around it.

Commands are PowerShell, run from the clone's main folder unless a step says otherwise. `<package>`
is the package folder (the one that holds `Windows\SaUnreal.exe`), normally
`<clone>\build\package-play`. A git worktree has no package of its own: from a worktree, pass the
main folder's package with its full path.

## Rules that always apply

- **Never a visible window for the port.** Every port launch for a check has `-RenderOffscreen`.
  The scripts below add it. Never start the port by hand without it.
- **Frames of the original are Rockstar's images.** Keep them on your machine only. Never commit
  them and never attach them to an issue, a PR, Discord or any other public place. In an issue,
  describe the difference in words (place, time, weather, what differs) and attach only the port's
  frame. The port's frames show converted game content too, so attach a port frame only when the
  issue needs it, and never commit one.
- Frames and logs go under `build\` (ignored by Git) or the package's `Saved\` folder. Nothing a
  run produces goes into the repository.
- The game folder step 0 read (`SA_GAME_DIR`) and the converted content are read only. Frames of the
  original need a **separate copy** (see "Frames of the original").
- One game run on the GPU at a time. The scripts take the GPU lock themselves (below). Do not run
  two capture scripts at once, and do not start one while your human is playing the port or GTA SA.

## The tools in one table

| What | Tool | Port or original |
| --- | --- | --- |
| One frame from a fixed camera | `tools\capture_view.ps1` | port |
| A series of frames while the camera flies a route | `tools\capture_series.ps1` | port |
| A series of frames of one scenario | `tools\capture_scenario_series.ps1` | port |
| The same shot with and without a switch | `tools\port_ab_frames.ps1` | port |
| Run scenarios and check their logs | `tools\run_scenarios.ps1` | port |
| Frames from a list of shot lines | `tools\capture_original.ps1` | original |
| The shot groups of `tools/original_frames_shots.txt` | `tools\capture_bug_frames.ps1` | original |
| Both games from the same cameras, with numbers | `tools\colour_survey.ps1` | both |
| Pixel difference of two frames | `tools/frame_diff.py` | either |
| Original and port side by side | `tools/frame_pairs.py` | both |

What each one needs:

- Python 3 with Pillow (`capture_original.ps1` resizes with it) and NumPy (`frame_diff.py`):
  `python -m pip install pillow numpy`.
- `SA_CONTENT_ROOT` (the converted content) and `SA_GAME_DIR` (your game) in
  `%USERPROFILE%\.sa-unreal\paths.json`; `python tools/sa_paths.py` prints both. Step 0 converts
  into `..\sa-content\content` next to the clone, not into the game folder, so set
  `SA_CONTENT_ROOT` to that folder. The port scripts pass both paths to the game
  (`-SaContentRoot=`, `-SaGameDir=`). The port reads tables of `gta_sa.exe` (sounds, animation
  groups, menu screens) from `-SaGameDir`.
- `SA_ORIGINAL_DIR`, only for frames of the original (below).

## 1. Frames of the port

### 1.1 Launching the package off screen

A port run for a check is the packaged `SaUnreal.exe` with the streamed map, off screen, at a fixed
resolution, without sound, ending by itself:

```powershell
& "<package>\Windows\SaUnreal.exe" /Game/Maps/WorldStream -d3d11 -RenderOffscreen -windowed -ResX=1280 -ResY=720 -nosound -unattended "-SaContentRoot=<content>" "-SaGameDir=<game folder>" "-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer" -SaBootstrapSmokeSeconds=25 "-abslog=<package>\my-run.log"
```

- `-RenderOffscreen`: draws without a window. Always present.
- `-SaBootstrapSmokeSeconds=N`: the game exits after N seconds of the run (map loading comes on
  top; allow about 4 minutes in all before you treat a run as hung).
- `-abslog=<file>`: the log. Read it after the run. A good run has no `Fatal error`, no
  `Unhandled Exception` and no `Ensure condition failed`.
- The `-ini:...LocalPlayerClassName=...` argument is needed by every run (the cooked package
  cannot set that class itself).

Prefer the scripts below to a hand-written line: they add all of this, take the GPU lock, start
the game at Normal priority, wait for it and stop it if it hangs.

### 1.2 Putting the camera, the player, the time and the weather where you want

All positions are GTA world metres (x east, y north, z up), as in the original and in gta-reversed.
These options exist (read in `Source/SaUnreal/Private/SaBootstrapGameMode.cpp`; more of them in
`docs/bootstrap.md`):

| Option | What it does |
| --- | --- |
| `-SaCamera=x,y,z` | Moves the free spectator camera there before the first frame. The world streams around it. No player is needed. |
| `-SaLookAt=x,y,z` | With `-SaCamera`: the point the camera looks at. |
| `-SaPed` | Puts CJ in the world (player-controlled; the follow camera follows him). |
| `-SaPedAt=x,y,heading[,height]` | With `-SaPed`: CJ starts at x, y on the ground, facing `heading` degrees (0 = north, 90 = west), optionally `height` metres above the ground. |
| `-SaClock=hh:mm` | The game clock at the start. The last `-SaClock=` on the line wins. The clock then runs (a game minute a second): a 25 s run started at 20:00 ends near 20:24. |
| `-SaFreezeClock` | The clock stays at `-SaClock` (a frame at an exact time). |
| `-SaWeather=n` | Forces that weather at once. The last `-SaWeather=` wins. |
| `-SaNoScripts` | `main.scm` does not run (no intro, no mission scripts moving the player). |
| `-SaNoPopulation` | No ambient peds and traffic. |
| `-SaCaptureEye=x,y,z` `-SaCaptureLookAt=x,y,z` | The burst frames (`-SaCaptureBurst`) are drawn from this fixed place, whatever camera the game runs (a car's follow camera included). |
| `-SaFps` | Draws the frame rate and a line `CJ x, y, z  camera x, y, z  heading h  pitch p` (see section 2). |

Weather numbers (the executable's `CWeather` ids, as the repository uses them):
0 extra sunny Los Angeles, 1 sunny LA, 4 cloudy LA, 6 extra sunny San Fierro, 9 foggy San Fierro,
11 extra sunny Las Venturas, 14 extra sunny countryside, 16 rainy countryside, 17 extra sunny
desert, 19 sandstorm. The valid range is 0–22.

`-SaCamera`/`-SaLookAt` do not move the camera while the player drives (the follow camera wins);
for a frame in a car use `-SaCaptureBurst=N` with `-SaCaptureEye`/`-SaCaptureLookAt`.

### 1.3 Capturing frames, and where they land

| Option | Frame file (under `<package>\Windows\SaUnreal\Saved\Screenshots\`) |
| --- | --- |
| `-SaBootstrapCapture` | Turns captures on. Without it, none of the options below saves anything. |
| `-SaCaptureName=<name>` | One frame at the end of the run (`-SaBootstrapSmokeSeconds`): `<name>.png`. Without a name the map's name is used. |
| `-SaCaptureEvery=<seconds>` | A frame every that many seconds of the run: `<name>_t<ms>.png`. |
| `-SaCaptureBurst=N` | N consecutive frames after the last one: `<name>_burst_00.png` … |
| `-SaCaptureHud` | Asks for the HUD (radar, money) in the frames. `docs/bootstrap.md` says that without it a frame shows the 3D view only, but a `capture_view.ps1` frame taken without it on 2026-12-02 showed the HUD (clock, radar, money). Look at your frame before relying on either. |

The frames are written inside the package, not into your branch. Copy the ones you keep to
`build\frames\` (or another folder under `build\`) and give each a name that says what it is.

The scripts:

```powershell
# One frame from a fixed camera: 1920x1080, clear weather (0), no scripts, a 25 s run, the clock
# held at 20:00. Takes 30 s to 3 min (the first run after a while is the slow one).
tools\capture_view.ps1 -Package <package> -Name grove-dusk -Camera '2441,-1662,26.9' -LookAt '2520,-1668,14.6' -Clock '20:00' -Extra '-SaFreezeClock'

# A frame every second while the camera flies a route (x,y,z;x,y,z;...) into a place and stays.
tools\capture_series.ps1 -Package <package> -Name lod-walk -Route '2400,-1650,40;2470,-1660,20' -Seconds 35 -Every 1

# Frames of one scenario of tools/scenarios.json, every 0.5 s for 12 s.
tools\capture_scenario_series.ps1 -Package <package> -Scenario car-enter-seat -Seconds 12 -Every 0.5

# The same shot twice, as is (-on) and with a switch (-off): name|clock|eye|look.
tools\port_ab_frames.ps1 -Package <package> -Out build\frames\ab -Off '-SaNoStencilShadows' -Shots 'car-12|12:00|2500,-1676,17|2508,-1666,13'
```

`capture_view.ps1` prints the frame's path and the renderer's `drawn=… lods=…` counts; the log is
`<package>\<name>.log`. `capture_series.ps1` and `capture_scenario_series.ps1` print how many frames
they saved. `port_ab_frames.ps1` copies its frames to `<Out>\<name>-on.png` and `<name>-off.png`
(logs next to them). Every script has `-Extra '<more options>'` for anything else (`-SaPed
-SaPedAt=...`, a log switch). Read a frame with your file-reading tool (it shows images) and say
what you see in it; do not guess from the log.

### 1.4 Running one scenario and reading its result

A scenario is a named port run in `tools/scenarios.json`: its own arguments, a time, and patterns
its log must (`expect`) or must not (`forbid`) contain. `tools\run_scenarios.ps1` runs them off
screen and checks each log.

```powershell
tools\run_scenarios.ps1 -Package <package> -Only '^texture-shimmer$'
```

- `-Only` is a regular expression on the name (a plain word matches as a substring, so anchor it
  with `^…$` for exactly one). `-Kind visual` keeps one kind. `-Seconds 20` shortens every run.
- The default package is `build\package-play` of the folder the script is in; from a worktree pass
  the main folder's package with its full path.
- Logs go to `build\scenarios\<name>.log`, the summary to `build\scenarios\summary.txt` (the
  previous summary is kept as `summary-previous.txt`). Each game gets its own settings and save
  folder, `build\scenarios\run\<name>\user`, so a run never changes your human's own settings.
- A frame the scenario saves (`-SaCaptureName=`) lands in the package's `Saved\Screenshots`.
- The script's exit code is the number of failed scenarios.

A summary line looks like this:

```text
passed  texture-shimmer    25 s  errors   0  warnings   12  visual    61 s wall
FAILED  some-scenario      18 s  errors   2  warnings    3  logic     40 s wall   missing /Pattern it expects/
```

A scenario fails when the game exits with an error code or does not exit, when its log has a fatal
error, a crash or an ensure, when an `expect` pattern is missing, or when a `forbid` pattern is
found. The reasons are at the end of the line; the details are in its log. A failure listed as
`fatal at exit` crashed after the engine shut down: say so, it is a known class of crash
(`docs/notes/testing-flow.ru.md`), not your change, unless your change touched shutdown.

Before your change, run the same scenario on the package as it is (or on `main`'s build) to know
whether it already failed; report both results.

### 1.5 Adding a scenario

Add an entry to the `scenarios` array of `tools/scenarios.json`. The runner puts the `common` line
in front of every scenario (the streamed map, `-d3d11 -SaClock=12:00 -SaWeather=0
-RenderOffscreen -windowed -ResX=1280 -ResY=720 -nosound -unattended`), so `args` holds only what
the scenario adds:

```json
{
  "name": "grove-dusk-view",
  "kind": "visual",
  "seconds": 25,
  "args": "-SaNoScripts -SaNoPopulation -SaClock=20:00 -SaCamera=2441,-1662,26.9 -SaLookAt=2520,-1668,14.6 -SaBootstrapCapture -SaCaptureName=grove-dusk-view",
  "expect": ["Start weather 0"],
  "covers": ["Source/*TimeCycle*"]
}
```

- `kind` (required in practice): `visual` saves or compares frames (needs the GPU); `logic` checks
  only log patterns; `perf` measures timing or frame rate and always runs alone. Without `kind` a
  scenario counts as `logic` with the GPU.
- `nogpu: true`: only for a `logic` scenario that you have seen pass with `-nullrhi`
  (`tools\run_scenarios.ps1 -Only '^name$' -NullRhi`). Set it from that run, never by guess.
- `covers`: path globs of the code the scenario proves (`"Source/*Fight*"`).
  `tools/select_scenarios.py` uses them to pick the scenarios for changed files.
- `expect` / `forbid`: regular expressions on the log. Pick lines your feature writes, so that the
  scenario fails when the feature does not run.
- `{root}` in `args` is replaced by the repository's folder (forward slashes), for files under
  `tools/` (`"-SaSurvey={root}/tools/my_shots.txt"`).
- Run it once with `-Only '^name$'` and report its summary line. A `visual` scenario's frame is
  only useful if somebody looks at it: open it and describe it in your report.
- If another branch also changed `tools/scenarios.json`, `python tools/merge_scenarios.py` resolves
  the conflict.

## 2. Finding and recording a location

A check is only repeatable if the place is written down exactly. You need a camera (eye and look
point in GTA metres), or a player position and heading, plus the time and the weather.

Where to get coordinates:

1. **Places already written down.** Search before you invent a place:
   - `tools/original_frames_shots.txt`, `tools/colour_bugs_175_shots.txt`,
     `tools/dawn_colours_shots.txt`, `tools/colour_survey_scenario.txt`: shot lines (format below);
   - `tools/colour_survey_places.txt`: 36 places across the map, the heights there are metres above
     the ground, not absolute;
   - `tools/scenarios.json`: the `-SaCamera`, `-SaLookAt`, `-SaPedAt` of every scenario;
   - `tools/routes/*.route`: each file's first comment gives the start place and heading.
2. **Your human playing the port.** `build\package-play\Play.cmd` starts the port with `-SaFps`,
   which draws `CJ x, y, z  camera x, y, z  heading h  pitch p` in the top left corner. Ask your
   human to stand where the problem shows and to read you that line (or send a screenshot of it).
   `heading` is the camera's: 0 = north (+y), 90 = west, in degrees; `pitch` is positive upwards.
   A look point 20 m ahead of that camera is
   `look = camera + 20 * (-sin(heading) * cos(pitch), cos(heading) * cos(pitch), sin(pitch))`.
3. **Logs that print positions**, when a run already does what you need: `-SaPedWarpAt` (`puts the
   player at x y z heading h`), deaths (`Death: resurrected at …`), entries and exits
   (`Interiors: entry/exit … at x,y,z heading h`), the step trace (`Trace start: ped at …`), and in
   the original FrameCapture's own log (`FrameCapture.log`, one line per frame with the player's
   position). There is no port option that logs the player's position every second; if you need
   one, say so in your report (a `-Sa…Log` option in `SaBootstrapGameMode.cpp` would be the tool).
4. **gta-reversed and the game's data** (map files under the converted content) give positions of
   buildings and markers when the place is a known landmark.

How to write it down: as a **shot line**, the one format that both the port and the original read:

```text
# name  x y z  lookX lookY lookZ  hour minute  weather  [flags]
grove-dusk 2441 -1662 26.9 2520 -1668 14.6 20 0 0
```

- The port takes a file of shot lines with `-SaSurvey=<file>` (each shot: the camera moves there,
  the clock and weather are held, after `-SaSurveySeconds` (8) the frame is saved as
  `Saved\Screenshots\<-SaSurveyPrefix><name>.png`; `tools\colour_survey.ps1 -Port` runs it).
- The original takes the same file with `tools\capture_original.ps1 -ShotFile <file>`.
- For a single port frame the same numbers go into `capture_view.ps1 -Camera 'x,y,z' -LookAt
  'x,y,z' -Clock 'hh:mm'` (weather 0) or into a scenario's `-SaCamera`, `-SaLookAt`, `-SaClock`,
  `-SaWeather`.

Keep the line where the next person finds it: in the issue text, in `docs/notes/<feature>.ru.md`,
or, for shots worth taking again, in a `tools/<feature>_shots.txt` file committed with your branch
(coordinates are fine to commit; frames are not).

## 3. Frames of the original game

The maintainer compares with a real frame of the original before concluding "it is like this in
the original": reasoning from data alone has been wrong (`docs/adr/0065-original-frame-capture.ru.md`).
This part is semi-automatic and needs setup on your human's side.

### 3.1 A separate copy of the game

`capture_original.ps1` **writes into the game folder**: it installs `scripts\FrameCapture.asi`,
writes `frame_capture.txt`, and the plugin keeps the game's settings and saves in
`<copy>\userfiles` and writes frames to `<copy>\frame-capture\`. So it needs a copy of your human's
own GTA SA 1.0 US that may be modified, never the installation step 0 reads.

1. Ask your human to copy their whole 1.0 US game folder to a new folder (for example next to the
   original one). Copying their own game is their action; do not fetch a copy from anywhere.
2. Check the copy's `gta_sa.exe` has the same SHA-256 as in ONBOARDING.md (`237DCD1B…E0E059`).
   FrameCapture only works on 1.0 US.
3. Add it to `%USERPROFILE%\.sa-unreal\paths.json` as `"SA_ORIGINAL_DIR": "<copy, forward
   slashes>"`. `python tools/sa_paths.py` must print it, and it must differ from `SA_GAME_DIR`.
   The scripts refuse to run on `SA_GAME_DIR` or on a folder without `scripts\`.

### 3.2 An ASI loader and FrameCapture.asi

1. An **ASI loader** must be installed in the copy, so that plugins in `<copy>\scripts\` load. The
   maintainer's copy uses Silent's ASI Loader (it replaces `vorbisFile.dll` and keeps the original
   as `vorbisHooked.dll`); the Ultimate ASI Loader also loads from `scripts\`. Your human installs
   it from its author's release page into the copy, and creates the `scripts` folder if the loader
   did not. Do not download or run it yourself.
2. `FrameCapture.asi` is built from source by the scripts: `tools\frame-capture\build.ps1`
   compiles `tools/frame-capture/FrameCapture.cpp` with the Visual Studio x86 C++ tools (the same
   Build Tools as the quick path; the x86 tools come with the C++ workload) into
   `build\frame-capture\FrameCapture.asi`. `capture_original.ps1` builds it when it is missing or
   older than the source and copies it into `<copy>\scripts\`. You do not copy it by hand. A line
   `'vswhere.exe' is not recognized` during that build comes from Visual Studio's own environment
   script and is harmless when `Built …FrameCapture.asi` follows.
3. Recommended, not required: `SilentPatchSA.asi` in `scripts\` (the port takes SilentPatch's
   fixes by default), and a borderless-window plugin so the game does not take the whole screen.
   Nothing else that changes the picture: no ENB, no timecycle or colour mods. A `CheatMenu.asi`
   is renamed to `.off` while the script runs, because it overrides the timecycle colours.
4. A save: the plugin loads save slot 0 (`GTASAsf1.b`) from the main menu (`slot N` in the shot
   file picks another). The first run copies your human's saves and `gta_sa.set` from
   `Documents\GTA San Andreas User Files` into `<copy>\userfiles` (reading, never changing them).
   With no save there, your human must make one in the copy first. The save's place does not
   matter: the plugin moves to each shot.

### 3.3 Setting the place, time and weather

The shot line of section 2 sets all three:

```text
wait 6000
grove-dusk 2441 -1662 26.9 2520 -1668 14.6 20 0 0
```

For each line the plugin moves the hidden player to the camera, loads the scene there, fixes the
camera, holds the clock and the weather, switches off peds, traffic and the HUD, waits, and writes
`frame-capture\<name>.bmp`. `wait N` is the number of game frames to wait per shot: use `wait 6000`
or more. With the frame limiter off the game runs hundreds of frames a second, and a short wait
captures a black screen (the plugin's own default is 150 frames; `capture_original.ps1` adds
`wait 6000` to a shot list that has no `wait` line). Flags after the weather (all in the comment at the top of
`tools/frame-capture/FrameCapture.cpp` and in `docs/notes/frame-capture.ru.md`):

- `hud` keeps the HUD; `noload` lets the world stream in as after a teleport, instead of loading
  the whole scene at once. Use it when you compare with a port frame taken with `-SaCamera`,
  which does not preload the scene either;
- `player=x,y,z,h` shows CJ standing there; `car=m,x,y,z,h[,c1,c2]` places a car with its lights on;
  `crowd=N,step`, `fx=q`, `sniper`, `aim`, `jetpack`, `weapon=t,m`, `fire=N`, `target=N`, `fwd`,
  `burst=N` for the scenes listed there; `nowater`, `nostencil` remove water or stencil shadows.

### 3.4 Running `capture_original.ps1`

```powershell
tools\capture_original.ps1 -Out build\original-frames\mine -Shots 'wait 6000','grove-dusk 2441 -1662 26.9 2520 -1668 14.6 20 0 0'
tools\capture_original.ps1 -ShotFile build\my_shots.txt -Out build\original-frames\mine -Width 1280
```

What it does, in order: refuses `SA_GAME_DIR` or a copy without `scripts\`; waits while any
`gta_sa.exe` runs; takes the GPU lock; builds and installs `FrameCapture.asi`; backs up your
human's `Documents\GTA San Andreas User Files\gta_sa.set`; writes `frame_capture.txt`; starts the
game; waits until `FrameCapture.log` says `Done:` (at most `-TimeoutSeconds`, 600); converts each
frame to PNG at `-Width` (1280) in `-Out`; stops the game; restores `CheatMenu.asi`; checks that
the user's `gta_sa.set` is unchanged and restores it if it is not.

Resolution: `-Resolution native` (the default) starts the game in the desktop's own video mode,
`-Resolution 2560x1440` in that one. The plugin selects the mode when the game starts, whatever
the copy's `userfiles\gta_sa.set` holds (the game then saves it there), and logs `Resolution WxH:
video mode N`. A game that is already running keeps its mode. `-Width` only sets the width of the
PNGs in `-Out`: it downscales them (1280 by default; `-Width 0` keeps the full size). The BMPs in
`<copy>\frame-capture\` always have the game's full resolution.

It prints the plugin's log lines and `frame <path>` or `missing <name>` for each shot. A `missing`
shot, or no `Done:` before the timeout, means the plugin did not get there: read
`<copy>\FrameCapture.log` (the slot it loaded, `User files: …\userfiles`, the weather and the
player position of each frame) and report it.

Automated: placing the camera, clock, weather, loading the save from the main menu, taking and
converting the frames, protecting your human's settings. Not automated: making the copy,
installing the ASI loader, having a save, and **the game opens a real window** (full screen, or
borderless with a plugin). Run it only when your human agrees and is not using the computer for a
game. The plugin cannot take frames from a moving car or a scripted sequence; for those, describe
what your human sees in the original in words.

`tools\capture_bug_frames.ps1` takes the groups of `tools/original_frames_shots.txt` in one game
start and writes them to `build\original-frames\<bug>\` of the main folder; `python
tools/frame_pairs.py` then puts each original frame beside the port's frame of the same name.

## 4. Comparing the port and the original

- **The same camera, time and weather on both sides.** Take both from one shot line. Note the
  differences that remain: the port's `-SaCamera` has no player and does not preload the scene
  (use `noload` on the original's line); the follow camera of a scenario is not the plugin's fixed
  camera. The port's frames showed the HUD in the check of 2026-12-02; add `hud` to the original's
  line, or leave the HUD corners out of the comparison.
- **Look at both frames yourself** and describe what differs: which object, which colour, where
  in the frame. A difference you have not seen in the frames is not evidence.
- **Numbers**: `python tools/frame_diff.py a.png b.png [c.png d.png ...] [--threshold 8]` prints for
  each pair the mean absolute difference (0–255), the largest one, and the share of pixels that
  differ by more than the threshold. Frames must have the same size: take the port at 1280x720
  (scenarios, `port_ab_frames.ps1`; `capture_view.ps1` is 1920x1080) and the original with
  `-Width 1280` (or 1920), with the original at the same aspect ratio (`-Resolution`), or resize
  first.
  Off-screen port frames are not bit-stable (anti-aliasing, streaming), so first diff **two runs
  of the same port binary** at the same shot: that is the noise floor. A change is real only well
  above it.
- **Brightness in one area**: add `--region x0,y0,x1,y1` to `frame_diff.py` (right and bottom
  edges excluded). Compare the original first and the port second. The output adds the signed mean
  RGB and Rec.601 luma changes on the 0–255 scale. For a sun halo, sample a patch outside the bright
  core and a sky patch away from the sun in a separate run. A positive luma change means the port
  is brighter there.
- **A/B of a switch in the port**: `tools\port_ab_frames.ps1 … -Off '<switch>'`, then
  `frame_diff.py <name>-on.png <name>-off.png`. `-Burst N` with `-Region x0,y0,x1,y1` measures
  flicker over N frames (`tools/frame_flicker.py`).
- **Colours over many places**: `tools\colour_survey.ps1 -Original -Port -Package <package> -Label
  before` writes `build\survey\survey-before.html` and `.csv` (mean colour, luma, sharpness per band,
  the difference per channel; docs/notes/colour-survey.ru.md). It opens the original's window
  like `capture_original.ps1`.
- `python tools/frame_pairs.py` makes side-by-side pairs with mean colours under each (for your own
  eyes only: the pairs contain the original's frame).

What counts as evidence in a report or an issue: the shot line (so anyone can retake it), the
package or commit the port frame came from, what you saw in each frame in words, and the numbers
from `frame_diff.py` against the noise floor. "Looks about right" is not evidence; neither is a
conclusion about the original drawn without a frame of the original.

## 5. What is only on the maintainer's machine

| Thing | On the maintainer's machine | For a contributor |
| --- | --- | --- |
| GPU lock (`tools/gpu_lock.ps1`) | Many sessions share one GPU; every run script dot-sources it. | The same scripts take it on your machine too: the lock file lives in your clone's `.git` folder and only orders your own runs and waits while your human plays. Nothing to set up; do not call it separately. |
| Nightly scenario run (`tools\nightly_regression.ps1`, scheduled task at 04:00) | The full serial set every night. | Not for you. Run the scenarios your change touches: `tools\run_scenarios.ps1 -Package <package> -Only '<names>'`, or `-Changed` for what `covers` picks. |
| Build slots (`tools\build_branch.ps1`, `..\sa-unreal-builds\`) | Incremental builds per branch. | Not for you; build in your clone as ONBOARDING.md says. |
| `build\original-frames\` of the main checkout | Where sessions keep the original's frames. | The scripts write there in your clone as well; it stays on your machine. |
| The reference installations (`SA_ORIGINAL_DIR`, `SA_REFERENCE_DIR`) | A clean original with plugins, and a modded one. | Your own separate copy, set up as in section 3. |

Known gaps in the tools (not fixed yet):

- No port option logs the player's position periodically; positions come from the `-SaFps`
  overlay or from logs that happen to print one (section 2). Proposal: a `-SaWhereLog` option.
- Port scripts other than the ones in this guide (`run_one_offscreen.ps1`, `perf_routes.ps1`,
  `run_frame_profile.ps1` and others) pass `-SaContentRoot` but not `-SaGameDir`. With the content
  outside the game folder the exe tables (sounds, animation groups, menus) do not load in their
  runs (`Exe tables:` error in the log). Workaround: `-Extra '"-SaGameDir=<game folder>"'` where the
  script has `-Extra`. Proposal: the same optional `SA_GAME_DIR` parameter these scripts now have.
- `capture_original.ps1` opens a real window; there is no off-screen mode for the original.
- `capture_original.ps1` has no `try`/`finally`: if it is stopped before the end, the game keeps
  running and `<copy>\frame_capture.txt` (which the plugin would act on at the next start),
  `scripts\CheatMenu.asi.off` and the settings backup in `build\userfiles-guard\` stay behind.
  By hand: stop that copy's `gta_sa.exe`, delete `frame_capture.txt`, rename `CheatMenu.asi.off`
  back, and compare the user's `gta_sa.set` with the backup before deleting the backup.
  Proposal: the cleanup in a `finally` block, as `record_original_script.ps1` does.
