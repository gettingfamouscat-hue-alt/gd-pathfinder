# DaPath

[Download DaPath and view the installation guide](https://getdapath.vercel.app/)

DaPath finds routes through Geometry Dash levels and saves successful runs as `.gdr2` replays. The release supports **Geometry Dash 2.2091** with **Geode 6.1** on Windows x64 and Apple Silicon Macs (M1 or newer, macOS 13.3+).

## First run

1. Quit Geometry Dash and download [damia.dapath.geode](https://github.com/gettingfamouscat-hue-alt/gd-pathfinder/releases/latest/download/damia.dapath.geode). Both platforms use the same file. Keep the package zipped and replace any older copy.
   - **Mac** — In Steam, browse Geometry Dash's local files. In Finder, right-click `Geometry Dash.app` and choose **Show Package Contents**. Copy the file into `Contents/geode/mods`. Start the game in native Apple Silicon mode. Intel Macs and Rosetta are unsupported.
   - **Windows** — Copy the file into `Geometry Dash\geode\mods`.
2. Open a level. Click **Play** to play it yourself or the blue **Pathfind** button to start a search. On main levels, Pathfind sits at the top. On downloaded and editor levels, it's next to the back arrow.
3. After a clear, **Shift-click Pathfind** to watch the replay. **Command-click Pathfind** on Mac or **Ctrl-click Pathfind** on Windows opens the replay folder.

Clicking or holding **Play** always goes straight to the game's normal level launch. Geometry Dash may still ask about missing songs or high object counts.

Start outside practice mode with other bots and noclip turned off. If you have GD Solver installed separately, disable it first. Both mods hook the same game functions.

On forward sections, DaPath checks for skipped mode portals and routes far above or below the obstacles. A flagged route stays blocked even if the search runs out of attempts. These checks use the level layout. They can miss a hidden shortcut or reject a valid alternate route. They leave ambiguous portal choices, teleports, reversed or rotated movement, dual gameplay and platformer levels to the game.

The Pathfind bar estimates progress across the whole search. It keeps its furthest point through retries and reaches 100% only when the game confirms a clear.

### FPS, TPS and input settings

Pathfind reads the frame interval and physics rate when you start a run. It leaves your FPS cap, VSync, Click Between Frames (CBF), Click Between Steps (CBS) and Click on Steps settings alone. Leave **Bypass FPS** and **Bypass TPS** at zero for automatic detection. If another mod hides its target, enter that rate in the matching DaPath field. These fields only tell DaPath how to time a run.

On Mac, DaPath reads the frame interval and CBF settings. Other physics overrides need a matching **Bypass TPS** value if they change the standard 240 TPS. Restart Pathfind after changing timing. The Geode log shows the selected rates on the `timing:` line. Play a saved route with the same timing settings. With CBF Physics Bypass, trials use real frame times and skip the accelerated loop and automatic single-step section search. The classic model is tuned for 240 TPS, so other rates can require more attempts or fail to solve.

The playfield can go dark while DaPath works. **F5** toggles rendering during a classic solve. **F2** pauses or resumes, and **F9** returns to the level screen. On Mac keyboards, hold **Fn** if the keys control brightness or media.

## Picking a mode

Open DaPath's settings in Geode to choose a **Pathfind mode**, turn on **Collect coins** or change **Resume unfinished routes**. Turn off resume before clicking **Pathfind** to start a fresh search. These settings only apply to the blue button.

- **Solve** is the usual starting point for classic levels. It predicts a route, runs it in the game and revisits the parts that failed. You can ask it to collect coins.
- **Burst** tries short input changes in the game. If it keeps dying in the same spot, it can try a burst of clicks around that obstacle.
- **Platformer** levels use experimental steering in either mode. The player can jump and backtrack, but mazes, switches and long waits can still cause trouble.

For a tight classic level, leave **Section search** on and **Avoid glitches** off. If a shortcut leads to a dead end, Solve can rewind to a missed portal or try another lane. Burst can also go back to an earlier fork.

## Timing

**Natural timing** is on by default. The cube aims for jumps with room to land. The ship lets a rise or glide develop before tapping again. The wave holds longer diagonals when there's space. Both flight modes can still make single-tick corrections in a narrow gap.

On a fresh single-player solve, DaPath can try coasting through a ship exit or combining short wave taps. It tests these changes in the game and keeps the original inputs in case the edited route clips a corner. The solver compares a limited number of alternatives, so a clear can still contain unnecessary inputs.

**Fast search** lets trials run as fast as the per-frame time budget allows. Turn it off for the 15× limit. With Fast search and Resume enabled, Solve checks a previous clear for the same layout and settings before working on a shorter partial route. Turn off Resume for a fresh search. Replays still play at 1×.

On a failed jump, Solve can try keeping the button held across the landing or skipping a press near an orb. **Swift clicks** lets Solve and Burst try a press and release in the same tick. A single player can also release partway through an update, as early as 0.001 of a physics tick. Use DaPath to play these files. Other bots may treat both edges as simultaneous.

Burst defaults to 1,500 attempts and a maximum of 10,000 presses per second. Set **Maximum burst CPS** to zero to disable counter bursts. Counter presses can share a tick without advancing the icon between them. See [replay timing](docs/format.md) for details.

## Replay files

- **Mac** — `~/Library/Application Support/GeometryDash/geode/mods/damia.dapath/replays`
- **Windows** — `%LOCALAPPDATA%\GeometryDash\geode\mods\damia.dapath\replays`

A file might be called `DaPath-My-Level-12345.gdr2`. A second clear gets a numbered suffix. Changing the settings leaves existing files alone, so start a fresh solve to get a different route.

DaPath marks automated runs as tool-assisted and blocks game records. It only exports standalone runs that clear from the beginning. Partial searches, checkpoint-only clears, multi-attempt routes and player takeovers stay out of the replay folder.

If a replay goes out of sync, check the level revision, physics rate and other mods first. Random triggers and some two-player mechanics can also change the outcome. An editor level without a stable ID may lose its link to an older plan.

## Building from source

### Apple Silicon

Use a native arm64 shell with Xcode command line tools, Git, Python 3, CMake 3.25+ and Ninja. Run `bash scripts/build-mac.sh`. The script fetches the pinned SDK, bindings and CLI, runs the tests and verifies the architecture and signature of the library in `build-mac/damia.dapath.geode`. This local build contains only the Mac library.

### Windows

Use PowerShell 7.3 or newer with Git, CMake 3.25+, the Visual Studio 2022 C++ build tools and the Windows SDK. Install Python to include the course tests.

```powershell
./build.ps1
```

The script downloads pinned dependencies into `build-tools`, applies a local Geode header fix for MSVC 19.44 and runs the tests. It leaves `damia.dapath.geode` in the project folder. Copy it into Geode when you're ready to use it.

To test the solver without installing GD or Geode, run these commands in a developer shell with Ninja and Python available.

```powershell
cmake -S . -B build-test -G Ninja -DCMAKE_BUILD_TYPE=Release -DDAPATH_GAME=OFF
cmake --build build-test --parallel 2
ctest --test-dir build-test --output-on-failure
python tests/classic.py build-test/dp/leveldp.exe
```

To check a recorded cube route, run `python tests/robustness.py PATH_TO_LEVELDP SESSION_DIRECTORY PLAN_TXT`. It shifts one jump at a time by a tick in either direction and leaves the original file alone. See [test results](docs/validation.md) for the measurements and their limits.

## Credits

DaPath builds on [GD Solver v0.10.0](https://github.com/gdsolver/gdsolver/tree/b177d75a490464850a6792c65dbff9295ed60974), including its classic physics model, search, game hooks and record protection. The upstream self-updater is disabled. The replay format follows [GDReplayFormat](https://github.com/maxnut/GDReplayFormat/tree/gdr2).

[MIT license](LICENSE)
