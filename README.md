# Oink! Atari 2600 Recomp

This repository contains generated native C++ game blocks and a standalone SDL3 launcher. It does not require Atari 2600 Recomp to be installed at runtime.

## Your game dump is required

The original cartridge data is **not** included in this repository or its release binaries. On first launch, the launcher opens a full-window setup screen and asks you to select your own legally obtained raw Oink! (USA) Atari 2600 dump.

Accepted file extensions: \`.a26\`, \`.bin\`, or \`.rom\`.

The selected file must be exactly 4,096 bytes and match this build's expected SHA-256:

\`\`\`
16c0c373238d0886c442a713f61883e1bbaf00769d190bf42c33f229c08695d6
\`\`\`

This is a title-specific native recompilation, not a general-purpose emulator. Its generated native blocks are tied to that exact ROM revision, so another game or revision cannot be substituted. The selected file path is saved in local launcher preferences so you normally only need to choose it once.

## Gameplay and controls

Oink! uses the left joystick port for Player 1. Defaults:
- Move: arrow keys or the left stick / D-pad.
- Fire / grab: Space or the first button on an unmapped raw controller.
- The on-screen RESET button (or F2 while playing): performs a full game restart, including a fresh Atari power-on reset.
- The on-screen MODE button (or Tab while playing): pulses the Atari SELECT switch to cycle game modes.
- Press Escape while playing to pause and open the launcher/settings screen; choose RESUME GAME to return. During gameplay, only RESET and MODE remain visible.

**Starting a round:** START GAME boots the cartridge first, then presses the Atari
console RESET switch after the ROM has had time to initialize. Wait for the Pig
to walk to the center of its house, then move the joystick to bring out the Wolf
and start the auction. Press the fire button to grab an object; release it to
drop the object as a patch. RESET/F2 restart the emulated Atari from its power-on
state; MODE/Tab sends the console SELECT input.

Both Atari difficulty switches default to B, which is the game's standard setting. They can be changed from the launcher's Controls tab.

The launcher supports SDL gamepads and also falls back to raw SDL joystick devices when a controller has no SDL gamepad mapping. SDL3 owns device discovery and snapshots; `recomp-input-core` owns source selection, binding policy, sampling, and reconnect identity. The in-game input diagnostics separate the host action state from the values actually read by the Atari game.

## Launcher features

- Full-window pre-game setup, dump validation and settings.
- Keyboard and SDL gamepad remapping.
- Raw joystick fallback for controllers without SDL mappings.
- Four analog paddle axes plus keyboard paddle controls.
- 4:3 picture presentation with optional integer scaling, smooth filtering, scanlines, and fullscreen.
- Audio mute and volume controls.
- Pause, resume, hardware reset, select mode, and return-to-launcher controls.

## Build

Requirements: CMake 3.24+, a C++20 compiler, and Git. SDL3 is fetched at a pinned version when a suitable system package is unavailable.

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release --parallel
    ctest --test-dir build -C Release --output-on-failure

Run the generated game-launcher executable (or app bundle on macOS).

## Provenance and distribution

- ROM SHA-256 expected by this native build: \`16c0c373238d0886c442a713f61883e1bbaf00769d190bf42c33f229c08695d6\`.
- No raw ROM bytes are distributed or embedded in the generated data source.

Only distribute copyrighted generated code when you hold the necessary rights.
