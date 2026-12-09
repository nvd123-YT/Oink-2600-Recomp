# Oink! Atari 2600 Recomp

This repository contains generated native C++ game blocks and a standalone SDL3 launcher. It does not require Atari 2600 Recomp to be installed at runtime.

## Your game dump is required

The original cartridge data is **not** included in this repository or its release binaries. On first launch, the launcher opens a setup screen and asks you to select your own legally obtained raw Oink! (USA) Atari 2600 dump.

Accepted file extensions: \`.a26\`, \`.bin\`, or \`.rom\`.

The selected file must be exactly 4,096 bytes and match this build's expected SHA-256:

\`\`\`
16c0c373238d0886c442a713f61883e1bbaf00769d190bf42c33f229c08695d6
\`\`\`

This is a title-specific native recompilation, not a general-purpose emulator. Its generated native blocks are tied to that exact ROM revision, so another game or revision cannot be substituted. The selected file path is saved in local launcher preferences so you normally only need to choose it once.

## Launcher features

- Pre-game setup screen with required dump selection and validation.
- Keyboard and SDL gamepad remapping.
- Four analog paddle axes plus keyboard paddle controls.
- 4:3 corrected picture presentation with optional integer scaling, smooth filtering, scanlines, and fullscreen.
- Audio mute and volume controls.
- Pause, resume, reset, and return-to-launcher controls.

Default keyboard controls:
- Joystick 1: arrow keys + Space.
- Joystick 2: WASD + F.
- Paddles: J/L, I/K, keypad 4/6, and keypad 8/2.
- F2 resets; F11 toggles fullscreen; Escape returns to the launcher.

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
