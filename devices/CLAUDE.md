# devices — C++23 Camera and Light Control

## Purpose
Controls multiple Omron GigE cameras via StApi (Omron camera SDK) and GenICam.
Real-time image capture runs in per-camera threads; frames flow through
`CThreadSafeQueue<FrameData>` into `CImageSaverThreadPool` for async disk writes.

## SDKs & Dependencies
- **Omron StApi SDK** — camera discovery, configuration, frame acquisition
- **GenICam** — generic camera parameter access
- **OpenCV** — image processing
- **spdlog** — logging of the camera code

Versions and install locations are listed in the root `CLAUDE.md`.

## Folders

| Folder | Built into | Holds |
|---|---|---|
| `camera/` | library `deviceCamera` | Cameras and image saving; needs the SDK, OpenCV and spdlog |
| `light/` | library `deviceLight` | Light controllers and their serial port; needs neither the SDK, OpenCV nor spdlog |
| `app/` | program `captureConsole` | Console test harness |
| `tests/unit/`, `tests/integration/` | `unit_tests`, `integration_tests` | Tests, in the same folders as the code they test |

A folder is the only include path of its library, so the light code cannot include the camera code.

Without the SDK, or with `-DWITHOUT_CAMERA_SDK=ON`, `deviceCamera` and `captureConsole` are not built, and `unit_tests` holds only the tests of `light/` and `app/`.

## Key Classes

A file is named after its class without the `C` prefix: `CLightManager` is in `LightManager.h`.

| Class | Responsibility |
|---|---|
| `CGigEManager` | Top-level coordinator: initializes StApi, discovers cameras, manages `CGigECamera` instances and their threads |
| `CGigECamera` | Wraps a single camera: `Initialize` connects and makes it wait for software triggers, `Connect` leaves the trigger alone; hands frames to the queue or to a function |
| `CCameraHub` | Runs the SDK for all cameras of the program: `Find` lists the cameras of every network, with the ports (network adapters) that found them and whether another program uses them, `Open` connects to one by its serial number, and `SendSignals` makes the cameras that wait for a signal capture together, with one signal for each port. Any thread may call them. Must outlive its connections. For code outside `devices/`, so its headers include none of the SDK |
| `net::ReadLinkSpeed` (`LinkSpeed.h`) | Asks macOS how fast the network adapter with an address is, and sends nothing to the network |
| `CCameraConnection` | One camera that `CCameraHub::Open` connected to, with none of its settings changed but the IP address. `Start` makes it capture continuously, handing every image to a function, on request, one image for each `Trigger`, or on a signal, one image for each `SendSignals` of the hub to its port. Also reads and writes exposure time, gain, frame rate and white balance (`CameraValue.h`), reads the trigger and puts it back, with the keys of a signal when told to, makes the camera match its clock to those of others and names the clock that it follows, and tells how many images got lost on their way. Images come as `GrabbedFrame` with a `cv::Mat`. When the camera does not answer, which the SDK reports as a communication error (`GC_ERR_IO`) or a timeout, the functions that read or write a value, the white balance, the trigger or the clock, and `Trigger`, fail with `TimedOut` within a second. Also for code outside `devices/`, without the SDK in its headers |
| `CThreadSafeQueue<T>` | Mutex + condition-variable queue used between capture threads and the saver pool |
| `CImageSaverThreadPool` | Fixed thread pool that dequeues `FrameData` and saves to disk |
| `CImageProcess` | 프레임 정보 출력, 포맷 변환, 다중 포맷 저장 등 이미지 처리 유틸리티 |
| `CNodeMapUtil` | 카메라 노드맵 조회·저장·로드 및 트리거 모드 설정 유틸리티 |
| `CGigEUtil` | GigE Vision IP 주소 업데이트, 하트비트 타임아웃, 디바이스 생성, 정지 요청에 끝나는 대기 유틸리티 |
| `CLightManager` + `ILightController` | Factory-pattern light controller abstraction (built, but not used by the camera code yet) |
| `CLightFactory` | 런타임 등록 기반 조명 컨트롤러 싱글톤 팩토리 |
| `CLCP24100SS` / `CLCP100DC` | Concrete light controller implementations |
| `CSerialPort` | Serial line that both light controllers use: opens, configures, writes, and closes itself |
| `CLCP24100SSAdapter` / `CLCP100DCAdapter` | `ILightController` 인터페이스로 감싸는 어댑터 |
| `config.h` | Camera serial→IP/name mapping and GigE Vision protocol constants |
| `path::ExpandHome` (`HomePath.h`) | Replaces a leading `~` in a configured path with the home directory |

## Architecture Notes

**Threading / producer-consumer pattern:**
The thread of the SDK calls each `CGigECamera`, which pushes `FrameData` into `CThreadSafeQueue`, or hands the buffer to the function of `SetBufferHandler` instead. `CCameraConnection` uses the latter, so its images never pile up.
An image that lost packets on its way never reaches this code, because the SDK discards it by default (`StreamIncompleteBufferHandlingMode` is `Discard`).
`CImageSaverThreadPool` workers pop from the queue and write files asynchronously.

