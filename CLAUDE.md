# Vision Inspection Automation - Project Guide

## Project Overview
A machine vision system that manages multiple GigE cameras for real-time control and image capture.

## Tech Stack
- **C++23**, built with CMake 3.25+ and Apple clang on macOS
- **Omron Sentech SDK 2.0.1** (StApi + GenICam), installed at `/Library/Frameworks/SentechSDK.framework`
- **OpenCV 5**, installed with Homebrew
- **GoogleTest**, downloaded by CMake at the version pinned in `devices/CMakeLists.txt`

Linux is also configured in `CMakeLists.txt` (SDK located through `STAPI_ROOT_PATH`) but has not been built or tested. Windows is not supported; the code that once handled it stays in the git history (`git log -S_WIN32`).

## Build and Test

Run from `devices/`:

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The commit gate (format, lint, build, tests) is defined in `.claude/standards/cpp-code-style.md`.

## Workflow

- Integration branch: `master`
- The brief, specification, design and plan stages run on `master`, and their documents are committed there directly; code changes go on a branch and a pull request
- Plan files (`plan/`) are not committed
- The user pushes and opens pull requests; Claude does neither

## Project Structure

```
devices/             # C++23 camera and light control (see devices/CLAUDE.md)
├── CMakeLists.txt
├── camera/          # Cameras, image saving, logging
├── light/           # Light controllers, serial port
├── app/             # Console test harness
└── tests/
    ├── unit/        # GoogleTest unit tests
    └── integration/ # GoogleTest tests against a simulated serial device
```

## References

- SDK sample code: `/Library/Frameworks/SentechSDK.framework/Versions/A/Sample/C++`
