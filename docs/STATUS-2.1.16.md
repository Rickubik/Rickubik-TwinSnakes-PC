# 2.1.16: where the work stands

**2.1.16 is not released.** This branch is its source, still being worked on. The version to play is the
[latest release](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/releases/latest). State of 30 December 2026.

"Checked in the game" means on one Windows 11 PC and on Linux on that same PC. Nothing here was checked on a ROG Ally,
a Steam Deck or an Android device.

## Checked in the game

| What | Windows | Linux |
|---|---|---|
| MODS > GAME no longer closes the game with the 3D box installed | the four editions | not affected |
| Cameras' view and claymores' marks | the four editions | not checked |
| The DARPA chief's scene with the Spanish dub (issue #20) | Europe, 100 seconds of it | Europe, all of it |
| Aiming while lying down, with the view's button held | not checked in play | the four editions |
| Crouched beside a wall | the four editions | the four editions, at 30 FPS |
| Pickup and inventory sounds, the clean briefing | the four editions | the four editions, at 30 FPS |
| A call within a cutscene | not checked | the four editions, at 30 FPS |

## Still open

- The colours of the cameras' view and of the throw guide were not measured on the screen. The claymores' were.
- The rows marked "not checked" above, and the gyro.
- Nine Codec calls of the Spanish dub end early.
- Issues #17 and #19. Issues #15, #16 and #20 stay open until someone confirms them on the device they came from.
- How the items are shown higher and with a glow may still change.
- The tests `damaged-states`, `framegen` and `upscaler` were not run on the PC the work is done on: it lacks xxHash and
  Dawn. They pass on GitHub's.
- The installers and packages of 2.1.16 are not made: they wait for the two new packs of PlayStation sound to be on the
  server, and for an update from 2.1.15 to be tested with them.