**One SDK for all cameras:**
`CCameraHub` opens the system of the SDK with the first `Find` or `Open`, and closes it when it is destroyed. Later searches update the lists of that system, which does not interrupt the images of connected cameras.
Everything that uses the system or a network interface is done by one thread at a time, behind one lock, because connecting selects a camera in the settings of its interface (`DeviceSelector`). `Open` releases the lock during its pauses, then gets the interface again by its ID, because another search may have changed the lists.
By design a `CCameraConnection` never takes the lock, so that several cameras can be used and disconnected at the same time while another one is being connected. On real cameras this worked for using some while another one was disconnected or connected, also during searches of another thread, and for disconnecting four together. Connecting has to wait for a search that runs, so it takes longer then.
Real cameras that another program controlled were `READONLY` for the SDK, so `Find` takes that and `BUSY` for a camera in use. `NOACCESS` only means that the address of the camera belongs to another network.
`CGigEManager` opens a system of its own.

**Lost images:**
`CCameraConnection::ReadLostFrameCount` adds up the gaps between the frame numbers (`GetFrameID`) of the images that arrive, from the connection on.
The camera numbers its images anew with each start, and begins again after its highest number. Images missing right before such a new beginning, or before the first image after it, are not counted.
An image that arrives but is dropped by our own code is not lost.
The SDK has its own count, `StreamLostFrameCount`, but on real cameras it stayed at 0 while the network port was overloaded.

**Clocks of the cameras:**
`CCameraConnection::WriteClockSync` switches `PtpEnable`. Cameras that can reach each other then agree on one clock, and a camera writes the time of that clock on its images.
`ReadClock` executes `PtpDataSetLatch`, because `PtpStatus` and the settings beside it only tell what was true at that command, and gives the text of `PtpGrandmasterClockID` while the status is `Master` or `Slave`. Equal texts mean the same clock.
Four real cameras needed 21 and 22 seconds: about 10 without a clock, then a few in which each of several took its own for the common one. They also switched it off and on again while they sent images, within 3 ms. With `PtpEnable` off, the settings beside it were not available. That was only seen through a connection that may not change anything, so either can be the reason, and `ReadClock` does not touch them then.
Once they shared a clock, three of the four still lost it now and then, for 0.7 to 3.3 seconds, and found it again by themselves. `PtpStatus` was `Listening` meanwhile, so `ReadClock` gave nothing. That was so at 8 of 100 signals that came every 2.5 seconds, and each time it was first seen right after the cameras had stopped and started to capture, which may be the cause.

**One signal for several cameras:**
A network port sends a signal (`ActionCommand`, the action command of GigE Vision) to all cameras that it reaches. A camera obeys while it waits for one (`TriggerSource` is `Action0`) and has the keys of the signal: an equal `ActionDeviceKey`, an equal `ActionGroupKey` and an `ActionGroupMask` with a bit in common. `SignalKeys.h` holds the values for both sides: `CCameraConnection::Start` gives them to the camera, `CCameraHub::SendSignals` to the port.
A signal reaches only the cameras of its own port, so cameras on two ports need two signals. `SendSignals` gives all ports their keys first and keeps the lock until the last signal, so that nothing comes between two signals. Sending one took 0.04 to 0.4 ms on a real port. A port that is missing or fails does not keep the others from sending.
A camera lets `TriggerSource` change only while `TriggerMode` is `On`, and never tells its `ActionDeviceKey`. `WriteTrigger` therefore puts 0 there, and what `ReadTrigger` read into the other two. It writes in the order in which four real cameras took everything back, also while they sent images: `TriggerMode` on, the keys, then the source and the mode. When they got the keys, `TriggerSource` was still `Action0`, or `Software` in one that had captured on request since. When the camera rejects one of these, it still gets back all others that it accepts, which leaves out the source when it rejects `TriggerMode` on. When it rejects `TriggerSelector`, which comes first, nothing is written, and a camera that does not answer gets nothing more. `WriteTrigger` leaves all three keys alone in a camera that never waited for a signal, because 0 may not be what another program left there.
Four real cameras on one port captured together at each of 150 signals, with exposures that started at most 0.58 ms apart wherever that could be measured.

**Logging:**
The camera code writes to the `spdlog::logger` that it is given. `app/main.cpp` creates one whose messages another
thread writes to the standard output, so logging never blocks the capture path.
A function that returns its failure (`CGigECamera::Initialize`, `StartAcquisition`, those of `CCameraHub` and `CCameraConnection`) does not log it; the caller does, once.

**Save directory:**
`app/main.cpp` passes `HOME_PC_DIRECTORY` (`camera/config.h`) to `CGigEManager` after `path::ExpandHome`
replaces its leading `~` with the `HOME` environment variable. Each `CGigEManager::StartAll` creates a new folder in it,
named after the local time, and all cameras save there: `2026-12-27_13-03-26/<camera name>/<serial number>-<frame number>.bmp`.
A second start in the same second gets `-2` behind the time, the next one `-3`. The cameras count their frames from 1 again
after every start, so without these folders a new capture would overwrite the images of the one before.
The SDK creates the folder of each camera when it saves an image.

**Tests without hardware:**
`tests/unit/camera/FakeCamera.h` simulates a camera and its network port behind the SDK interfaces, and
`tests/unit/camera/FakeSystem.h` makes `CGigEManager` and `CCameraHub` find it instead of searching the network. Both fail the test when two threads use the system or its interfaces at the same time.
`tests/integration/light/FakeSerialDevice.h` simulates the serial device of a light controller.
No test looks for real cameras or opens a real port.
