# GDR2 export and timing

Play the replay at the same physics tick rate (TPS) the solver used. Each
frame counts one physics tick, starting at zero. Editing the rate in the file
header changes when the inputs play. DaPath records button events without
position corrections, so a change in the level, random state, physics settings
or how a bot handles inputs can throw off the rest of the run.

## Swift clicks

A press and release can share the same tick. During a single-player trial
DaPath can also split the player update at a release. At 240 ticks per second,
0.001 of a tick represents about 4.17 microseconds of game time. Only the
player update splits. Level triggers and collision checks still run on the
usual game clock. Two-player and platformer searches use whole ticks.

The file's frame rate is the run's physics rate. Each pair of CBS half steps
counts as one tick. CBF Physics Bypass uses a nominal rate based on its mode
and the frame interval. Variations in live frame times can affect playback.
Files with fractional releases use the
optional GDR2 input extension `dapath.subframe.v1`. Each input payload is a
length-prefixed unsigned varint giving an offset from 0 to 999 thousandths
of its tick. Ordinary replays omit the extension. A player that skips the
extension sees both edges on the same tick and may miss the intended timing.
Use Shift-click Pathfind to watch the replay in DaPath.

## How 10,000 CPS fits into 240 ticks

At 240 TPS, a steady 10,000 clicks per second takes 41 or 42 presses per tick,
plus releases. A press and release on the same tick stay in order. Both can
reach touch triggers, but the icon can't move between them. To give each
press and release its own tick, you'd have to simulate the run at 20,000 TPS
or higher.

## File layout

DaPath follows [GDReplayFormat v2 at a55d2bf](https://github.com/maxnut/GDReplayFormat/blob/a55d2bf7db6302499d5c26e7e228eefd6a8636dd/include/gdr/gdr.hpp).
The game version field holds `22091` for Geometry Dash 2.2091. The
[reference byte stream](https://github.com/maxnut/GDReplayFormat/blob/a55d2bf7db6302499d5c26e7e228eefd6a8636dd/include/gdr/binarystream.hpp)
prefixes strings with their length and uses unsigned LEB128 for integers.
Duration in seconds and tick rate are big-endian floating-point values.

Like libGDR, DaPath writes events in groups by player. On read, it puts them
back in time order, with player one first on ties.
[Eclipse 1.10.2 for Geometry Dash 2.2091](https://git.eclipse.menu/EclipseMenu/EclipseMenu/src/commit/439315c7c5514dcd5970c083d447fa282459f660/src/hacks/Bot/Bot.cpp#L504-L551)
processes events up to the tick given by the game's progress counter divided
by two.

## Codec checks

The `gdr2` test compares exports byte for byte with libGDR output. It covers
same-tick inputs, two players, platformer buttons, a 10,000 CPS stream,
invalid files and safe replacement of an existing export.

To test directly against libGDR, compile `tests/gdr2.cpp` as C++23 with
`DAPATH_TEST_LIBGDR` defined. Add the `include` directories from both DaPath
and libGDR to the compiler's include path. The test imports each valid export
into libGDR and checks that re-exporting gives the same bytes. To verify a
level clear, play the file in the game.
