# DEAD AIR — The Greywater Tapes

A 2D side-view pixel-art **psychological horror** game for Android, in 20 chapters.

Greywater, 1989. Detective Elias Marr starts receiving cassette tapes from a serial killer the papers call
**THE ARCHIVIST**. Each tape leads to a murder staged in a more horrifying way than the last, and every tape
points back to the night his little sister drowned at Lake Wren in 1971. That's the night Elias has spent 18 years
in therapy trying not to remember.

## Features
- **20 chapters** with their own story, locations, cutscenes and two endings
- **Cutscenes**: letterboxed "VHS playback" scenes with timecode, all dialogue written (no voice acting)
- **Puzzles**: radio tuning, keypads, safe dials, breaker/relay panels (some timed), symbol sequences
- **Horror mechanics**: chases (run for a door or hide in a wardrobe), stealth patrols, flashlight-only rooms
- **Analog look**: 320×180 pixel art, scanlines, tape noise, tracking glitches, chromatic bleed, vignette
- **Original soundtrack**: generative score (piano, music box, drones, chase pulse) synthesized live with WebAudio
  and run through a "worn tape" chain (wow/flutter, hiss). No audio files.
- **Touch controls**: D-pad + A/B + pause, with procedurally generated dark rust/bakelite textures
- Auto-saves at each chapter; chapter select; "rewind tape" checkpoint when you die
- Tiny: all art and music are procedural, so the APK is a few MB (well under 70 MB)

## Controls
| Input | Action |
|---|---|
| D-pad ◀ ▶ | Walk |
| D-pad ▲ | Enter doors / hide in wardrobes and lockers |
| A | Examine, talk, use, advance text |
| B (hold) | Run. In puzzles: back |
| II / Android Back | Pause menu (evidence, objective, music, restart room) |

Keyboard (browser testing): arrows/WASD, Z/Enter = A, X/Shift = B, Esc = pause.

## Building the APK
The APK is built automatically by GitHub Actions (`.github/workflows/build-apk.yml`) on every push.
Open the repo's **Actions** tab, pick the latest "Build Android APK" run, and download the **DeadAir-apk** artifact.

Locally (needs the Android SDK, JDK 17):
```
./gradlew assembleRelease
# -> app/build/outputs/apk/release/app-release.apk
```
The release build is signed with the debug key so it installs directly. Use your own keystore for the Play Store.

## Playing in a browser
Open `app/src/main/assets/www/index.html` in any modern browser.

## Project layout
```
app/src/main/java/com/deadair/game/MainActivity.java   fullscreen WebView host (landscape, immersive)
app/src/main/assets/www/
  index.html, style.css      page + on-screen controls
  js/textures.js             procedural control textures
  js/audio.js                synthesized soundtrack and SFX
  js/art.js                  pixel art: characters, props, rooms, cutscene shots
  js/engine.js               rendering, lighting, VHS FX, input, scripting, puzzles, menus
  js/story1.js, story2.js    the 20 chapters (data-driven rooms and scripts)
```
