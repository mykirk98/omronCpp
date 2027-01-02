# Vision Inspection Automation - Project Guide

## Project Overview
A machine vision system that manages multiple GigE cameras for real-time control and image capture, and VisionInspector, a desktop program that finds defects of parts in images. Its window has two workspaces. The inspection workspace inspects the image files of a folder (dataset mode), or images that it captures with one of the cameras (live mode). The camera workspace shows the video of several cameras at once, changes their settings and captures one image with each of them at the same moment.

## Tech Stack
- **C++23**, built with CMake 3.25+ and Apple clang on macOS
- **Omron Sentech SDK 2.0.1** (StApi + GenICam), installed at `/Library/Frameworks/SentechSDK.framework`
- **OpenCV 5**, installed with Homebrew
- **Qt 6.8 or later** (Qt Quick), installed with Homebrew, for the window of VisionInspector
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
- On a computer without the camera SDK, CMake says so and skips the camera code, its tests and `captureConsole`; everything else is built and tested, and VisionInspector has neither the live mode nor the camera workspace. `-DWITHOUT_CAMERA_SDK=ON` does the same where the SDK is installed
- `devices/` also builds on its own, with the same commands run from `devices/`; there the build type has no default
- The tests that inspect the metal nut of the MVTec AD dataset are skipped unless the environment variable `MVTEC_AD_DIR` names the folder of the dataset

Start VisionInspector:

```bash
open build/visionInspector/app/VisionInspector.app   # macOS
build/visionInspector/app/VisionInspector            # Linux
```

It keeps its settings, references, camera presets, results and logs in `~/Documents/VisionInspector/`, and the captured images in `~/Pictures/SentechExperiments/`. To try it without touching these, start the executable in the bundle (`Contents/MacOS/VisionInspector`) with `HOME` set to another folder, and with `QT_QPA_PLATFORM=offscreen` when no window should open.

VisionInspector looks for real cameras as soon as the live mode is on, and when the camera workspace is opened for the first time. It starts with the mode and the workspace that were used last, so starting it can be enough. macOS lets it find them only when VisionInspector is allowed under System Settings > Privacy & Security > Local Network; an executable started from the terminal of another app, such as VS Code, needs that permission for that app instead. macOS may ask again after a new build, because the program has no proper signature. The tests start the program only in the dataset mode of the inspection workspace, which does not touch the network.

The commit gate (format, lint, build, tests) is defined in `.claude/standards/cpp-code-style.md`. For QML files it has two more commands, run in the same place after the same configure command:

```bash
git ls-files -z '*.qml' | xargs -0 -n 1 sh -c 'qmlformat "$0" | diff -q - "$0"'
cmake --build build --target all_qmllint
```

- Whoever writes a QML file first runs `qmlformat -i <paths>` with only the files they changed
- The QML tests save pictures of the window in `build/screenshots/`, to compare with `docs/inspection/mockup.html` and, for the camera workspace, `docs/camera/mockup.html`

## Workflow

- Integration branch: `master`
- Changes to the program's code, such as new or changed features, go on a branch and a pull request; everything else (planning documents, README, icon) is done and committed on `master` directly
- Plan files (`plan/`) are not committed
- The user pushes and opens pull requests; Claude does neither
- Claude opens issues on GitHub without asking and reports the links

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
visionInspector/     # C++23 inspection program; each folder is one CMake target
├── inspection/      # Judgement and references, calculated with OpenCV
├── usecase/         # What the program does, and the interfaces (`I*.h`) to everything outside it
├── cameraUsecase/   # What the camera workspace does, and the interfaces to everything outside it
├── storage/         # Image, reference, settings, preset and result files
├── system/          # Clock, folders, log file
├── light/           # Virtual light, which sends nothing to any device
├── camera/          # The cameras of devices/ behind the interfaces of cameraUsecase/; built only with the camera SDK
├── screen/          # View models, and the window in QML (qml/)
├── app/             # main.cpp, which puts the parts together
└── tests/
    ├── support/     # Fakes of the interfaces, and drawn test images
    ├── unit/        # GoogleTest unit tests, in the folders of the sources
    └── integration/ # Several parts together: files, the window, the started program
```

## References

- SDK sample code: `/Library/Frameworks/SentechSDK.framework/Versions/A/Sample/C++`
