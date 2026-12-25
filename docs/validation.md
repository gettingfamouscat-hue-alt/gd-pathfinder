# Test results

The in-game runs used Geometry Dash 2.2091 and Geode 6.1.0 on Windows x64, with 240 physics ticks per second. The test profile loaded DaPath without other mods. The solver worked from the active layout without a saved solution or a route written for that level.

These tests cover a handful of layouts. Neither the original Open Window nor the original TON 618 has a verified clear here.

## Swift clicks and search time in v1.0.6

Silent DeathCorridor (153966232) uses two players. On the tested layout, both players pressed at tick 137 and released at tick 327. There was no new press at the first blue orb. Starting the search from scratch reproduced this opening, then hit a later obstacle at tick 3,932. A separate run verified an existing complete replay against the same layout. It reached 100% at tick 29,028. All 1,301 P1 events and 1,333 P2 events matched the original export.

In a single-player ship course, three runs pressed at tick 178 and released either immediately, at 0.001 of that tick, or halfway through it. All three cleared. The state before the press matched. At tick 184 the heights were 217.723434, 217.723450 and 217.835022 respectively. The game can round away small differences. More precise input times do not guarantee a different collision outcome.

In a separate Stereo Madness benchmark, each solver used eight threads, the same level dump and inputs, and a first search cap of 125. Four alternating runs in the order new, old, old, new took 10.71, 11.73, 12.37 and 11.80 seconds. All four plans were byte-identical. The averages were 11.26 seconds for v1.0.6 and 12.05 for v1.0.5. These measurements cover planning only. Timing varies with system load.

## Ship timing in v1.0.5

Both versions cleared Stereo Madness from a fresh click on **Pathfind**. The exported replays contained 52 ship presses in v1.0.4 and 23 in v1.0.5. The first ship section went from 30 to 12 presses and the second from 22 to 11. Across all modes the count went from 140 to 111. Playing the 222 events from the v1.0.5 export in a new game session completed the level without a death.

In the first ten seconds of ship flight, the median half-second height range went from 27.3 to 59.5 level units. These heights come from the solver trace. The inputs in that interval matched the exported replay in each run. The measurement uses 120-tick windows starting every 30 ticks.

Two in-game courses tested the last glide before the exit portal. On the wide course, ship presses fell from 10 to 4. In the tighter passage they fell from 7 to 6. Both new routes cleared after dropping the final lift.

In the physics model, four courses used the same entrance and exit with different amounts of clearance. The counts include only presses during ship flight. Each plan survived a separate replay. The search used Natural timing, a cap of 125 and an input grid of 10 ticks.

| Gap in level units | v1.0.4 | v1.0.5 plan | After testing the last glide |
| ---: | ---: | ---: | ---: |
| 220 | 10 | 5 | 4 |
| 110 | 9 | 6 | 5 |
| 52 | 96 | 15 | 15 |
| 38 | 152 | 13 | 13 |

The last column tests removing the final lift. Both narrow courses hit the lower wall without it, so they kept the original plan. On the widest course, the median vertical distance between the highest and lowest points in half a second rose from 28.6 to 59.1 units before the exit edit. This measures how much room the ship uses as it rises and falls.

The ship checks in `tests/classic.py` cover the 220, 52 and 38 unit gaps before the exit edit. The in-game solver tests proposed changes from the start and keeps the original route as a fallback.

## Play and Pathfind in v1.0.4

The automated tests opened Stereo Madness, a local test level on the downloaded-level screen and an editor level. For each Play test, the setup put a pending Solve request on the same level to simulate an interrupted launch. All three levels initialized with the bot inactive. Clicking Pathfind on each screen started a solver session for the selected level.

These checks cover level entry. They stop once the solver starts and leave the rest of the run untested.

## Wave timing in v1.0.3

With **Natural timing** on, the wave can drift off center for several ticks before turning becomes the cheaper option. In both single-threaded and parallel searches, the solver applies the input before comparing the cost of equivalent wave states. It can still turn on consecutive physics ticks in tight passages.

Each column counts turns over the same 500 units of a test course. Presses and releases both count, so the numbers measure direction changes. Every v1.0.3 plan reached the goal when the model replayed its inputs from scratch with the search's portal constraint removed.

| Channel width | v1.0.2 | v1.0.3 search | v1.0.3 after replay checks |
| ---: | ---: | ---: | ---: |
| 12 | 137 | 40 | 40 |
| 16 | 88 | 26 | 26 |
| 24 | 86 | 25 | 23 |
| 32 | 80 | 26 | 22 |
| 48 | 65 | 16 | 12 |
| 60 | 11 | 8 | 8 |
| 100 | 9 | 8 | 8 |
| 200 | 4 | 2 | 2 |

`tests/classic.py` covers widths 12, 32, 48 and 200. The Burst test checks that one hold can clear a wave obstacle, that repeated failures unlock faster turns and that a click burst stops when the player leaves wave mode. Existing replays keep their original inputs.

### VSC

