# Oink-USA--Recomp (Native Recompilation)

This repository contains generated native C++ blocks and a standalone SDL3 game launcher. It does not require Atari 2600 Recomp to be installed at runtime.

## Build

Requirements: CMake 3.24+, C++20 compiler and Git. SDL3 is fetched at a pinned version when a suitable system package is unavailable.

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release --parallel
    ctest --test-dir build -C Release --output-on-failure

Run the generated game-launcher executable (or app bundle on macOS).

## Default controls

- Joystick 1: arrow keys + Space; joystick 2: WASD + F.
- Joystick buttons and keyboard keys are remappable in Options (Escape).
- Paddles: default keyboard J/L, I/K, keypad 4/6 and 8/2; four gamepad axes are independently mappable.
- F2 resets; F11 toggles fullscreen; Options includes display scaling, filtering, scanlines and audio volume.

## Provenance

- ROM SHA-256: 16c0c373238d0886c442a713f61883e1bbaf00769d190bf42c33f229c08695d6
- The original ROM file is not included; read-only cartridge data is embedded as generated C++.

## Distribution notice

Generated native code and embedded cartridge data can be derived from copyrighted games. Only publish this repository when you hold the necessary distribution rights.
