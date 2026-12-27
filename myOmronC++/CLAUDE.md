# myOmronC++ — C++23 GigE Camera Control Backend

## Purpose
Controls multiple Omron GigE cameras via StApi (Omron camera SDK) and GenICam.
Real-time image capture runs in per-camera threads; frames flow through
`CThreadSafeQueue<FrameData>` into `CImageSaverThreadPool` for async disk writes.

## SDKs & Dependencies
- **Omron StApi SDK** — camera discovery, configuration, frame acquisition
- **GenICam** — generic camera parameter access
- **OpenCV** — image processing

Versions and install locations are listed in the root `CLAUDE.md`.

## Key Classes

A file is named after its class without the `C` prefix: `CLightManager` is in `LightManager.h`.

| Class | Responsibility |
|---|---|
| `CGigEManager` | Top-level coordinator: initializes StApi, discovers cameras, manages `CGigECamera` instances and their threads |
| `CGigECamera` | Wraps a single camera: configures trigger mode, grabs frames |
| `CThreadSafeQueue<T>` | Mutex + condition-variable queue used between capture threads and the saver pool |
| `CImageSaverThreadPool` | Fixed thread pool that dequeues `FrameData` and saves to disk |
| `CLogger` | Dedicated logging thread to avoid blocking hot paths |
| `CImageProcess` | 프레임 정보 출력, 포맷 변환, 다중 포맷 저장 등 이미지 처리 유틸리티 |
| `CNodeMapUtil` | 카메라 노드맵 조회·저장·로드 및 트리거 모드 설정 유틸리티 |
| `CGigEUtil` | GigE Vision IP 주소 업데이트, 하트비트 타임아웃, 디바이스 생성 유틸리티 |
| `CLightManager` + `ILightController` | Factory-pattern light controller abstraction (built, but not used by the camera code yet) |
| `CLightFactory` | 런타임 등록 기반 조명 컨트롤러 싱글톤 팩토리 |
| `CLCP24100SS` / `CLCP100DC` | Concrete light controller implementations |
| `CSerialPort` | Serial line that both light controllers use: opens, configures, writes, and closes itself |
| `CLCP24100SSAdapter` / `CLCP100DCAdapter` | `ILightController` 인터페이스로 감싸는 어댑터 |
| `config.h` | Camera serial→IP/name mapping and GigE Vision protocol constants |
| `path::ExpandHome` (`HomePath.h`) | Replaces a leading `~` in a configured path with the home directory |

## Architecture Notes

**Threading / producer-consumer pattern:**
Each `CGigECamera` runs a capture thread that pushes `FrameData` into `CThreadSafeQueue`.
`CImageSaverThreadPool` workers pop from the queue and write files asynchronously.
`CLogger` has its own dedicated thread so logging never blocks the capture path.

**Save directory:**
`main.cpp` passes `HOME_PC_DIRECTORY` (`config.h`) to `CGigEManager` after `path::ExpandHome`
replaces its leading `~` with the `HOME` environment variable. The SDK creates missing folders when it saves an image.

**Tests without hardware:**
`tests/unit/FakeCamera.h` simulates a camera behind the SDK interfaces, and
`tests/unit/FakeSystem.h` makes `CGigEManager` find it instead of searching the network.
`tests/integration/FakeSerialDevice.h` simulates the serial device of a light controller.
No test looks for real cameras or opens a real port.

**Build targets:**
`main.cpp` is the entry point of the console test harness. Every other source is built
into the `myOmronCore` library, which the app and the tests link.