Both standalone searches stopped at tick 3,821 on a local copy of VSC. They used the same captured layout files, without the temporary in-game group recording.

Over that stretch, the wave turned 481 times in v1.0.2 and 255 times in v1.0.3. The first two edits fell short. The third made it back to tick 3,821 with 243 turns. The median gap between turns grew from four ticks to eleven. Neither simulation cleared VSC.

## Route comparison and retries in v1.0.2

### Automated tests

- At a **fork**, the wrong turn kills the player 480 ticks later. The other route scores worse at first and needs two more corrections to finish. Both the single-button and platformer searches recover.
- In the **portal test**, the solver rewinds past the first missed mode change. A retry can skip an optional second gate, rule out a lane for one attempt and keep the locked portion of the route. The test also covers gaps in the recording, teleports and reverse movement.
- **Burst** starts with ordinary inputs. After repeated failures it sends exactly 900 presses over 30 ticks at 7,200 CPS, then stops the burst. Separate tests cover 10,000 CPS and GDR2 input order.
- The **scheduler test** checks the 15× target at both update rates across eight refresh rates from 20 to 1,000 Hz. It covers fractional time, a pause and a long frame. Actual speed still depends on CPU and rendering time.
- The **route selection test** ranks three different edits alongside the original. It checks GDR2 round trips, two-player input order and whether the solver can fall back to an essential short tap.

### Physics model checks

The release build cleared both spike layouts and both wave corridors in `tests/classic.py`. All four plans passed a separate model replay. Both wave courses start with a ship section. Over 500 units, the wave turned 137 times in the 12-unit channel and four times in the 200-unit channel. Some turns in the narrow passage came less than ten ticks apart, closer than the usual search interval.

On Stereo Madness, each simulated route spent 6,503 ticks in ship mode. The old route had 1,424 ticks with absolute vertical velocity below 0.0001. The new route had 50, with a median of 60 ticks between input changes. The model replayed the new route to its target without dying.

In one recorded dead end, the ship was on the ceiling at tick 5,805. Using the recorded positions, the solver picked tick 3,520 for a retry and temporarily required two mode changes. The simulation passed both portals, got past the wall as a wave and continued as a cube until the test ended at tick 6,005. A separate search from spawn reached the UFO portal and stopped at tick 4,462 on the same layout. This test demonstrates a local recovery only.

## Pathfind button in v1.0.1

The tests activated each button programmatically in the game. The main-level shortcut cleared Stereo Madness and matched the verified 118-press replay byte for byte. The buttons on the downloaded-level screen, editor level screen and Solve menu each cleared a custom 20-unit mini-wave tunnel and wrote a 130-event GDR2 file. Game records stayed unchanged in all four runs. Button overlap with other mods remains untested.

## Stereo Madness before v1.0.2

| Measurement | Original search | Natural timing |
| --- | ---: | ---: |
| First three press ticks | 381, 734, 1097 | 348, 712, 1067 |
| Presses before the finish | 791 | 118 |
| Median hold in ticks | 2 | 24 |
| Shortest hold in ticks | 1 | 18 |
| Shortest gap in ticks | 1 | 30 |
| Holds of one or two ticks | 508 | 0 |
| Search time on this machine | 4.6 s | 4.4 s |

The first press came 33 ticks (137.5 ms) earlier. Press counts come from the export because the model can predict inputs past the actual finish. Search times exclude game startup and verification.

The first plan reached 100% in the game. Every exported event matched the inputs sent before the finish. The [GDReplayFormat reader](https://github.com/maxnut/GDReplayFormat/tree/gdr2) decoded and re-encoded the file byte for byte. A fresh game process played the decoded inputs to 100% at tick 20,328. Achievements, stats and the level record stayed unchanged.

### Timing checks

Six more runs cleared in the game. Two shifted the first jump four ticks earlier or later, and two shifted the first three jumps together by the same amount. Those four runs moved the releases along with the presses. The last two shifted just the final cube press before the second ship section by one tick each way.

In the model, all 87 cube presses worked at least one tick earlier or later. Of those, 85 worked in both directions and two in just one. To repeat the check, run `tests/robustness.py` with `--press-only`. It shifts each press one tick each way while keeping every other event fixed, including the release. The result applies to this route in the model. The test doesn't cover every ship input or find the widest possible timing window.

## Other checks

- A custom mini-wave tunnel with a 30-unit gap and a solid barrier above it took 73 events. Narrowing the gap to 20 units triggered local retries with finer timing. That run took 130 events, with one gap of one tick and 119 gaps of six ticks. Both routes reached 100% in the game and again in playback.
- On two small spike layouts the player died without input. The solver moved the first jumps from tick 115 to 82 and from tick 41 to 29. Both plans survived independent model replay.
- Three test gates require single-tick taps. A separate burst counter test requires exactly 10,000 presses per simulated second. The player can't move between presses on the same tick.
- An earlier build cleared a Burst obstacle and reached a platformer end trigger. On a blocked layout it used all six test attempts and exported no replay.
