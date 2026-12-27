# Vision Inspection Automation - Project Guide

## Project Overview
A machine vision system that manages multiple GigE cameras for real-time control and image capture.

## Tech Stack
- **C++23**, built with CMake 3.25+ and Apple clang on macOS
- **Omron Sentech SDK 2.0.1** (StApi + GenICam), installed at `/Library/Frameworks/SentechSDK.framework`
- **OpenCV 5**, installed with Homebrew
- **spdlog**, downloaded by CMake at the version pinned in `cmake/Spdlog.cmake`
- **GoogleTest**, downloaded by CMake at the version pinned in `cmake/GoogleTest.cmake`

Linux is also configured in `devices/CMakeLists.txt` (SDK located through `STAPI_ROOT_PATH`) but has not been built or tested. Windows is not supported; the code that once handled it stays in the git history (`git log -S_WIN32`).

## Build and Test

Run from the repository root:

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

- The build type is `RelWithDebInfo` unless `-DCMAKE_BUILD_TYPE=<type>` is given
- On a computer without the camera SDK, CMake says so and skips the camera code, its tests and `captureConsole`; everything else is built and tested. `-DWITHOUT_CAMERA_SDK=ON` does the same where the SDK is installed
- `devices/` also builds on its own, with the same commands run from `devices/`; there the build type has no default

The commit gate (format, lint, build, tests) is defined in `.claude/standards/cpp-code-style.md`. For QML files it has two more commands, run in the same place after the same configure command:

```bash
git ls-files -z '*.qml' | xargs -0 -n 1 sh -c 'qmlformat "$0" | diff -q - "$0"'
cmake --build build --target all_qmllint
```

- Whoever writes a QML file first runs `qmlformat -i <paths>` with only the files they changed
- The QML tests save pictures of the window in `build/screenshots/`, to compare with `docs/inspection/mockup.html`

## Workflow

- Integration branch: `master`
- The brief, specification, design and plan stages run on `master`, and their documents are committed there directly; code changes go on a branch and a pull request
- Plan files (`plan/`) are not committed
- The user pushes and opens pull requests; Claude does neither

## Project Structure

```
CMakeLists.txt       # Top-level build
cmake/               # Pinned versions of downloaded libraries
devices/             # C++23 camera and light control (see devices/CLAUDE.md)
├── CMakeLists.txt   # Also builds on its own
├── camera/          # Cameras, image saving
├── light/           # Light controllers, serial port
├── app/             # Console test harness
└── tests/
    ├── unit/        # GoogleTest unit tests
    └── integration/ # GoogleTest tests against a simulated serial device
```

## References

- SDK sample code: `/Library/Frameworks/SentechSDK.framework/Versions/A/Sample/C++`
