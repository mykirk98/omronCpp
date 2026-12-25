# Vision Inspection Automation - Project Guide


## Project Overview
A Machine VIsion system that manages multiple GigE cameras for real-time control and image capture.

## Tech Stack
- **C++**: C++23, MSVC v145 (VS 2022), OpenCV 4.12.0, Omron StApi SDK (via `STAPI_ROOT_PATH`)

## Development Principles

Follow @docs/tdd_principles.md for TDD and Tidy First workflow.
When I say "go", follow the plan.md workflow defined in that document.

## Build Commands

**Full solution (Visual Studio / MSBuild):**
```bash
msbuild CameraArchitecture.sln /p:Configuration=Debug /p:Platform=x64
msbuild CameraArchitecture.sln /p:Configuration=Release /p:Platform=x64
```

**C++ project** requires Visual Studio 2022 with MSVC v145. External dependencies must be installed and environment variables set:
- `STAPI_ROOT_PATH` — Omron StApi SDK root (headers + libs)
- OpenCV 4.12.0 installed at `C:\opencv\`

## Project Structure

```
CameraArchitecture.sln
├── myOmronC++/          # C++23 backend — GigE camera control (see myOmronC++/CLAUDE.md)
```
sample code directory : /Library/Frameworks/SentechSDK.framework/Versions/A/Sample/C++