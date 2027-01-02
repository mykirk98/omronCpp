# 카메라 작업 공간 아키텍처 설계

Status: approved

코드 구조(모듈, 층, 공개 인터페이스)만 적는다. 동작은 동작 명세에 있다.

- 근거 문서: [동작 명세](spec.md), [데이터 모델](data-model.md). "명세 3.2의 5"는 `spec.md` 3.2절의 5번 항목이고, "검사 명세"는 [검사 프로그램 동작 명세](../inspection/spec.md)다.
- 이 문서는 [VisionInspector 아키텍처 설계](../inspection/architecture-design.md)(아래에서 "검사 설계") 위에 더한다. 거기에 정한 것(디렉터리 하나가 CMake 타깃 하나, 소스 목록을 모으는 방법, 포트가 예상한 실패를 결과로 돌려주는 규칙, 예상하지 못한 오류를 `CJobThread`가 잡는 규칙, QML이 뷰모델을 형식으로 아는 방법, 게이트)은 그대로이고 다시 적지 않는다. 검사 설계에서 바뀌는 곳은 「배치」의 마지막 표에 모았다.
- 코드 블록의 주석은 그 인터페이스가 지킬 약속을 한국어로 적은 것이다. 실제 코드의 주석은 `cpp-code-style.md`대로 영어 Doxygen으로 쓴다.
- **가정**이라고 적은 것은 확인하지 못하고 둔 전제다. "가정 2"처럼 번호가 붙은 것은 명세 13.1의 표의 번호이고, 그 가운데 이미 확인된 것도 있다. 어느 것이 확인됐는지는 「계층」의 「확인하지 못한 것에 기대는 코드」에 있다. 기존 코드에 대한 사실은 `파일:줄`로 근거를 적었다. SDK 헤더의 경로는 `/Library/Frameworks/SentechSDK.framework/Versions/A/Headers/StApi/` 아래다.
- macOS만 다룬다. `devices/camera/config.h`는 바꾸지 않는다.

## 배치

### 무엇이 어디에 생기는가

| 곳 | 생기는 것 |
|---|---|
| `devices/camera/` | 카메라 SDK의 시스템 하나를 열어 두고 여러 카메라를 함께 다루는 창구 `CCameraHub`. `CCameraConnection`은 이어서 찍기, 값 읽고 쓰기, 신호로 찍기를 더한다 |
| `visionInspector/cameraUsecase/` | 새 디렉터리. 카메라 작업 공간의 흐름과 상태, 그 흐름이 바깥을 만나는 포트 |
| `visionInspector/usecase/` | 작업 공간의 이름, 설정 값 하나, 묶음의 폴더를 만드는 함수 하나 |
| `visionInspector/storage/` | 저장한 카메라 설정 파일, 묶음 기록 파일 |
| `visionInspector/camera/` | `CCameraHub`를 새 포트에 맞추는 어댑터 |
| `visionInspector/screen/` | 카메라 작업 공간의 뷰모델, 영상을 그리는 항목, QML |
| `visionInspector/app/` | 조립 |

### visionInspector/

새로 생기는 것과 바뀌는 것만 적었다. 적지 않은 파일은 그대로다.

```
visionInspector/
├── inspection/
│   └── LocalTime.h                 바뀜. 밀리초를 더한다 (명세 6.5의 requested_at)
├── usecase/
│   ├── Workspace.h/.cpp            새로. 작업 공간의 이름 (명세 2절, 데이터 모델 2절)
│   ├── Settings.h, SettingsKeeper.h/.cpp, Startup.h/.cpp   바뀜. 마지막에 쓴 작업 공간
│   ├── ICaptureStore.h             바뀜. 묶음의 폴더를 만드는 함수 하나
│   └── ICameraGateway.h, IConnectedCamera.h   약속만 바뀜. 시그니처는 그대로
├── cameraUsecase/                새로. 카메라 작업 공간의 흐름과, 흐름이 바깥을 만나는 포트
│   ├── CameraStatus.h, NetworkSurvey.h, CameraFormat.h, CameraSettings.h, CameraFrame.h,
│   │   CameraRow.h, SyncSet.h/.cpp, CameraNotice.h/.cpp
│   │                               여러 모듈이 주고받는 값
│   ├── SettingRules.h/.cpp         처음 초당 장수, 반으로 낮추기, 바꿀 수 있는 범위 (명세 4.3의 1·4, 5.1의 2)
│   ├── Brightness.h/.cpp           밝기 분포 (명세 5.4)
│   ├── CameraPreset.h/.cpp         저장한 설정 하나 (데이터 모델 3절)
│   ├── CameraActions.h/.cpp        누를 수 있는 때 (명세 8.1)
│   ├── I*.h                        포트 10개 (「계층」의 표)
│   ├── FrameFeed.h/.cpp            한 카메라에서 이어서 온 장. 가장 새 장 하나와 받은 수
│   ├── CheckedCamera.h/.cpp        체크한 카메라 한 대: 연결, 처음 값, 카메라가 쓰는 값
│   ├── CameraRoster.h/.cpp         찾은 카메라와 체크한 카메라의 목록. 여섯 상태를 가진 곳
│   ├── CameraNoticeBoard.h/.cpp    카메라 작업 공간의 알림 하나 (명세 8.2)
│   ├── PresetShelf.h/.cpp          저장한 설정 전부 (명세 5.3)
│   ├── CameraLink.h/.cpp           체크, 연결, 끊기, 다시 연결 (명세 3.2~3.4, 9.3)
│   ├── CameraTuning.h/.cpp         값 바꾸기, 화이트 밸런스, 저장한 설정 (명세 4.3의 4, 5.1~5.3)
│   ├── CameraWatch.h/.cpp          받은 초당 장수, 받지 못한 장수, 끊김, 밝기 분포, 포트의 받는 양 (명세 3.4의 1, 4.3, 5.4)
│   ├── SetCapture.h/.cpp           동시 촬영 (명세 6절)
│   └── SharedCameraGateway.h/.cpp  검사 작업 공간이 카메라를 찾고 넘겨받는 길 (명세 3.1의 2, 7절)
├── storage/
│   ├── PresetFile.h/.cpp           새로. camera-presets.json (데이터 모델 3절)
│   ├── ReferenceFiles.cpp          바뀜. 쓴 것을 다시 읽어 견줄 때 시각은 파일에 적는 초까지만 본다. PresetFile도 그렇다
│   ├── SetRecordFile.h/.cpp        새로. sets.csv (명세 6.5, 데이터 모델 4절)
│   ├── CsvText.h/.cpp              새로. CSV의 칸 하나를 쓰는 방법. 검사 결과와 묶음 기록이 함께 쓴다
│   ├── CaptureStore.h/.cpp         바뀜. 묶음의 폴더
│   └── SettingsFile.h/.cpp         바뀜. workspace
├── system/
│   └── SystemClock.h/.cpp          바뀜. 밀리초를 채운다
├── camera/
│   ├── GigECameraNetwork.h/.cpp    새로. devices/camera의 CCameraHub를 포트에 맞춘다
│   └── GigECameraGateway.h/.cpp    없앤다
├── screen/
│   ├── JobThread.h/.cpp            바뀜. 기다리지 않고 정지만 거는 함수
│   ├── CameraEvents.h/.cpp         새로. 다른 스레드에서 온 카메라 작업 공간의 일을 화면 스레드의 시그널로 바꾼다
│   ├── FrameRouter.h/.cpp          새로. 카메라마다의 가장 새 장을 그 카메라를 그리는 항목에 넘긴다
│   ├── VideoItem.h/.cpp            새로. 가장 새 장을 텍스처로 그리는 QML 항목
│   ├── WorkspaceViewModel.h/.cpp   새로. 보여주는 작업 공간 (명세 2절)
│   ├── CameraDeskViewModel.h/.cpp  새로. 카메라 작업 공간의 도구 모음, 상태 줄, 체크와 고르기와 동시 촬영
│   ├── CameraListModel.h/.cpp      새로. 카메라 목록
│   ├── VideoCellModel.h/.cpp       새로. 영상의 칸
│   ├── CameraSettingsViewModel.h/.cpp  새로. 고른 카메라의 설정, 밝기 분포, 저장한 설정
│   ├── SetListModel.h/.cpp         새로. 묶음 목록과, 보고 있는 묶음
│   ├── CameraNoticeViewModel.h/.cpp    새로. 카메라 작업 공간의 알림 문구와 단추
│   ├── SettingText.h/.cpp          새로. 설정의 이름과 값의 글. 설정 칸과 알림이 함께 쓴다
│   ├── SetText.h/.cpp              새로. 묶음 번호의 글. 묶음 목록, 상태 줄, 알림이 함께 쓴다
│   ├── NoticeText.h/.cpp           새로. 두 작업 공간의 알림이 함께 쓰는 문구와 단추 이름
│   ├── CameraViewModel.h/.cpp, InspectorViewModel.h/.cpp   바뀜 (「공개 인터페이스」)
│   └── qml/                        새로: WorkspaceSwitch, InspectWorkspace, CameraWorkspace, CameraToolBar, CameraList,
│                                   VideoGrid, VideoCell, SetView, CameraSettingsPanel, BrightnessPanel, PresetPanel,
│                                   PresetDialog, SetStrip, CameraStatusLine
│                                   바뀜: Main, NoticeBar
├── app/
│   ├── CameraWiring.h, CameraWiring.cpp, NoCameraWiring.cpp   바뀜. 돌려주는 포트가 바뀐다
│   └── main.cpp                    바뀜
└── tests/
    ├── support/                    새 포트의 가짜 (「계층」의 테스트)
    ├── unit/cameraUsecase/         새로
    └── integration/                CameraWorkspace_test.cpp, screen/tst_Camera*.qml
```

헤더 파일의 이름은 `devices/`를 포함해 레포 전체에서 겹치지 않아야 한다(검사 설계 「배치」). 그래서 같은 것을 가리키는 값도 `devices/camera`와 `cameraUsecase/`에서 이름이 다르다(`GrabbedFrame`과 `CameraFrame`, `NetworkPort`와 `PortInfo`). `CameraInfo`와 `CameraDescriptor`가 이미 그렇게 나뉘어 있다.

### CMake 타깃

| 타깃 | 종류 | 디렉터리 | 링크하는 것 |
|---|---|---|---|
| `visionCameraUsecase` | 정적 라이브러리. 새로 | `cameraUsecase/` | `visionUsecase` |
| `visionStorage` | 바뀜 | `storage/` | `visionCameraUsecase`를 더한다(`PUBLIC`) |
| `visionCamera` | 바뀜 | `camera/` | `visionUsecase` 대신 `visionCameraUsecase`(`PUBLIC`), `deviceCamera`(`PRIVATE`, 그대로) |
| `visionScreen` | 바뀜 | `screen/` | `visionCameraUsecase`를 더한다(`PUBLIC`) |
| `visionTestSupport` | 바뀜 | `tests/support/` | `visionCameraUsecase`를 더한다(`PUBLIC`) |

- `visionInspector/CMakeLists.txt`는 `usecase` 다음에 `add_subdirectory(cameraUsecase)`를 넣는다. `cameraUsecase/CMakeLists.txt`는 다른 디렉터리처럼 `file(GLOB … CONFIGURE_DEPENDS)`로 소스를 모은다.
- `visionCameraUsecase`는 Qt, 카메라 SDK, spdlog, `imgcodecs`를 링크하지 않는다. `visionUsecase`가 `visionCameraUsecase`를 링크하지 않으므로, 검사 작업 공간의 유스케이스는 카메라 작업 공간의 클래스 이름을 부를 수 없다. 이 방향을 지키는 도구는 검사 설계와 같이 링크 표다.
- `tests/unit/cameraUsecase/`의 테스트는 `vision_unit_tests`에 들어간다. `tests/unit/CMakeLists.txt`가 아래 디렉터리를 모두 모으고(`visionInspector/tests/unit/CMakeLists.txt`), `visionStorage`와 `visionTestSupport`가 `visionCameraUsecase`를 `PUBLIC`으로 링크하므로 그 파일은 고치지 않는다.
- `visionCamera`의 테스트는 지금처럼 두지 않는다. 그러려고 단위(ms와 µs)를 옮기는 일도 `devices/camera`에 둔다. `visionCamera`는 값의 이름만 옮긴다.

### 카메라 SDK가 없을 때

검사 설계의 방법 그대로다. 달라지는 것은 조립 함수가 돌려주는 포트다.

1. `wiring::CreateCameraNetwork`는 SDK가 있으면 `CGigECameraNetwork`를, 없으면 `nullptr`을 돌려준다. `wiring::CreateCameraGateway`는 없어진다.
2. `nullptr`이면 `main.cpp`는 `cameraUsecase/`의 객체와 카메라 작업 공간의 뷰모델을 하나도 만들지 않는다. `CCameraSearch`와 `CLiveCapture`도 지금처럼 만들지 않는다(`visionInspector/app/main.cpp:194-195`).
3. `Main.qml`의 `cameraDesk`는 그때 `null`이고, `CameraWorkspace.qml`은 띄우지 않는다. `CWorkspaceViewModel`의 `cameraAvailable`이 false다(명세 2의 5).
4. `cameraUsecase/`와 `screen/`의 새 코드는 SDK가 없어도 빌드되고, 그 테스트도 가짜 포트로 돈다(명세 11.1의 2).

### devices/에서 바뀌는 파일

| 파일 (`devices/` 아래) | 바뀌는 것 |
|---|---|
| `camera/CameraHub.h/.cpp` | 새로. SDK의 시스템 하나를 처음 쓸 때 열어 끝까지 갖는다. 찾기, 연결, 신호 보내기 |
| `camera/CameraConnection.h/.cpp` | 만드는 곳이 `CCameraHub::Open`으로 바뀐다. 연결할 때 촬영 방식을 바꾸지 않는다. 값과 범위 읽기, 값 쓰기, 화이트 밸런스, 촬영 방식, 시계를 맞추는 기능, 받지 못한 장수를 더한다. `WaitForImage`의 반환형이 바뀐다 |
| `camera/CameraFinder.h/.cpp` | 없앤다. 하던 일은 `CCameraHub::Find`가 한다 |
| `camera/CameraInfo.h` | `CameraInfo`에 포트와 사용 중을 더한다. `NetworkPort`를 더한다 |
| `camera/CameraValue.h`, `camera/GrabbedFrame.h` | 새로. SDK 헤더를 포함하지 않는 값 형식 |
| `camera/LinkSpeed.h/.cpp` | 새로. 포트의 연결 속도를 macOS에서 읽는다 |
| `camera/SignalKeys.h` | 새로. 동시 촬영 신호의 키 셋의 값. 카메라에 넣는 `CCameraConnection`과 포트에 넣는 `CCameraHub`가 함께 쓴다 |
| `camera/GigECamera.h/.cpp` | 소프트웨어 트리거로 바꾸지 않고 연결만 하는 `Connect`, 받은 버퍼를 큐 대신 함수로 넘기는 길, 연결을 내주는 함수를 더한다. 있던 함수의 약속은 그대로다 |
| `tests/unit/camera/` | `FakeCamera`에 값의 노드, 이어서 보내는 이미지, 응답하지 않는 카메라, 포트의 신호, 쓰기만 되는 키를 포함한 신호의 키, 시계를 맞추는 기능과 맞춘 시계를 더한다. `CameraHub_test.cpp`, `LinkSpeed_test.cpp`를 더하고 `CameraFinder_test.cpp`는 그 안으로 옮긴다. `CameraConnection_test.cpp`는 새 약속에 맞춘다 |
| `CMakeLists.txt` | 새 소스와 테스트. 손으로 적는 목록이다(`devices/CMakeLists.txt:82-91`) |

- `CGigEManager`, `CImageSaverThreadPool`, `captureConsole`은 바뀌지 않는다. `CGigECamera::Initialize`의 약속이 그대로이기 때문이다.
- `config.h`에 없는 노드 이름(`ExposureTime` 등)은 그것을 쓰는 `.cpp`에 둔다.

### 검사 아키텍처 설계에서 바뀌는 곳

이 문서를 승인하면서(2026-12-29) 검사 설계의 아래 항목을 함께 고쳤다. 그 밖의 항목은 바뀌지 않는다.

| 검사 설계의 항목 | 바뀌는 것 |
|---|---|
| 「배치」의 `visionInspector/` 트리 | 위 트리의 새 파일과 디렉터리를 더한다. `camera/`의 파일 이름, `screen/qml/`의 목록 |
| 「배치」의 CMake 타깃 표 | `visionCameraUsecase`의 줄을 더하고, 위 표대로 네 타깃의 링크를 고친다 |
| 「배치」의 카메라 SDK가 없을 때 3, 4 | `wiring::CreateCameraNetwork`로 바뀐다. `nullptr`이면 카메라 작업 공간의 객체도 만들지 않는다 |
| 「배치」의 devices/에서 바뀌는 파일 | 위 표를 가리키는 문장을 더한다 |
| 「계층」의 층 표와 그림 | `cameraUsecase/`를 유스케이스 층에 더한다. `screen`, `storage`, `camera`가 그것을 향한다 |
| 「계층」의 포트 표 | `ICameraGateway`, `IConnectedCamera`의 구현이 `cameraUsecase/CSharedCameraGateway`로 바뀐다. `ICaptureStore`를 쓰는 곳에 `CSetCapture`를 더한다. 새 포트는 이 문서를 가리킨다 |
| 「계층」의 스레드 표 | 카메라 스레드와 연결 스레드를 더한다. 작업 스레드와 카메라 찾기 스레드에서 도는 것에 `CSharedCameraGateway`를 더한다 |
| 「계층」의 스레드, "카메라 찾기와 실시간 캡처는 동시에 돌지 않는다" | 카메라 작업 공간의 「다시 찾기」는 검사 중에도 누를 수 있으므로 함께 돌 수 있다. SDK를 부르는 차례는 이 문서의 「스레드」가 정한다 |
| 「계층」의 화면 스레드로 넘기는 방법 3 | 영상의 `cv::Mat`은 넘긴다. 넘긴 뒤에는 아무도 고치지 않는다(이 문서의 「스레드」) |
| 「계층」의 끝낼 때 | 스레드가 넷이 되고, 정지를 먼저 모두 건다(이 문서의 「스레드」) |
| 「공개 인터페이스」의 `LocalTime` | `iMillisecond`를 더한다 |
| 「공개 인터페이스」의 `Settings`, `CSettingsKeeper`, `StartupOutcome` | 작업 공간. `SetWorkspace`는 작업 스레드에 넣으므로, 검사가 도는 중에 바꾼 작업 공간은 그 검사가 끝난 뒤에 저장된다(명세 9.1의 3, 검사 명세 8.1의 2) |
| 「공개 인터페이스」의 `ICaptureStore` | `CreateSetFolder`를 더한다 |
| 「공개 인터페이스」의 `ICameraGateway`, `IConnectedCamera` | 약속의 문장(이 문서의 「usecase/, inspection/에서 바뀌는 것」). 넘겨받기와 돌려주기, 그리고 카메라 작업 공간에서 연결 끊김인 카메라는 기다리지 않고 실패로 돌려주는 것(검사 명세 5.2의 4) |
| 「공개 인터페이스」의 storage/, system/, light/, camera/ 표 | `CPresetFile`, `CSetRecordFile`, `CGigECameraNetwork`의 줄. `CGigECameraGateway`의 줄은 없앤다 |
| 「공개 인터페이스」의 `CJobThread` | `RequestStop`을 더한다 |
| 「공개 인터페이스」의 `CCameraViewModel` | 두 작업 공간이 함께 쓴다. `FindOnce`, `SetInspecting`, 시그널 `SearchFailed`를 더한다 |
| 「공개 인터페이스」의 `CInspectorViewModel` | 쓰는 것에 `CWorkspaceViewModel`을 더한다. 켠 뒤에 보여줄 작업 공간을 그것에 알린다 |
| 「공개 인터페이스」의 QML이 보는 것 | `Main.qml`이 받는 것에 `workspace`와 `cameraDesk`를 더한다. 지금 `Main.qml`에 있는 검사 화면은 `InspectWorkspace.qml`로 옮긴다. `NoticeBar.qml`은 뷰모델 대신 값을 받는다 |
| 「공개 인터페이스」의 app/ | `wiring::CreateCameraNetwork` |
| 「공개 인터페이스」의 devices/ | `gige::FindCameras`는 없어지고, `CCameraConnection`은 이 문서의 것으로 바뀐다 |

## 계층

### 층과 의존 방향

| 디렉터리 | 층 | 맡는 것 |
|---|---|---|
| `cameraUsecase/` | 유스케이스 | 카메라 작업 공간의 흐름과 상태, 포트의 선언. 엔티티에 해당하는 규칙(처음 초당 장수, 밝기 분포, 묶음의 시각 차이)도 여기에 함수로 둔다. 작은 모듈이라 층을 따로 나누지 않는다 |
| `storage/`, `camera/` | 인터페이스 어댑터 | 새 포트의 구현 |
| `screen/` | 인터페이스 어댑터 | 카메라 작업 공간의 뷰모델과 QML. 스레드와 타이머 |
| `devices/camera`, 카메라 SDK | 프레임워크와 드라이버 | |

```
        ┌──▶ screen ───┐
        ├──▶ storage ──┼──▶ cameraUsecase ──▶ usecase ──▶ inspection
app ────┤              │         (screen, storage는 usecase도 향한다)
        └──▶ camera ───┘
               └──▶ deviceCamera ──▶ 카메라 SDK, spdlog, macOS의 네트워크 정보
```

- 모든 화살표는 안쪽을 향한다. `usecase/`는 `cameraUsecase/`를 모른다. `cameraUsecase/`는 `usecase/`의 값(`CameraDescriptor`, `CameraError`, `StorageFailure`, `LocalTime`, `Notice.h`의 네 형식)과 포트(`ILogger`, `IClock`, `ICaptureStore`, `ICameraGateway`)를 쓴다.
- 검사 작업 공간이 카메라 작업 공간을 만나는 곳은 `ICameraGateway` 하나다. `usecase/`가 선언하고 `cameraUsecase/CSharedCameraGateway`가 구현한다. 그래서 `CLiveCapture`와 `CCameraSearch`의 코드와 테스트는 바뀌지 않는다.
- `cameraUsecase/`가 주고받는 이미지도 8비트 1채널 또는 8비트 3채널(BGR)의 `cv::Mat`이다. 카메라의 베이어 영상은 `devices/camera`가 색으로 바꿔서 넘긴다.
- 알림은 `CCameraNoticeBoard`가 `LogCameraNotice`로 한 번 남긴다. 어댑터와 카메라 코드는 원인을 결과에 실어 보내고 스스로 남기지 않는다(검사 설계와 같다).

### 포트

`cameraUsecase/`가 선언한다.

| 포트 | 만나는 바깥 | 구현 | 쓰는 곳 |
|---|---|---|---|
| `ICameraNetwork` | 카메라 SDK: 찾기, 연결, 신호 보내기 | `camera/CGigECameraNetwork` | `CSharedCameraGateway`, `CCameraLink`, `CSetCapture` |
| `ILiveCamera` | 연결된 카메라 한 대 | `camera/CGigECameraNetwork`가 만든다 | `CCheckedCamera`, `CSharedCameraGateway` |
| `IPresetRepository` | 저장한 설정 파일 | `storage/CPresetFile` | `CPresetShelf` |
| `ISetRecordWriter` | 묶음 기록 파일 | `storage/CSetRecordFile` | `CSetCapture` |
| `IRosterObserver` | 화면(목록, 칸, 고른 카메라) | `screen/CCameraEvents` | `CCameraRoster` |
| `ICameraSettingsObserver` | 화면(설정) | `screen/CCameraEvents` | `CCheckedCamera` |
| `ICameraWatchObserver` | 화면(받은 초당 장수, 받지 못한 장수, 포트, 밝기 분포) | `screen/CCameraEvents` | `CCameraWatch` |
| `ISetListObserver` | 화면(묶음 목록, 찍는 중) | `screen/CCameraEvents` | `CSetCapture` |
| `ICameraNoticeObserver` | 화면(알림) | `screen/CCameraEvents` | `CCameraNoticeBoard` |
| `IFrameObserver` | 화면(영상) | `screen/CFrameRouter` | `CCheckedCamera` |

`usecase/`의 포트 가운데 카메라 작업 공간이 쓰는 것: `ICaptureStore`(`CSetCapture`), `IClock`(`CSetCapture`, `CCameraTuning`), `ILogger`(전부).

### 카메라를 누가 갖는가

**찾은 카메라의 목록은 `CCameraRoster` 하나다.** 연결된 카메라도 그것이 갖는다.

1. 찾기를 시작하는 곳은 화면의 `CCameraViewModel::Find` 하나다. 두 작업 공간의 「다시 찾기」가 모두 이것을 부른다. 찾는 중이면 아무것도 하지 않으므로(`visionInspector/screen/CameraViewModel.cpp:64-67`) 한 번에 한 번만 찾고, 다른 쪽이 요청해도 하던 찾기의 결과를 쓴다(명세 3.1의 2).
2. 그 작업은 지금처럼 `CCameraSearch::Run`이고, 그것이 부르는 `ICameraGateway::Find`가 이제 `CSharedCameraGateway`다. 여기서 `ICameraNetwork::Find`를 부르고, 결과를 `CCameraRoster::ReplaceFound`에 넣는다. 카메라 작업 공간의 목록은 `IRosterObserver`로, 검사 작업 공간의 상자는 지금처럼 `CCameraSearch`의 결과로 바뀐다.
3. "카메라를 찾지 못했다"는 두 작업 공간의 조건이 다르다(명세 3.1의 8, 검사 명세 5.1의 5). 검사 쪽은 지금처럼 `CCameraSearch`가 정하고 `camera_not_found`를 남긴다(`visionInspector/usecase/CameraSearch.cpp:77-85`). 카메라 쪽은 `CSharedCameraGateway::Find`가 정해 `CCameraNoticeBoard`에 보여주기만 하고, 다시 남기지 않는다.
4. 찾기가 실패했거나 30초를 넘겼으면 `CSharedCameraGateway::Find`가 빈 결과를 `ReplaceFound`에 넣는다. 그러면 체크한 카메라와 검사 중인 카메라의 줄만 남는다(명세 3.1의 8).
5. 찾기 작업이 예상하지 못한 오류로 끝나면 `ReplaceFound`는 불리지 않으므로 목록은 그대로다. `CCameraViewModel`이 `SearchFailed`를 내보내고, `CCameraDeskViewModel`이 카메라 작업 공간에 `UnexpectedError`를 알린다(명세 3.1의 10).

**카메라 한 대를 쓰는 곳은 한 번에 하나다(명세 7의 1).** 이것을 지키는 곳은 `CCameraRoster`다.

| 상태 (명세 1.2) | 연결을 가진 것 | 그 카메라를 부르는 스레드 |
|---|---|---|
| 찾음, 사용 중 | 없음 | 없음 |
| 연결하는 중 | 없음. `ICameraNetwork::Open`이 도는 중이거나 차례를 기다린다 | 연결 스레드 |
| 연결됨 | `CCameraRoster` 안의 `CCheckedCamera` | 카메라 스레드(값, 살피기), 연결 스레드(묶음, 끊기). `CCameraRoster::Use`가 한 번에 하나만 들여보낸다 |
| 연결 끊김 | 없음. 끊긴 연결은 연결 스레드가 없앤다. `CCheckedCamera`는 남아서 처음 값과 끊기기 전의 값을 갖는다 | 연결 스레드(다시 연결) |
| 검사 중, 체크한 카메라 | `CCameraRoster` 안의 `CCheckedCamera`. 검사가 빌려 쓴다 | 작업 스레드 |
| 검사 중, 체크하지 않은 카메라 | `CSharedCameraGateway::Connect`가 돌려준 `IConnectedCamera` | 작업 스레드 |

넘겨주고 돌려받는 순서(명세 7절). `CLiveCapture`는 지금처럼 `ICameraGateway::Connect`를 부르고, 받은 `IConnectedCamera`를 없애는 것으로 끝낸다(`visionInspector/usecase/LiveCapture.cpp:305`).

1. `CSharedCameraGateway::Connect`가 `CCameraRoster::Lend`를 부른다. 그 카메라가 연결하는 중이거나, 체크가 막 풀려 끊는 중이거나, 묶음을 찍는 중이면 그 일이 끝날 때까지 여기서 기다린다(명세 7의 3). 끊는 중에 기다리지 않으면 스스로 연결하려다 "사용 중"으로 실패한다. 기다리는 시간은 `timeout`에 들고, 정지가 걸리면 돌아온다. 연결 끊김이면 기다리지 않는다(아래 5).
2. 연결됨이었으면 상태가 「검사 중」이 되고, 작업 스레드가 그 `CCheckedCamera`를 요청할 때만 찍는 방식(`ShootingMode::OnRequest`)으로 바꾼다. 노출 시간, 게인, 화이트 밸런스는 건드리지 않는다(명세 7의 5).
3. 체크한 카메라가 아니었으면 `ICameraNetwork::Open`으로 지금처럼 연결하고(검사 명세 5.2의 1~3), `CCameraRoster::BeginInspection`으로 그 줄을 「검사 중」으로 바꾼다.
4. `IConnectedCamera`가 없어질 때: 빌린 카메라는 이어서 찍는 방식으로 되돌리고 `CCameraRoster::Return`으로 「연결됨」이 된다. 초당 장수는 검사가 바꾸지 않으므로 넘겨주기 전의 값 그대로다. 영상이 오지 않으면 `CCameraWatch`가 5초 뒤에 「연결 끊김」으로 바꾼다(명세 7의 7). 스스로 연결한 카메라는 끊고 `EndInspection`으로 「찾음」이 된다.
5. 체크한 카메라가 「연결 끊김」이면 `Lend`가 바로 `LendRefusal::Lost`를 돌려주고, `CSharedCameraGateway::Connect`는 기다리지도 스스로 연결하지도 않고 `Failed`를 돌려준다. `CLiveCapture`는 지금처럼 그것을 `CameraNotConnected`로 알리고 시작하지 않는다. 그 카메라는 「연결 끊김」 그대로이고, 다시 연결하는 시도도 그대로 이어진다(명세 7의 8, 검사 명세 5.2의 4).

### 스레드

검사 설계의 스레드에 둘을 더한다. 둘 다 `CJobThread`다.

| 스레드 | 만드는 것 | 여기서 도는 것 |
|---|---|---|
| 화면 스레드 | Qt | 새 뷰모델과 모델, 0.25초마다의 타이머. 파일도 장치도 건드리지 않는다 |
| 작업 스레드 (기존) | `CJobThread` | 검사 설계의 것. `CLiveCapture` 안에서 `CSharedCameraGateway::Connect`, 빌린 카메라의 촬영 요청, 돌려주기. 작업 공간의 저장(`CSettingsKeeper::SetWorkspace`) |
| 카메라 찾기 스레드 (기존) | `CJobThread` | `CCameraSearch::Run`. 그 안에서 `CSharedCameraGateway::Find` |
| 카메라 스레드 (새로) | `CJobThread` | 짧은 일: 체크와 체크 풀기와 고르기, 값 보내기, 화이트 밸런스 시작, 저장한 설정, 묶음 받아 두기(`CSetCapture::Request`), 살피기(`CCameraWatch::Tick`) |
| 연결 스레드 (새로) | `CJobThread` | 오래 걸리고 한 번에 하나여야 하는 일: 연결, 끊기, 다시 연결(`CCameraLink::SettleNext`), 묶음 찍기와 저장(`CSetCapture::Run`), 끌 때의 `CCameraLink::CloseAll` |
| SDK의 스레드 | 카메라 SDK | 받은 장을 `cv::Mat`으로 바꾸고 `CFrameFeed::Accept`와 `IFrameObserver::OnFrame`을 부르는 데까지 |
| 그리기 스레드 | Qt Quick | `CVideoItem::updatePaintNode` |
| 끌 때만 | `CCameraLink::CloseAll` | 카메라마다 스레드 하나로 값을 되돌리고 끊는다 |
| 묶음을 찍을 때만 | `CSetCapture::Run` | 카메라마다 스레드 하나로 촬영 방식을 바꾸고 되돌린다. 연결 스레드가 모두 끝나기를 기다린다 |

**두 스레드로 나눈 까닭**

- 연결은 한 대에 3.8초가 걸렸고(실제 카메라로 잼) 30초까지 기다린다. 그동안에도 다른 카메라의 설정을 쓸 수 있어야 한다(명세 3.2의 2). 값 보내기는 1초 안에 답해야 한다(명세 5.1의 7). 한 스레드에 두면 연결이 값을 막는다.
- 연결, 끊기, 묶음 찍기는 한 스레드에서 차례로 돈다. 체크한 순서로 한 대씩 연결하는 것(명세 3.2의 2), 체크를 푼 카메라를 끊는 일이나 끊긴 연결을 놓는 일이나 다시 연결하는 시도가 끝난 뒤에 신호를 보내는 것(명세 6.1의 7), 묶음을 찍는 중이면 끝난 뒤에 넘겨주는 것(명세 7의 3), 체크가 바뀐 뒤의 첫 묶음이 새 폴더인 것(명세 6.2의 4)이 차례로 도는 것만으로 지켜진다.
- 「동시 촬영」을 누른 뒤에는 연결 스레드가 새 일을 집지 않는다(`CCameraRoster::TakeLinkTask`가 없음을 돌려준다). 그래서 찍는 중에 체크하거나 체크를 푼 카메라는 저장이 끝난 뒤에 연결하거나 끊는다(명세 6.1의 8). 연결하는 중인 카메라가 있으면 누를 수 없으므로(명세 6.1의 1), 신호가 기다리는 것은 누를 때 이미 하고 있던 일 하나뿐이다.
- 카메라 스레드의 작업 하나는 1초 남짓 안에 끝난다. 한 작업이 어떤 카메라에서 `TimedOut`을 받으면 그 작업은 그 카메라에 더 보내지 않는다.

**SDK를 부르는 차례**

| SDK의 무엇 | 부르는 스레드 | 차례를 지키는 곳 |
|---|---|---|
| 시스템과 포트: 찾기, 연결에서 포트의 목록과 주소를 다루는 일, 신호 보내기 | 카메라 찾기, 연결, 작업 | `devices/camera`의 `CCameraHub` 안의 잠금 하나. `Open`은 연결 시도 사이의 기다림 동안 잠금을 놓는다 |
| 카메라 한 대: 값, 촬영 방식, 촬영 요청, 끊기 | 카메라, 연결, 작업 | `CCameraRoster`. 한 카메라를 한 번에 한 스레드에만 내준다 |
| 받은 장 | SDK의 스레드 | 없음. SDK가 카메라마다 차례로 부른다 |

- 포트의 일을 한 잠금으로 묶는 까닭: 연결은 포트의 노드맵에서 `DeviceSelector`를 바꿔 가며 카메라를 고른다(`devices/camera/GigEUtil.cpp:42-43`, `:95-101`). 두 연결이나 연결과 찾기가 함께 돌면 서로의 선택을 바꾼다.
- **가정 8**(명세 13.1의 8): 서로 다른 카메라의 SDK 함수는 서로 다른 스레드에서 함께 불러도 된다. 확인했다. 한 대를 끊고 연결하는 동안 다른 세 대의 값을 666번 읽고 썼고, 실패가 없었고 가장 길게 39ms였다. 네 대를 네 스레드에서 함께 끊는 것도 됐다. 명세 2의 2(검사가 도는 동안의 카메라 작업 공간), 3.2의 2(연결하는 동안의 설정), 9.3의 2(5초 안에 끄기)가 이것에 기댄다.
- 연결 끊김은 SDK의 사건(`EventDeviceLost`, `IStDevice::IsDeviceLost`)으로 알지 않는다. 명세 3.4의 1이 "5초 동안 영상이 오지 않으면"으로 정했으므로 `CCameraWatch`가 `CFrameFeed`의 마지막으로 받은 때를 본다. 규칙이 한 곳에 있고 가짜 카메라로 테스트된다.
- SDK 밖에서 두 스레드가 함께 부르는 것은 `ICaptureStore`의 구현이다. 작업 스레드의 `CLiveCapture`와 연결 스레드의 `CSetCapture`가 부른다. `CCaptureStore`가 가진 것은 생성자에서 받은 폴더 하나뿐이고 바뀌는 상태가 없으므로(`visionInspector/storage/CaptureStore.h:37`) 함께 불러도 된다. 두 스레드가 같은 초에 새 시각 폴더를 만들면 늦은 쪽은 그 폴더를 함께 쓰지 않고 실패를 돌려받고(`visionInspector/storage/CaptureStore.cpp:36-47`), 저장하지 못했다고 알린다. `CreateSetFolder`도 같은 방법으로 시각 폴더를 만들어 이 약속을 지킨다.

**시간으로 일어나는 일**

- `screen/CCameraDeskViewModel`의 타이머가 0.25초마다 카메라 스레드에 `CCameraWatch::Tick(지금)`을, 연결 스레드에 `CCameraLink::SettleNext(지금, 토큰)`을 넣는다. 「지금」은 그 작업이 돌기 시작한 때다. 앞에 넣은 것이 아직 돌지 않았으면 넣지 않는다. `SettleNext`는 체크나 체크 풀기를 넣은 뒤에도 넣고, true를 돌려주면 다시 넣는다.
- 지금 시각(`std::chrono::steady_clock`)은 부르는 작업이 돌기 시작할 때 읽어서 인자로 준다. `cameraUsecase/`는 그 시각만 쓴다. `CCameraLink`와 `CSetCapture`만은 연결하고 찍는 데 걸린 시간을 재어 더한다(연결된 때와 다 찍은 때부터 5초를 재기 위해서다). 넣을 때 읽으면 안 된다: 앞 카메라의 연결에 30초가 걸리면 그동안 기다린 작업의 시각이 30초 옛것이라, 다음 카메라가 연결되자마자 "5초 동안 영상이 없음"이 된다. 5초(끊김), 2분(화이트 밸런스), 10초(다시 연결), 2초(받은 초당 장수)를 재는 코드는 `cameraUsecase/`에 있고, 테스트는 시각을 지어서 넣는다. 다시 연결하는 시도 한 번의 5초(명세 3.4의 3)는 `ICameraNetwork::Open`의 `timeout`으로 내려간다.
- `SettleNext`는 일 하나만 하고 돌아온다. 네 대를 잇달아 체크해도 그 사이에 넣은 `CSetCapture::Run`이 차례를 얻는다.
- 밝기 분포는 `Tick`이 고른 카메라의 가장 새 장으로 계산한다. 지난번에 계산한 장과 같으면 건너뛴다. 그래서 1초에 네 번까지 고치고, 영상이 더 느리면 영상마다 고친다(명세 5.4의 1).
- 화이트 밸런스 「한 번 맞추기」는 시작만 하고 돌아온다. 끝났는지와 2분이 지났는지는 `Tick`이 본다(명세 5.2의 2와 4). 카메라가 이미지 두 장에 한 칸씩 고치므로 초당 1장이면 1분이 넘을 수 있다. 「그만」은 `CCameraTuning::StopBalance`다(명세 5.2의 3).

**화면 스레드로 넘기는 방법**

- 관찰자 포트 다섯은 `screen/CCameraEvents` 하나가 구현한다. 받은 값을 복사해 `QMetaObject::invokeMethod(…, Qt::QueuedConnection)`으로 넘기고 바로 돌아온다. 화면 스레드에서 같은 이름의 Qt 시그널을 내보내고, 뷰모델과 모델이 그것을 받는다. 관찰자 안에서 `cameraUsecase/`의 객체를 부르지 않는다.
- 관찰자 포트를 뷰모델이 직접 구현하지 않는 까닭: 관찰자는 유스케이스의 객체보다 먼저 있어야 하고(생성자가 받는다), 뷰모델은 유스케이스의 객체를 받아야 한다. `CCameraEvents`는 아무것도 받지 않으므로 먼저 만들 수 있다.
- 영상은 이 길을 지나지 않는다. `IFrameObserver::OnFrame`이 SDK의 스레드에서 `CFrameRouter`를 부르고, `CFrameRouter`는 카메라마다 가장 새 장 하나만 두고 그 카메라를 그리는 `CVideoItem`에 `update()`를 요청한다. `CVideoItem::updatePaintNode`가 그 장을 텍스처로 올린다. 픽셀을 복사하지 않고 감싼 `cv::Mat` 한 장을 그리는 데 든 시간의 가운데 값은 흑백이 2MP 1.6ms, 12MP 7.0ms였고, BGR 3채널(`QImage::Format_BGR888`)이 2MP 1.5ms, 5MP 3.6ms, 12MP 8.5ms였다. 가장 긴 값은 12MP BGR의 11.1ms였다. 그리는 일이 밀리면 지난 장은 그려지지 않고 사라진다(명세 4.1의 5).
- 넘기는 `cv::Mat`은 픽셀을 복사하지 않고 함께 쓴다. `devices/camera`가 장마다 새로 만들고, 넘긴 뒤에는 아무도 고치지 않는다.
- 고른 카메라는 `CCameraDeskViewModel`이 누른 즉시 바꿔 보여주고, 그다음에 `CCameraRoster::Select`를 카메라 스레드에 넣는다. 설정 칸은 `CCameraSettingsViewModel`이 카메라마다 받아 둔 값으로 그린다. 그래서 카메라 스레드가 바빠도 1초 안에 바뀐다(명세 8.3의 2).
- 슬라이더를 끄는 동안의 값은 `CCameraSettingsViewModel`이 설정마다 가장 새 값 하나만 두고, 앞에 넣은 작업이 끝나면 그 값으로 다음 작업을 넣는다. 손을 뗀 때의 값은 반드시 넣는다(명세 5.1의 6). 보내는 간격 0.1초(명세 5.1의 6)는 이 클래스의 상수다(`SEND_INTERVAL`).

**끄기 (명세 9.3)**

창이 닫히는 길은 검사 설계 그대로다(`RequestClose`, `ReadyToQuit`). 카메라 작업 공간은 묻지 않는다. `app.exec()`가 돌아온 뒤 `main.cpp`가 아래 순서로 한다.

1. `CCameraDeskViewModel::BeginShutdown()`이 타이머를 멈추고, 연결 스레드에 `CCameraLink::CloseAll`을 넣는다.
2. 네 `CJobThread`에 `RequestStop()`으로 정지를 모두 건다. 기다리지 않는다.
3. 작업, 카메라 찾기, 카메라, 연결의 순서로 `Shutdown()`을 부른다. 그다음에 뷰모델, `cameraUsecase/`의 객체, 카메라 어댑터의 순서로 없앤다.

- 정지를 먼저 모두 거는 까닭: 차례로 걸면 찾기가 멈추는 3초(검사 명세 8.3의 1)와 카메라를 끊는 시간이 더해진다. 지금의 `Shutdown()`은 걸고 기다리는 것이 하나다(`visionInspector/screen/JobThread.cpp:68-75`).
- `CloseAll`을 정지보다 먼저 넣는 까닭: 정지가 걸린 뒤에 넣은 작업은 돌지 않는다(`visionInspector/screen/JobThread.cpp:56-59`). 넣어 둔 작업은 정지가 걸려도 모두 돈다.
- 묶음을 찍는 중이면 `CSetCapture::Run`이 먼저 넣은 작업이므로 저장까지 마친 뒤에 `CloseAll`이 돈다(명세 9.3의 3). `Run`은 정지 토큰을 받지 않는다.
- `CloseAll`은 카메라마다 스레드를 따로 써서 함께 끊는다. 끊는 데 한 대에 0.4~0.7초, 케이블이 빠진 카메라는 1.4초가 걸렸다(실제 카메라, 명령 하나를 0.2초씩 두 번 기다릴 때). 케이블이 빠졌지만 아직 연결 끊김이 되지 않은 카메라는 그 앞에 값을 되돌리려다 `TimedOut`을 받는 0.4초가 더 들어 약 1.8초다. 가진 네 대(명세 11.2)로는:

| 끌 때의 카메라 | 차례로 끊으면 | 함께 끊으면 |
|---|---|---|
| 네 대 모두 답한다 | 약 2~3초 | 0.9초(값을 되돌리는 것까지 잰 값) |
| 한 대의 케이블이 방금 빠졌다 | 약 4초 | 약 1.8초 |
| 스위치와 컴퓨터 사이의 케이블이 방금 빠졌다. 스위치가 하나라 네 대가 함께 답하지 않는다 | 약 7초. 5초를 넘는다 | 약 1.8초 |

- 그래서 함께 끊는 쪽을 둔다. 이 부분은 가정 8에 기댄다(확인함).
- 연결 끊김인 카메라의 끊긴 연결은 끊김을 안 때 연결 스레드가 바로 없앤다(`DropTask`). 끌 때까지 들고 있지 않는다.
- 값을 되돌리다가 `TimedOut`을 받으면 그 카메라에는 더 보내지 않고 끊는다.

### 값의 모델

- 카메라의 값을 가진 곳은 `CCheckedCamera`다. 설정 네 가지의 값과 범위(`CameraSettings`), 처음 연결하기 전의 촬영 방식과 초당 장수와 시계를 맞추는 기능, 초당 장수를 쓰는 사람이 바꿨는지를 갖는다.
- 카메라의 값을 바꾸는 길은 `CCheckedCamera`의 세 함수와 화이트 밸런스 맞추기뿐이다. 설정은 `Change`, 촬영 방식은 `Shoot`, 시계를 맞추는 기능은 `SyncClock`이다. 셋 다 `camera_value_changed`를 남긴다(명세 8.4의 2). 맞추기(`StartBalance`)는 카메라가 스스로 두 값을 고치는 것이고, 끝나거나 그만둘 때 바뀐 값을 `User`가 바꾼 것으로 한 번 남긴다. `name`은 데이터 모델 5절의 일곱 가지다: 설정은 `tuning::GetSettingKey`, 촬영 방식은 `shooting_mode`, 시계를 맞추는 기능은 `clock_sync`.
- `Change`는 보낸 뒤 설정 넷의 값과 범위를 모두 다시 읽고(명세 5.1의 5) `ICameraSettingsObserver`에 알린다. 누가 바꿨는지(`ChangedBy`)는 부르는 쪽이 준다. `Shoot`과 `SyncClock`은 언제나 프로그램이 바꾼 것이다.

| 부르는 곳 | 바꾸는 것 | `ChangedBy` |
|---|---|---|
| `CCameraLink` (연결) | 이어서 찍는 방식, 처음 초당 장수, 시계를 맞추는 기능 켜기 (명세 3.2의 5) | `Program` |
| `CCameraTuning::Set`, `LoadPreset`, `HalveFrameRate`, `BalanceOnce` | 노출 시간, 게인, 화이트 밸런스, 초당 장수 (명세 5.1~5.3, 4.3의 4) | `User` |
| `CSetCapture::Run` | 신호로 찍는 방식, 그리고 다시 이어서 찍는 방식 (명세 6.1) | `Program` |
| `CSharedCameraGateway` | 요청할 때만 찍는 방식, 그리고 다시 이어서 찍는 방식 (명세 7절) | `Program` |
| `CCheckedCamera::Reattach` (다시 연결) | 끊기기 전의 값 전부, 이어서 찍는 방식, 시계를 맞추는 기능 켜기 (명세 3.4의 4) | `Program` |
| `CCheckedCamera::Restore` (끊기) | 처음의 촬영 방식, 동시 촬영 신호의 키, 시계를 맞추는 기능, 쓰는 사람이 바꾸지 않은 초당 장수 (명세 3.3의 2) | `Program` |

- 처음 값은 `CCheckedCamera::Create`가 카메라를 바꾸기 전에 읽는다. 다시 연결돼도 `CCheckedCamera`는 같은 객체이므로 처음 값이 남는다(명세 3.4의 5).
- 촬영 방식의 처음 값(`ShootingSetup`)은 카메라가 알려 준 값 그대로다. 프로그램은 뜻을 보지 않고, 되돌릴 때와 로그에만 쓴다. `ShootingSetup` 하나가 명세 3.3의 2의 "촬영 방식, 촬영 신호를 받는 방법과 동시 촬영 신호의 키"다.
- 신호의 키의 처음 값도 `ShootingSetup`에 둔다. 카메라가 읽게 해 주는 둘이 들고, 읽게 해 주지 않는 키는 들지 못한다. 따로 두지 않는 까닭: 읽는 때(카메라를 바꾸기 전)와 되돌리는 때(끊을 때)와 다시 연결돼도 남아야 하는 것이 촬영 방식과 같다.
- 신호의 키는 프로그램이 넣은 적이 있는 카메라에서만 되돌린다. `CCheckedCamera`가 `Shoot(OnSignal)`을 한 번이라도 했는지를 기억하고, `ILiveCamera::RestoreShooting`에 알린다. 읽어 둔 둘은 처음 값으로, 읽게 해 주지 않는 키는 0으로 되돌린다(명세 3.3의 2). 넣은 적이 없는 카메라에서는 키를 건드리지 않는다. 그러지 않으면 동시 촬영을 한 번도 하지 않은 카메라에도 0을 쓰게 된다.
- 로그의 `shooting_mode`에는 촬영 방식과 촬영 신호를 받는 방법만 적는다. 키의 값은 남기지 않는다.
- 연결할 때 세 가지 가운데 하나라도 바꾸지 못하면 연결하지 못한 것이다(명세 3.2의 9). `CCameraLink`가 이미 바꾼 값을 `Restore`로 되돌리고 끊은 뒤, 체크를 풀고 `CameraNotConnected`를 알린다.
- 다시 연결된 뒤 다시 보내지 못한 것(`NotResent`)은 둘로 나뉜다(명세 3.4의 6). 설정은 `CameraValueNotChanged`로 알리고, 시계를 맞추는 기능은 알리지 않고 `clock_sync_not_resent`를 남긴다. 그 기능이 꺼져 있는 카메라의 `ReadClock`은 없음을 돌려주므로, 묶음에서는 시계를 맞추지 못한 카메라가 된다.
- 어느 시계에 맞췄는지(`CCheckedCamera::ReadClock`)는 값의 모델에 두지 않는다. 카메라가 스스로 바꾸는 것이라, 묶음을 찍을 때마다 읽는다(「묶음」).
- 범위는 둘이다. 카메라가 알려 준 범위는 `SettingValue`에 있고, 화면에서 바꿀 수 있는 범위(노출 시간은 1초까지, 초당 장수는 정수)는 `tuning::GetAdjustable`이 거기서 만든다(명세 5.1의 2). 저장한 설정의 값이 범위 안인지는 카메라가 알려 준 범위로 본다(명세 5.3의 7).
- 연결이 끊기거나 검사에 넘겨준 뒤에도 `CameraSettings`는 남는다. 화면은 그 값을 보여주고 바꿀 수 없게 한다(명세 5.1의 8).
- 값 읽기와 쓰기는 1초 안에 돌아온다는 것이 `ILiveCamera`의 약속이다. `devices/camera`가 연결의 `LinkCommandTimeout`과 `LinkCommandRetryCount`로 지킨다. 컴퓨터 쪽의 값이라 카메라에는 남지 않는다(검사 설계의 `devices/`).

### 묶음

`CSetCapture`가 묶음의 폴더와 다음 묶음 번호를 갖는다. 묶음 목록은 화면의 `CSetListModel`이 갖는다.

1. `Request()`(카메라 스레드, 누른 때): `CCameraRoster::BeginSet`이 그때 연결됨인 카메라를 묶음의 카메라로, 그 밖의 체크한 카메라를 빠진 카메라로 정한다(명세 6.3의 1). 연결하는 중인 카메라가 있으면 정하지 않고, 찍지 않는다(명세 6.1의 1). 이때부터 `Run`이 끝날 때까지 "찍는 중"이고, `CCameraRoster::Use`는 false를, `TakeLinkTask`는 없음을 돌려준다.
2. `Run(지금)`(연결 스레드): `CCameraRoster::UseSet` 안에서 남은 공간 확인 → 새 폴더가 필요하면 만들고 목록을 비움 → 카메라마다 신호로 찍는 방식으로 바꾸고 어느 시계에 맞췄는지 읽음 → `ICameraNetwork::SendSignals` → 5초까지 카메라마다 `WaitForImage` → 시계에 번호를 붙임 → 저장 → `sets.csv`에 더함 → 이어서 찍는 방식으로 되돌림 → 목록에 더함. 그다음 `EndSet`. `UseSet`이 false면(프로그램이 끝나면서 카메라를 이미 내놓았다) 폴더도 만들지 않고 `EndSet`만 한다.
   - 촬영 방식을 바꾸는 일과 되돌리는 일은 카메라마다 스레드를 따로 써서 함께 한다(가정 8, `CCameraLink::CloseAll`과 같은 방법). 한 대에 0.3~0.55초가 걸려서, 네 대를 차례로 바꾸면 누르고 1.4~2.1초 뒤에, 함께 바꾸면 0.6초쯤 뒤에 찍힌다(실제 카메라로 잼).
   - 새 폴더의 이름은 폴더를 만드는 때의 시각이다. 첫 신호(`requested_at`)보다 조금 이르다.
   - 기다린 시간은 시계를 읽지 않고 안다. 이미지가 왔으면 `receivedAt`에서 `sentAt`을 뺀 것, 시간이 다 되도록 오지 않았으면(`TimedOut`) 기다리게 한 시간이다. 그 밖의 실패(받은 이미지를 바꾸지 못했다)는 시간이 다 되기 전에 돌아오므로 이때만 시계를 읽는다. 그러지 않으면 이미지 하나가 깨졌을 때 아직 오는 중인 나머지를 기다리지 않는다. 다음 카메라는 5초에서 지금까지 기다린 시간을 뺀 만큼만 기다리고, 남은 시간이 0이면 이미 와 있는 이미지만 받는다. 그래서 두 대가 오지 않아도 모두 5초이고, 가짜로 테스트된다.
3. 새 폴더가 필요한지는 `SetParty::checkRevision`이 지난 폴더를 만든 때와 다른지로 안다. 연결 끊김과 검사 중은 이 값을 바꾸지 않는다(명세 6.2의 4~5). 묶음의 카메라와 한 잠금 안에서 읽으므로, 그 사이에 체크가 바뀌어 둘이 어긋나는 일이 없다.
4. `BeginSet`은 카메라를 잡지 않고 "찍는 중"이라는 것만 적는다. 잡는 것은 `UseSet`이 도는 동안뿐이다. 그래서 `Request` 뒤에 프로그램이 꺼져 `Run`이 돌지 못해도 `TakeAll`이 영원히 기다리지 않는다.
5. 찍는 동안 `CCameraWatch::Tick`은 아무것도 알리지 않는다. 화면은 누르기 전에 잰 받은 초당 장수와 포트의 받는 양을 그대로 보여준다(명세 6.1의 4). 빈 목록을 알리면 도구 모음이 "쓰는 포트 없음"으로 바뀐다. 다 찍은 뒤의 5초(명세 3.4의 1)는 `EndSet`에 넘긴 때부터 잰다.

**누른 때의 차례 (명세 5.1의 6, 6.1의 2, 9.3의 3)**

- `CCameraDeskViewModel::CaptureSet`은 먼저 `CCameraSettingsViewModel::SendWaiting`으로 손을 뗀 슬라이더의 보내지 않은 값을 카메라 스레드에 넣고, 그 뒤에 `CSetCapture::Request`를 넣는다. 찍는 동안 `CCameraRoster::Use`가 false라, 나중에 넣으면 그 값이 사라진다.
- `Request`가 true면 같은 작업 안에서 연결 스레드에 `CSetCapture::Run`을 넣는다. 화면 스레드를 거치지 않으므로, `Request`가 돈 뒤에 창을 닫으면 `Run`이 `CloseAll`보다 앞선다.
- 창을 닫은 때에 `Request`가 아직 돌지 않았으면 그 묶음은 찍지 않는다. `Run`이 `CloseAll` 뒤에 서거나 아예 들어가지 못하지만, 어느 쪽이든 프로그램은 끝난다(위의 4).
- 찍는 중에 알림의 「초당 장수 반으로 낮추기」를 누르면 `CCameraDeskViewModel`이 기억해 두었다가 찍기가 끝난 뒤에 낮춘다. 「동시 촬영」을 누르고 단추가 잠기기 전의 틈에 눌러도 같다. 바로 넣으면 알림만 사라지고 낮춰지지 않는다.

**신호 (명세 6.1의 2)**

- 신호를 보낼 포트와 그 순서는 `cameraUsecase/`가 정한다. `BeginSet`이 묶음의 카메라가 있는 포트를 포트 번호의 순서로 주고(`SetParty::portIds`), `CSetCapture`가 그것을 그대로 `SendSignals`에 넘긴다. 포트가 둘이면 신호도 둘이라는 것은 이제 명세가 정한 동작이므로 어댑터에 숨기지 않는다.
- `SendSignals`는 받은 포트마다 신호 하나를 받은 순서로 잇달아 보낸다. 한 번의 부름이라 `CCameraHub`의 잠금을 쥔 채로 보내고, 두 신호 사이에 다른 스레드의 찾기가 끼어들지 못한다.
- `requested_at`은 첫 신호를 보낸 때다(명세 6.5). `SendSignals`는 첫 신호를 보내기 바로 전에 `onSending`을 한 번 부르고, `CSetCapture`가 그 안에서 `IClock::Now()`를 읽고 `set_requested`를 남긴다. `SendSignals`를 부르기 전에 읽으면, 다른 스레드의 찾기가 포트를 쓰고 있을 때 그것을 기다린 시간만큼 이르게 적힌다.
- `set_image_received`의 `received_at`(데이터 모델 5절)은 `requested_at`에, 첫 신호를 보낸 때(`onSending`이 받는 `sentAt`)부터 그 장을 받은 때(`CameraFrame::receivedAt`)까지의 시간을 더한 것이다. 둘 다 `ICameraNetwork`의 구현이 같은 시계로 잰 것이다. 적는 꼴은 `requested_at`과 같다.

**시계 (명세 1.2, 6.4의 2~3, 6.5)**

- 어느 시계에 맞췄는지는 카메라마다 `CCheckedCamera::ReadClock`으로 읽는다. 돌려주는 값은 카메라가 알려 준 시계의 이름 그대로이고, 맞추지 못했으면 없음이다. 프로그램은 두 이름이 같은지만 본다. 맞춘 카메라도 이따금 1~3초 동안 없음을 돌려준다(명세 6.4의 2).
- 묶음 안의 번호(`sets.csv`의 `clock`, `SetShot::clockNumber`)는 `sets::NumberClocks`가 붙인다. 이미지를 받은 카메라를 줄의 순서로 보면서 처음 나온 시계에 1, 다음에 처음 나온 시계에 2를 붙인다(데이터 모델 4절). 시계의 이름은 묶음 목록에도 파일에도 남기지 않는다.
- 촬영 시각의 차이는 `sets::MeasureSpread` 하나가 계산한다. 촬영 시각은 노출을 시작한 때이고 카메라는 노출이 끝난 때를 적으므로, 카메라마다 적힌 시각(`SetShot::cameraTimeNs`)에서 찍을 때의 노출 시간(`SetShot::exposureMs`)을 뺀 것을 견준다(명세 6.4의 2). 같은 번호끼리만 재고, 둘 이상의 시계에 나뉘었는지도 함께 돌려준다. `screen/CSetListModel`이 그것으로 묶음의 글과 목록의 머리를 만든다.
- 머리의 "가장 큰 값"과 "시계가 다른 카메라 사이는 재지 못함"은 `CSetListModel`이 차이를 보여주는 묶음, 곧 빠진 카메라가 없는 묶음의 `SetSpread`만으로 정한다(명세 6.4의 3). 빠진 카메라가 있는 묶음은 "<수>대만"을 보여주고 머리에는 들지 않는다.
- 두 배선(명세 11.3의 1~5와 6)에서 코드가 다르게 도는 곳은 없다. 네 대를 스위치 하나로 포트 하나에 이으면(1~5) 포트도 시계도 하나이고, 스위치 두 개에 2대씩 나눠 포트 둘에 이으면(6) 포트가 둘이고 시계가 둘이다.

**저장**

- 이미지의 저장은 `ICaptureStore::Save`를 그대로 쓴다. 경로의 규칙(`<폴더>/<시리얼 번호>-<번호>.bmp`), 형식, 쓰다 만 파일을 남기지 않는 것이 실시간 캡처와 같은 함수다(명세 6.2의 1, 3). 남은 공간도 `GetAvailableBytes` 그대로다.
- 폴더는 `CreateFolder`를 쓸 수 없다. 부를 때마다 카메라 한 대의 새 시각 폴더를 만들기 때문이다(`visionInspector/storage/CaptureStore.cpp:113-117`). 시각 폴더 하나와 그 아래 카메라마다의 폴더를 만드는 `CreateSetFolder`를 더한다. 새 폴더를 시작할 때 체크한 카메라 모두의 폴더를 한 번에 만들고, 이미지가 한 장도 저장되지 않은 카메라의 폴더는 빈 채로 남는다(명세 6.2의 7).
- `sets.csv`는 포트를 따로 둔다(`ISetRecordWriter`). 결과 CSV가 `ICaptureStore`와 다른 포트인 것과 같다.
- 묶음 목록의 한 줄(`SyncSet`)은 번호, 첫 신호를 보낸 때, 카메라마다의 파일 경로와 빠진 까닭과 시계의 번호와 카메라가 적은 시각과 찍을 때의 노출 시간과 게인만 갖는다. 픽셀은 갖지 않는다. 화면 쪽 사본도 그렇다(명세 6.4의 6).
- 묶음의 이미지는 화면이 파일에서 읽는다. 지금의 `CImageProvider`와 `MakeImageUrl`을 그대로 쓴다(`image://inspection/…`). 읽지 못하면 빈 이미지가 오고 `SetView.qml`이 "읽지 못함"을 보여준다(명세 6.4의 4).
- 찍을 때의 노출 시간과 게인은 `CCheckedCamera::GetSettings`의 값이다. 찍는 중에는 값을 바꿀 수 없으므로 카메라에 다시 묻지 않는다.

### 메모리 (명세 6.4의 6, 8.3의 3)

- 영상은 카메라마다 가장 새 장 하나만 남는다. 갖는 곳은 `CFrameFeed`(밝기 분포와 마지막 영상)와 `CFrameRouter`(그리기)이고, 둘은 같은 픽셀을 함께 쓴다. 텍스처는 `CVideoItem`마다 하나다.
- `devices/camera`는 받은 장을 쌓지 않는다. 이어서 찍는 동안에는 장마다 함수로 넘기고, 요청하거나 신호로 찍는 동안에는 기다리는 한 장만 둔다. 지금의 `CGigECamera`는 받은 장을 끝이 없는 큐에 넣는다(`devices/camera/GigECamera.cpp:281-295`).
- 묶음의 `cv::Mat`은 저장이 끝나면 버린다.

### 확인하지 못한 것에 기대는 코드

명세 13.1의 아홉 가지다. 번호와 상태는 그 표와 같다. 확인은 2026-12-29와 30일, 3은 2027-01-02에 가진 GigE 카메라 4대를 스위치 하나로 포트 하나에 이어 놓고 했다. 가정마다 그것에 기대는 코드가 아래 한 곳에 있다. 모두 확인됐으므로 미룰 코드는 없다.


| | **가정** | 상태 | 기대는 코드가 모인 곳 | 틀리면 |
|---|---|---|---|---|
| 1 | 카메라가 동시 촬영 신호를 받는다 | 확인함. 50번 보내 4대가 모두 찍었다 | `devices/camera`의 `CCameraConnection::Start(CaptureMode::OnSignal)`과 `CCameraHub::SendSignals`. 포트로는 `ILiveCamera::Shoot(OnSignal)`, `ICameraNetwork::SendSignals` | — |
| 2 | 카메라들의 시계를 맞출 수 있고, 카메라가 어느 시계에 맞췄는지 알려 주며, 이미지에 시각을 적는다 | 확인함. 켜고 약 22초 뒤에 4대가 한 시계에 맞췄다. 그 뒤에도 이따금 1~3초 놓친다. 이미지에 적는 시각은 노출이 끝난 때다 | `devices/camera`의 `CCameraConnection::ReadClockSync`, `WriteClockSync`, `ReadClock`과 `GrabbedFrame::timestampNs`. 포트로는 `ILiveCamera`의 같은 이름의 세 함수와 `CameraFrame::cameraTimeNs`. 적힌 시각에서 노출 시간을 빼는 곳은 `sets::MeasureSpread` | — |
| 3 | 같은 시계에 맞춘 카메라들을 신호 하나로 찍으면 촬영 시각의 차이가 1ms 이하다 | 확인함. 100묶음 가운데 잴 수 있었던 92묶음에서 0.05~0.58ms였다 | 코드가 기대지 않는다. 목표 값은 `sets::TARGET_SPREAD_MS` 하나다 | 그 상수와 명세 |
| 4 | 초당 장수를 바꿀 수 있다 | 확인함 | `CCameraConnection`의 `CameraValueId::FrameRate` 읽기와 쓰기. 규칙은 `tuning::GetInitialFrameRate`, `tuning::HalveFrameRate` | — |
| 5 | 한 대에 초당 20MB씩이면, 4대를 포트 하나로 볼 때 받지 못한 장이 없다 | 확인함. 합쳐 61MB/s이고, 그대로 17분을 보는 동안 받지 못한 장이 없었다. 포트 하나는 117MB/s까지 빠짐없이 날랐다 | `tuning::INITIAL_BYTES_PER_SECOND` | — |
| 6 | 받지 못한 장수를 알 수 있다 | 확인함. 포트를 넘치게 하면 이미지 번호의 빈 곳이 빠진 장수와 같다. SDK가 세는 `StreamLostFrameCount`는 0에 머문다 | `CCameraConnection::ReadLostFrameCount`. 포트로는 `ILiveCamera::ReadLostFrameCount` | — |
| 7 | 찾는 동안 연결됨인 카메라의 영상이 끊기지 않는다 | 확인함. 다섯 번 찾는 동안 빠진 장이 없었다. 한 번에 1.7초다 | `CCameraHub::Find`와 `Open`. 둘 다 다른 카메라가 영상을 보내는 포트에서 카메라 목록을 새로 읽는다(`devices/camera/GigEUtil.cpp:91`) | — |
| 8 | 한 카메라에 연결하거나 끊는 동안에도, 검사가 한 카메라로 찍는 동안에도, 다른 카메라의 값을 읽고 쓸 수 있다. 설계에서는 "서로 다른 카메라의 SDK 함수를 다른 스레드에서 함께 불러도 된다"이다 | 확인함 | `CCameraHub`의 잠금(「스레드」) | — |
| 9 | 카메라가 알려 주는 게인의 숫자에 0.1을 곱하면 dB다 | 확인함. 숫자 60이 5.9~6.0dB였다 | `CCameraConnection`의 `CameraValueId::GainDb` 읽기와 쓰기. 곱하는 수가 여기 한 곳에 있다 | — |

확인하면서 알게 된 것 가운데 설계에 닿는 것:

- **이미지에 적힌 시각은 노출이 끝난 때다.** 촬영 시각은 노출을 시작한 때이므로(명세 6.4의 2), `sets::MeasureSpread`가 적힌 시각에서 그 카메라의 노출 시간을 뺀 뒤에 견준다. `CameraFrame::cameraTimeNs`, `SetShot::cameraTimeNs`, `sets.csv`의 `camera_time`은 카메라가 적은 시각 그대로다(명세 6.5).
- **`ReadClock`의 속**: 카메라의 `PtpDataSetLatch`를 실행한 뒤 `PtpStatus`가 Master나 Slave면 `PtpGrandmasterClockID`의 글을 돌려주고, 아니면 없음이다. 한 시계에 맞춘 4대가 같은 글을 줬다.
- **시계를 맞추는 데 약 22초가 걸린다.** 켜고 약 10초는 어느 카메라도 맞추지 못한 때이고, 그 뒤 몇 초는 카메라마다 스스로를 시계로 삼는 때다. 그동안 찍은 묶음은 명세 6.4의 2대로 "—"이거나 둘 이상의 시계로 보이고, 뒤의 경우에는 포트가 하나여도 머리에 "시계가 다른 카메라 사이는 재지 못함"이 보인다(명세 6.4의 3). 다시 연결된 카메라도 같다. 코드가 따로 다루지 않는다.
- **촬영 신호를 받는 방법(`TriggerSource`)은 촬영 방식(`TriggerMode`)이 On인 동안에만 쓸 수 있다.** 바꾸는 순서는 `CCameraConnection::Start`와 `WriteTrigger`가 지킨다(「공개 인터페이스」의 `devices/`).
- 신호를 받게 하려면 카메라에 키 셋(`ActionDeviceKey`, `ActionGroupKey`, `ActionGroupMask`)을 넣는다. `ActionDeviceKey`는 쓰기만 되어 처음 값을 읽을 수 없다. 그래서 끊을 때 뒤의 둘은 읽어 둔 처음 값으로, `ActionDeviceKey`는 0으로 되돌린다(명세 3.3의 2, 「값의 모델」). 시험한 4대는 뒤의 둘이 처음에 0이었다.
- **답하지 않는 카메라에 명령을 보내면 SDK는 GenTL의 통신 오류(`GC_ERR_IO`, -1010)를 준다.** 시간 초과(`GC_ERR_TIMEOUT`)가 아니다. `devices/camera`는 이것을 `TimedOut`으로 옮긴다.
- **이미지 번호(`IStStreamBufferInfo::GetFrameID`)는 카메라가 촬영을 시작할 때마다 새로 매긴다.** `ReadLostFrameCount`는 연결한 뒤의 빈 곳을 모두 더한 것이고, `Start`를 다시 불러도 0으로 돌아가지 않는다.
- 촬영 방식과 받는 방법은 영상을 받는 중에도 쓸 수 있다(4대 모두). 그래서 `WriteTrigger`는 받기를 멈추지 않는다.
- 노출 시간을 늘리면 카메라가 초당 장수를 스스로 낮추고, 노출 시간을 되돌리면 초당 장수도 돌아온다. `CCheckedCamera::Change`가 설정 넷을 모두 다시 읽으므로 화면은 맞는 값을 보여준다(명세 5.1의 5).
- 케이블이 빠졌다 꽂힌 카메라는 전원이 다시 켜져 값이 카메라에 저장된 것으로 돌아간다. 꽂은 뒤 연결되기까지 14.7초였다. `Reattach`가 값을 다시 보내는 까닭이다(명세 3.4의 4).
- 신호를 보내는 데(`ActionCommand`의 실행) 0.1~0.4ms가 걸렸다. 포트가 둘이면 두 신호는 적어도 그만큼 벌어진다고 본다. 포트 둘로는 재지 않았다.

그 밖의 것:

- 가정 2의 "어느 시계에 맞췄는지"는 카메라가 알려 주는 글 하나(`ReadClock`)로만 건너온다. `cameraUsecase/`는 `PtpStatus` 같은 카메라의 말을 모른다.
- 카메라를 포트 둘에 따로 꽂으면 신호는 포트마다 하나씩 나가고 카메라들의 시계는 포트마다 따로 맞춰진다. 명세가 이것을 받아들였으므로(6.1의 2, 6.4의 2) 설계가 풀 일은 남지 않았다. 두 포트의 신호가 실제로 얼마나 어긋나는지는 서로 다른 시계라 프로그램이 재지 못한다.
- 13.3의 1(다른 프로그램이 쓰는 카메라)은 `CameraInfo::bInUse` 하나에 모인다. `IStDeviceInfo::GetAccessStatus`(`IStDevice.h:103`)가 `DEVICE_ACCESS_STATUS_READONLY`나 `DEVICE_ACCESS_STATUS_BUSY`이면 true다. 확인했다: 다른 프로그램이 제어하는 카메라 4대가 모두 `READONLY`로 나왔고, 아무도 쓰지 않는 카메라는 `READWRITE`, 이 프로그램이 연결한 카메라는 `OPEN_READWRITE`였다. `NOACCESS`는 주소가 달라 닿지 않는다는 뜻이고, 연결할 때 주소를 바꾸므로(검사 명세 5.2의 3) 사용 중이 아니다.
- 13.3의 2(포트의 연결 속도)는 `net::ReadLinkSpeed` 하나에 모인다. 읽는 방법은 확인했다. `getifaddrs`로 그 주소의 어댑터 이름을 찾고, `sysctl`의 `NET_RT_IFLIST2`로 `if_msghdr2::ifm_data.ifi_baudrate`를 읽는다. USB 이더넷 어댑터에서 1000Mbit/s가 나왔다. 값이 0이거나 그 주소의 어댑터가 없으면 없음이고, 화면은 받는 양만 보여준다.

### 테스트

**가짜 카메라는 두 곳에 있다.**

| 가짜 | 곳 | 대신하는 것 | 흉내 내는 것 |
|---|---|---|---|
| `CFakeCameraNetwork`, `CFakeLiveCamera` | `visionInspector/tests/support/` | `ICameraNetwork`, `ILiveCamera` | 카메라 아홉 대와 포트 둘. 찾기의 결과와 실패와 30초 넘김, 사용 중인 카메라. 연결 실패와 느린 연결, 볼 수 없는 픽셀 형식. 테스트가 시킬 때 장을 보내고, 시키지 않으면 보내지 않는다(연결 끊김). 값의 범위, 한 값을 따라 바뀌는 다른 값, 받지 않는 값, 응답 없음(`TimedOut`). 끝나지 않는 화이트 밸런스. 받지 못한 장수. 시계를 맞추는 기능의 켜짐과 꺼짐, 켤 수 없는 카메라, 카메라마다 맞춘 시계(없음 포함). 신호를 받은 포트의 카메라마다 한 장(촬영 시각 포함)을 내고, 정해 둔 카메라는 내지 않는다. 신호를 보낸 포트의 순서를 포함해 부른 순서를 적어 둔다 |
| `CFakeCamera`, `CFakeSystem` (기존, 넓힌다) | `devices/tests/unit/camera/` | SDK의 인터페이스 | 위와 같은 것을 SDK의 노드와 콜백으로. `CCameraHub`와 `CCameraConnection`을 테스트한다 |

- 그 밖의 새 가짜: `CFakePresetRepository`, `CFakeSetRecordWriter`, 관찰자 포트의 가짜 여섯. `CFakeCaptureStore`는 `CreateSetFolder`를 더한다. 포트마다 하나만 둔다(검사 설계).
- `cameraUsecase/`의 테스트는 스레드도 기다림도 없이 돈다. 유스케이스의 함수를 테스트가 차례로 부르고, 시각은 지어서 넣는다. 여러 스레드가 `CCameraRoster`를 함께 쓰는 것(`Lend`가 기다리는 것 등)만 스레드를 쓴다.
- 명세 11.1의 1은 `tests/integration/CameraWorkspace_test.cpp`가 가짜 카메라 아홉 대, 진짜 유스케이스와 `storage/`, 임시 폴더로 확인한다. 화면은 `tests/integration/screen/tst_Camera*.qml`이 같은 가짜 위의 뷰모델로 확인하고, 창의 그림을 `build/screenshots/`에 남긴다.
- 켠 프로그램(`Launch_test.cpp`)은 지금처럼 데이터셋 모드로만 켠다. 카메라 작업 공간으로 켜면 진짜 네트워크를 찾기 때문이다. 마지막 작업 공간이 카메라인데 SDK가 없는 경우(명세 9.2의 2)는 `CStartup`의 테스트가 확인한다.

**실제 카메라로만 확인할 수 있는 것.** 자동 테스트에 넣지 않는다.

완성된 프로그램으로 확인했다(2026-12-30과 2027-01-01, 네 대를 스위치 하나로 포트 하나에 이음):

- 명세 11.2의 1~7
- 끄기가 5초 안에 끝난다(명세 9.3의 2). 네 대를 연결한 채 0.7초, 한 대의 케이블을 뽑은 직후 1.9초, 스위치와 컴퓨터 사이의 케이블을 뽑은 직후 0.5초, 연결하는 중 0.5초 안팎
- 케이블이 빠진 카메라에 값을 보내면 0.5초 안에 `TimedOut`으로 끝난다
- 카메라를 꽂은 포트의 연결 속도가 1000Mbit/s로 맞게 나온다(명세 13.3의 2)
- 촬영 방식을 바꾸는 데 한 대에 0.3~0.55초가 걸린다. 묶음 하나마다 두 번 든다

카메라 코드(`CCameraHub`, `CCameraConnection`)만으로 확인했다(2027-01-02, 같은 배선):

- 네 대의 촬영 방식을 함께 바꾸면 0.5초, 차례로는 1.4~2.1초다. 되돌리는 데는 함께 0.7초, 차례로 1.6~2.1초다
- 영상을 받는 중에도 시계를 맞추는 기능을 끄고 켤 수 있다. 끊을 때(`CCheckedCamera::Restore`)가 이것에 기댄다
- 신호 20번에 네 대의 이미지가 모두 왔고, 촬영 시각의 차이는 0.04~0.48ms였다. 누른 때부터 신호까지 0.6초쯤이다
- 다른 스레드가 쉬지 않고 찾는 동안에는 신호가 포트를 1.1~1.5초 기다렸다. 이미지는 모두 왔다
- 촬영 방식, 신호의 키, 시계를 맞추는 기능, 초당 장수가 모두 처음 값으로 돌아갔다

아직 확인하지 않았다:

- 명세 11.3의 1~6. 1~5는 위와 같은 배선으로, 6은 스위치 두 개에 2대씩 나눠 포트 둘에 이어서 한다
- 가정 3은 100묶음으로 다시 잰다(명세 11.3의 2)
- 명세 11.3의 6의 배선에서 포트마다 시계가 따로 맞춰지는지와, 그때 `ReadClock`이 포트마다 다른 글을 주는지. 한 포트에서만 확인했다
- 같은 배선에서 포트 둘에 신호 둘을 잇달아 보내는 데 걸리는 시간. 포트 사이의 어긋남은 프로그램이 재지 못한다(명세 6.4의 2)
- 네 칸을 함께 그리는 시간. 한 칸씩만 쟀다. 네 대를 보는 동안 프로그램 전체가 코어 하나의 40%쯤을 썼다

## 공개 인터페이스

### 공통 규칙

검사 설계의 공통 규칙 그대로다. 인터페이스(`I…`)는 순수 가상 함수와 가상 소멸자만 갖고 아래에는 함수만 적는다. 예상한 실패는 `std::optional`이나 `std::expected`로 돌려준다. 함수의 인자는 5개까지다.

시각은 둘을 쓴다. 파일과 화면에 적는 때는 `LocalTime`(`IClock`)이고, 길이를 재는 때는 `std::chrono::steady_clock::time_point`다. 아래에서 `TimePoint`는 뒤의 것이다.

### usecase/, inspection/에서 바뀌는 것

```cpp
// inspection/LocalTime.h — 맨 끝에 더한다. 자리로 채우던 코드가 그대로 빌드된다
struct LocalTime
{
    // … 있던 일곱 값
    int iMillisecond = 0; // 0~999. 시각 이름과 초까지 적는 파일은 이 값을 쓰지 않는다
};

// usecase/Workspace.h — 명세 2절
enum class Workspace { Inspect, Camera };
[[nodiscard]] std::string_view GetWorkspaceName(Workspace workspace) noexcept; // "inspect", "camera". 설정 파일이 쓴다 (데이터 모델 2절)

// usecase/Settings.h — 더하는 것
struct Settings
{
    // … 있던 네 값
    Workspace workspace = Workspace::Inspect; // 마지막에 쓴 작업 공간
};

// usecase/SettingsKeeper.h — 더하는 것. 약속은 다른 Set…과 같다
void SetWorkspace(Workspace workspace);

// usecase/Startup.h — 더하는 것
struct StartupOutcome
{
    // … 있던 값
    // 켤 작업 공간 (명세 9.2). 저장된 값이 Camera여도 SDK가 없는 프로그램이면 Inspect이고, 이때 저장된 값은 바꾸지 않는다 (데이터 모델 2절)
    Workspace workspace = Workspace::Inspect;
};

// usecase/ICaptureStore.h — 더하는 것. 명세 6.2의 2~3
// <저장 위치>/<시각 이름>[-2, -3, …]을 만들고 그 아래에 카메라 이름마다 폴더를 만든다. 돌려주는 값: 시각 폴더.
// 카메라의 이미지는 Save(시각 폴더 / 카메라 이름, 시리얼 번호, 묶음 번호, 이미지)로 저장한다
[[nodiscard]] virtual std::expected<std::filesystem::path, StorageFailure> CreateSetFolder(const LocalTime& startedAt, std::span<const std::string> cameraNames) = 0;
```

`ICameraGateway`와 `IConnectedCamera`는 시그니처가 그대로이고 약속이 넓어진다.

- `Find`: 찾은 결과가 두 작업 공간의 목록에 함께 들어간다. 연결됨인 카메라의 영상을 끊지 않는다(가정 7).
- `Connect`: 그 카메라가 카메라 작업 공간에서 연결됨이면 새로 연결하지 않고 넘겨받는다. 연결하는 중이거나 묶음을 찍는 중이면 그 일이 끝날 때까지 `timeout` 안에서 기다린다. 어느 쪽이든 그 뒤로는 요청할 때만 찍는다. 연결 끊김이면 기다리지 않고 `Failed`를 돌려준다(명세 7의 8).
- `IConnectedCamera`를 없애면: 넘겨받은 카메라는 돌려주고, 스스로 연결한 카메라는 끊는다.

### cameraUsecase/ — 주고받는 값

```cpp
// cameraUsecase/CameraStatus.h — 명세 1.2의 표
enum class CameraStatus { Found, Connecting, Connected, Lost, InUse, Inspecting };

// cameraUsecase/NetworkSurvey.h — 찾기 한 번의 결과
struct FoundCamera
{
    CameraDescriptor camera;
    std::string sPortId;  // 이 카메라를 찾은 포트. PortInfo::sId
    bool bInUse = false;  // 다른 프로그램이 쓰고 있다 (명세 3.1의 7)
};
struct PortInfo
{
    std::string sId;
    std::string sName;                          // 이 이름의 순서로 번호를 붙인다 (명세 1.2)
    std::optional<uint64_t> linkBitsPerSecond;  // 연결 속도. 알 수 없으면 없음 (명세 4.3의 6)
};
struct NetworkSurvey
{
    std::vector<FoundCamera> cameras; // 순서는 정하지 않는다. 한 카메라가 여러 번 나올 수 있다
    std::vector<PortInfo> ports;      // 카메라를 찾은 포트
};

// cameraUsecase/CameraFormat.h
enum class PixelKind { Mono8, Bayer8, Other }; // 명세 1.1의 2. Other는 볼 수 없다
struct CameraFormat
{
    int iWidth = 0;
    int iHeight = 0;
    PixelKind kind = PixelKind::Other;
    std::string sPixelFormat;  // 카메라가 알려 준 이름. 알림에 넣는다
    size_t bytesPerFrame = 0;  // 카메라가 한 장으로 보내는 바이트 수 (명세 4.3의 1, 5)
    bool operator==(const CameraFormat&) const = default;
};

// cameraUsecase/CameraSettings.h
enum class CameraSetting { Exposure, Gain, FrameRate, BalanceRed, BalanceBlue };
struct SettingValue
{
    double value = 0.0;   // Exposure: ms, Gain: dB, FrameRate: 초당 장수. 카메라가 쓰는 값 그대로.
                          // Balance…: 카메라가 알려 준 숫자 그대로. 비율이 아니고 범위가 모델마다 다르다 (명세 5.2의 1)
    double minimum = 0.0; // 카메라가 알려 준 범위
    double maximum = 0.0;
    bool operator==(const SettingValue&) const = default;
};
struct WhiteBalance
{
    SettingValue red;
    SettingValue blue;
    bool operator==(const WhiteBalance&) const = default;
};
struct CameraSettings
{
    SettingValue exposure;
    SettingValue gain;
    SettingValue frameRate;
    std::optional<WhiteBalance> balance; // 흑백 카메라는 없음 (명세 5.2의 1)
    bool operator==(const CameraSettings&) const = default;
};
enum class ChangedBy { User, Program };                       // 명세 1.2의 "프로그램이 바꾼 값"
enum class ShootingMode { Continuous, OnRequest, OnSignal };  // 이어서, 요청할 때만, 신호를 받을 때만
struct ShootingSetup                                          // 카메라에서 읽어 둔 촬영 방식. 카메라가 알려 준 값 그대로
{
    std::string sMode;            // 촬영 방식
    std::string sSignalSource;    // 촬영 신호를 받는 방법
    int64_t signalGroupKey = 0;   // 동시 촬영 신호의 키 가운데 카메라가 읽게 해 주는 둘 (명세 3.3의 2).
    int64_t signalGroupMask = 0;  // 읽게 해 주지 않는 키는 여기에 없다
    bool operator==(const ShootingSetup&) const = default;
};

// cameraUsecase/CameraFrame.h
struct CameraFrame
{
    cv::Mat image;             // 8비트 1채널 또는 8비트 3채널(BGR). 넘긴 뒤에는 아무도 고치지 않는다
    int64_t cameraTimeNs = 0;  // 카메라가 이미지에 적은 시각. 노출이 끝난 때다 (명세 6.5)
    TimePoint receivedAt;      // 컴퓨터가 받은 때
};
using FrameHandler = std::function<void(const CameraFrame& frame)>;

// cameraUsecase/CameraRow.h — 목록의 한 줄과, 살핀 값
struct CameraRow
{
    CameraDescriptor camera;
    int iPortNumber = 0;                 // 「포트 1」의 1 (명세 1.2)
    CameraStatus status = CameraStatus::Found;
    bool bChecked = false;
    std::optional<CameraFormat> format;  // 연결한 뒤에 있다 (명세 3.1의 5)
    bool operator==(const CameraRow&) const = default;
};
struct CameraStats
{
    std::string sSerialNumber;
    double receivedPerSecond = 0.0; // 받은 초당 장수 (명세 1.2)
    uint64_t lostCount = 0;         // 받지 못한 장수 (명세 1.2)
};
struct PortLoad
{
    int iPortNumber = 0;
    double megabitsPerSecond = 0.0;                // 지난 2초 동안 받은 양 (명세 4.3의 5)
    std::optional<double> limitMegabitsPerSecond;  // 연결 속도. 알 수 없으면 없음
};
```

```cpp
// cameraUsecase/SettingRules.h — 명세 4.3의 1·4, 5.1의 2, 5.3의 7
namespace tuning
{
inline constexpr double INITIAL_BYTES_PER_SECOND = 20'000'000.0; // 가정 5
inline constexpr double LONGEST_EXPOSURE_MS = 1000.0;
// 연결할 때 보낼 초당 장수. 카메라의 지금 값이 더 작아서 바꾸지 않을 때는 없음
[[nodiscard]] std::optional<int> GetInitialFrameRate(size_t bytesPerFrame, double currentFrameRate) noexcept;
// 카메라가 쓰는 초당 장수에 가장 가까운 정수. 1보다 작아지지 않는다. 카메라는 정수로 보낸 값을 조금 다르게 쓴다(3 → 2.99994, 실제 카메라에서 잼)
[[nodiscard]] int GetWholeFrameRate(double frameRate) noexcept;
[[nodiscard]] int HalveFrameRate(double frameRate) noexcept; // 가장 가까운 정수의 반. 소수는 버리고, 1보다 작아지지 않는다
// 화면에서 바꿀 수 있는 범위와 그 안의 값. Exposure는 위쪽이 1초를 넘지 않고, FrameRate는 1부터 가장 큰 값의 소수를 버린 수까지다.
// FrameRate의 값은 가장 가까운 정수이고, 범위를 벗어나면 범위의 끝이다
[[nodiscard]] SettingValue GetAdjustable(CameraSetting setting, const SettingValue& cameraValue) noexcept;
[[nodiscard]] bool IsAccepted(const SettingValue& cameraValue, double value) noexcept; // 카메라가 받는 범위 안인가
// 설정 하나의 값과 범위. 흑백 카메라의 화이트 밸런스면 nullptr
[[nodiscard]] const SettingValue* FindValue(const CameraSettings& settings, CameraSetting setting) noexcept;
// 화면과 알림에 보여줄 값 (명세 5.1의 4). FrameRate는 GetAdjustable의 정수, 나머지는 카메라가 쓰는 값
[[nodiscard]] double GetShownValue(CameraSetting setting, const SettingValue& cameraValue) noexcept;
// camera_value_changed의 name (데이터 모델 5절). 설정은 exposure_ms, gain_db, frames_per_second, balance_red, balance_blue
[[nodiscard]] std::string_view GetSettingKey(CameraSetting setting) noexcept;
inline constexpr std::string_view SHOOTING_MODE_KEY = "shooting_mode"; // 값은 카메라가 알려 준 글 그대로
inline constexpr std::string_view CLOCK_SYNC_KEY = "clock_sync";       // 값은 true 또는 false
}

// cameraUsecase/Brightness.h — 명세 5.4
struct Brightness
{
    static constexpr size_t BIN_COUNT = 64;
    std::array<double, BIN_COUNT> shares{}; // 칸마다의 픽셀 비율
    double clippedShare = 0.0;              // 밝기가 255인 픽셀의 비율
};
// 1채널이면 픽셀의 값, 3채널이면 세 값 가운데 가장 큰 값의 분포. 여러 스레드에서 함께 불러도 된다
[[nodiscard]] Brightness MeasureBrightness(const cv::Mat& image);
struct CameraBrightness
{
    std::string sSerialNumber; // 어느 카메라의 영상인가
    Brightness brightness;
};

// cameraUsecase/SyncSet.h — 묶음 하나. 픽셀을 갖지 않는다
enum class MissingReason { NotConnected, Inspecting, NoImage, NotSaved }; // 명세 6.5의 missing
struct SetShot                               // 묶음의 카메라 한 대. sets.csv의 한 줄
{
    CameraDescriptor camera;
    std::filesystem::path image;             // 전체 경로. 빠진 카메라면 빈 경로
    std::optional<MissingReason> missing;
    std::optional<int> clockNumber;          // 그 카메라가 맞춘 시계의 번호. 이 묶음 안에서만 뜻이 있다. 이미지가 오지 않았거나 시계를 맞추지 못했으면 없음
    std::optional<int64_t> cameraTimeNs;     // 카메라가 이미지에 적은 시각 그대로. 노출이 끝난 때다. 이미지가 오지 않았거나 시계를 맞추지 못했으면 없음
    std::optional<double> exposureMs;        // 이미지가 오지 않았으면 없음
    std::optional<double> gainDb;

    bool operator==(const SetShot&) const = default;
};
struct SyncSet
{
    size_t number = 0;           // 폴더마다 1부터
    LocalTime requestedAt;       // 첫 신호를 보낸 때. 밀리초까지
    std::vector<SetShot> shots;  // 카메라 목록의 순서. 빠진 카메라도 든다

    bool operator==(const SyncSet&) const = default;
};
struct SetSpread
{
    std::optional<double> milliseconds; // 촬영 시각의 차이. 잴 수 없으면 없음
    bool bSplit = false;                // 이미지를 받은 카메라들이 맞춘 시계가 둘 이상이다 (명세 6.4의 3)
};
namespace sets
{
inline constexpr double TARGET_SPREAD_MS = 1.0; // 명세 6.4의 3 (가정 3)
// 데이터 모델 4절의 clock. 이미지를 받은 카메라를 줄의 순서로 보면서 처음 나온 시계에 1, 다음에 처음 나온 시계에 2를 붙인다.
// clocks의 한 칸이 줄 하나의 카메라가 맞춘 시계의 이름이다. 이미지가 오지 않았거나 시계를 맞추지 못한 카메라는 없음이고, 없음은 없음으로 돌려준다
[[nodiscard]] std::vector<std::optional<int>> NumberClocks(std::span<const std::optional<std::string>> clocks);
// 명세 6.4의 2. 이미지를 받은 카메라만 본다. 시계의 번호가 없는 카메라가 있으면 잴 수 없다.
// 카메라의 촬영 시각은 cameraTimeNs에서 exposureMs를 뺀 것이다(노출을 시작한 때).
// 같은 번호가 둘 이상인 시계마다 촬영 시각이 가장 이른 것과 늦은 것의 차이를 재고, 그 가운데 가장 큰 값을 돌려준다. 그런 시계가 없으면 잴 수 없다
[[nodiscard]] SetSpread MeasureSpread(const SyncSet& set);
[[nodiscard]] size_t CountSaved(const SyncSet& set) noexcept;
// 2026-12-29T14:03:26.412+09:00. sets.csv의 requested_at과 로그의 received_at이 함께 쓰는 꼴 (데이터 모델 4절, 5절)
[[nodiscard]] std::string FormatTime(const LocalTime& time);
}

// cameraUsecase/CameraPreset.h — 데이터 모델 3절
struct PresetBalance
{
    double red = 0.0;
    double blue = 0.0;

    bool operator==(const PresetBalance&) const = default;
};
struct PresetData
{
    std::string sModel;
    std::string sName;
    double exposureMs = 0.0;
    double gainDb = 0.0;
    int iFramesPerSecond = 0;
    std::optional<PresetBalance> balance; // 화이트 밸런스의 빨강과 파랑의 값. 카메라가 알려 준 숫자 그대로. 흑백 카메라는 없음
    LocalTime savedAt;

    bool operator==(const PresetData&) const = default;
};
class CCameraPreset final
{
public:
    // 데이터 모델 3절의 조건을 확인한다. 이름은 앞뒤의 빈칸을 뗀 것으로 둔다. 오류: 조건을 벗어난 값의 이름
    [[nodiscard]] static std::expected<CCameraPreset, std::string> Create(PresetData data);
    [[nodiscard]] const PresetData& GetData() const noexcept;
};
namespace presets
{
// 앞뒤의 빈칸을 뗀 이름. CCameraPreset::Create와, 저장 창이 같은 이름이 있는지 볼 때 쓴다 (명세 5.3의 1, 3)
[[nodiscard]] std::string TrimName(std::string_view name);
}

// cameraUsecase/CameraActions.h — 명세 8.1의 표. screen/의 뷰모델이 쓴다
struct CameraScreenState
{
    bool bSearching = false;
    bool bCapturingSet = false;
    std::optional<CameraStatus> selectedStatus; // 고른 카메라의 상태. 고른 카메라가 없으면 없음
    size_t connectedCount = 0;                  // 체크한 카메라 가운데 연결됨인 수
    size_t connectingCount = 0;                 // 체크한 카메라 가운데 연결하는 중인 수
    bool bBalancing = false;                    // 고른 카메라의 화이트 밸런스를 맞추는 중이다
};
struct CameraActions
{
    bool bFind = false;
    bool bChangeSettings = false; // 슬라이더, 한 번 맞추기(맞추는 동안은 그만)
    bool bUsePresets = false;     // 불러오기, 이름 붙여 저장. bChangeSettings이고 화이트 밸런스를 맞추는 중이 아니다
    bool bCaptureSet = false;     // 연결됨이 한 대 이상이고 연결하는 중이 없으며, 묶음을 찍는 중이 아니다 (명세 6.1의 1)
};
[[nodiscard]] CameraActions GetCameraActions(const CameraScreenState& state) noexcept;
[[nodiscard]] bool CanCheck(CameraStatus status, bool bSearching) noexcept; // 목록의 체크
```

```cpp
// cameraUsecase/CameraNotice.h — 명세 8.2의 3의 표. 한 형식이 표의 한 줄이고, 순서도 표와 같다.
// CameraNotFound, CameraNotConnected, DiskSpaceLow, UnexpectedError는 usecase/Notice.h의 것이다
struct PixelFormatNotSupported { CameraDescriptor camera; std::string sPixelFormat; };
struct CameraLost { CameraDescriptor camera; };
struct ImagesNotReceived { CameraDescriptor camera; uint64_t lostCount = 0; };
struct CameraValueNotChanged { CameraDescriptor camera; CameraSetting setting = CameraSetting::Exposure; double usedValue = 0.0; };
struct WhiteBalanceNotDone { CameraDescriptor camera; };
struct PresetValueOutOfRange { std::string sPresetName; CameraSetting setting = CameraSetting::Exposure; CameraDescriptor camera; };
struct SetImageNotArrived { size_t setNumber = 0; std::vector<std::string> cameraNames; size_t savedCount = 0; };
struct SetNotSaved { size_t setNumber = 0; std::filesystem::path folder; };
struct SetNotCaptured {};
struct PresetsUnreadable {};

using CameraNotice = std::variant<CameraNotFound, CameraNotConnected, PixelFormatNotSupported, CameraLost,
                                  ImagesNotReceived, CameraValueNotChanged, WhiteBalanceNotDone, PresetValueOutOfRange,
                                  SetImageNotArrived, SetNotSaved, SetNotCaptured, DiskSpaceLow,
                                  PresetsUnreadable, UnexpectedError>;

[[nodiscard]] bool IsErrorCameraNotice(const CameraNotice& notice) noexcept; // 명세 8.2의 3의 종류
// 데이터 모델 5절의 이름으로 한 번 남긴다. 이름은 형식의 이름을 소문자와 밑줄로 바꾼 것이다. 줄은 LogEvent로 만든다
void LogCameraNotice(ILogger& logger, const CameraNotice& notice, std::string_view cause);
```

두 함수의 이름은 `usecase/Notice.h`의 `IsErrorNotice`, `LogNotice`와 다르다. 같은 이름의 오버로드로 두면, 두 헤더를 함께 본 파일에서 두 variant에 함께 든 네 형식을 감싸지 않고 넘긴 호출(`LogNotice(logger, CameraNotFound{}, cause)`)이 모호하다는 오류로 빌드되지 않는다. `cameraUsecase/`와 `screen/`의 새 파일이 모두 두 헤더를 함께 본다.

문구와 단추는 `screen/CCameraNoticeViewModel`이 정한다. 같은 형식이라도 검사 작업 공간과 단추가 다르다(`CameraNotConnected`는 여기서 「닫기」다).

### cameraUsecase/ — 포트

```cpp
// cameraUsecase/ICameraNetwork.h — 컴퓨터에 이어진 카메라 전부.
// 어느 스레드에서 불러도 되고, 안에서 차례로 한다. Open은 연결 시도 사이의 기다림 동안 다른 함수를 막지 않는다
using SignalHandler = std::function<void(TimePoint sentAt)>;
class ICameraNetwork
{
    // 어떤 카메라에도 연결하지 않고, 설정도 IP 주소도 바꾸지 않는다. 연결된 카메라의 영상을 끊지 않는다 (가정 7).
    // timeout 안에 돌아온다. 정지가 걸리면 3초 안에 Stopped로 돌아온다
    [[nodiscard]] virtual std::expected<NetworkSurvey, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) = 0;
    // camera에만 연결한다. IP 주소는 지금처럼 다룬다 (검사 명세 5.2의 3). 그 밖의 값은 바꾸지 않고, 이미지를 받기 시작하지 않는다.
    // 연결 시도 사이에 stopToken을 확인한다
    [[nodiscard]] virtual std::expected<std::unique_ptr<ILiveCamera>, CameraError> Open(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) = 0;
    // portIds의 포트마다 신호 하나를, 받은 순서로 잇달아 보낸다. 신호 하나는 그 포트에서 Shoot(OnSignal)로 기다리는 카메라가
    // 모두 함께 찍게 한다 (명세 6.1의 2, 가정 1). 다른 스레드가 Find나 Open으로 포트를 쓰는 중이면 그것이 끝난 뒤에 보낸다.
    // 첫 신호를 보내기 바로 전에 onSending을 한 번 부른다. sentAt은 그때이고, CameraFrame::receivedAt과 같은 시계로 잰 것이다.
    // 실패하면 onSending을 부르지 않았거나, 부른 뒤 신호를 보내지 못한 포트가 있다
    [[nodiscard]] virtual std::expected<void, CameraError> SendSignals(std::span<const std::string> portIds, const SignalHandler& onSending) = 0;
};

// cameraUsecase/ILiveCamera.h — 연결된 카메라 한 대. 없애면 받기를 멈추고 연결을 끊는다. 카메라의 값은 되돌리지 않는다.
// 한 카메라의 함수는 한 번에 한 스레드만 부른다(부르는 쪽이 지킨다). 서로 다른 카메라의 함수는 함께 불릴 수 있다 (가정 8).
// 값을 읽고 쓰는 함수는 1초 안에 돌아오고, 그 안에 카메라가 답하지 않으면 TimedOut이다 (명세 5.1의 7)
class ILiveCamera
{
    [[nodiscard]] virtual const CameraFormat& GetFormat() const noexcept = 0;
    // 값과 카메라가 알려 준 범위. BalanceRed, BalanceBlue는 Bayer8인 카메라에만 부른다
    [[nodiscard]] virtual std::expected<SettingValue, CameraError> Read(CameraSetting setting) = 0;
    // 카메라가 받지 않으면 Failed. Gain은 dB로 주고받는다. 카메라의 숫자와 dB 사이는 구현이 옮긴다 (가정 9)
    [[nodiscard]] virtual std::expected<void, CameraError> Write(CameraSetting setting, double value) = 0;
    // 지금 장면에 맞춰 화이트 밸런스를 한 번 고치게 한다. 끝나기를 기다리지 않는다 (명세 5.2의 2)
    [[nodiscard]] virtual std::expected<void, CameraError> StartWhiteBalance() = 0;
    [[nodiscard]] virtual std::expected<bool, CameraError> IsWhiteBalanceRunning() = 0;
    [[nodiscard]] virtual std::expected<void, CameraError> StopWhiteBalance() = 0; // 명세 5.2의 3~5
    [[nodiscard]] virtual std::expected<ShootingSetup, CameraError> ReadShooting() = 0;
    // 촬영 방식과 촬영 신호를 받는 방법을 setup의 값으로 되돌린다.
    // bSignalKeys가 true면 동시 촬영 신호의 키도 되돌린다: setup에 든 둘은 그 값으로, 카메라가 읽게 해 주지 않는 키는 0으로 (명세 3.3의 2).
    // false면 키를 건드리지 않는다
    [[nodiscard]] virtual std::expected<void, CameraError> RestoreShooting(const ShootingSetup& setup, bool bSignalKeys) = 0;
    // 다른 카메라와 시계를 맞추는 기능이 켜져 있는가 (명세 3.2의 5, 가정 2)
    [[nodiscard]] virtual std::expected<bool, CameraError> ReadClockSync() = 0;
    [[nodiscard]] virtual std::expected<void, CameraError> WriteClockSync(bool bOn) = 0;
    // 이 카메라가 맞춘 시계의 이름. 카메라가 알려 준 글 그대로이고, 같은 시계에 맞춘 카메라들은 같은 글을 준다.
    // 시계를 맞추지 못했으면(기능이 꺼져 있을 때와 맞추는 중일 때를 포함해) 없음 (명세 1.2, 가정 2)
    [[nodiscard]] virtual std::expected<std::optional<std::string>, CameraError> ReadClock() = 0;
    // 촬영 방식을 바꾸고 그 방식으로 받기 시작한다. 앞의 방식으로 와 있던 이미지는 버린다.
    // Continuous: 받은 장마다 onFrame을 SDK의 스레드에서 부른다. 다른 함수와 함께 불릴 수 있다.
    // OnRequest, OnSignal: onFrame을 부르지 않고 WaitForImage로 내준다
    [[nodiscard]] virtual std::expected<void, CameraError> Shoot(ShootingMode mode, FrameHandler onFrame) = 0;
    // OnRequest일 때. 촬영을 요청한다. 그 전에 와 있던 이미지는 버린다
    [[nodiscard]] virtual std::expected<void, CameraError> RequestImage() = 0;
    // OnRequest, OnSignal일 때. timeout 안에 오지 않으면 TimedOut
    [[nodiscard]] virtual std::expected<CameraFrame, CameraError> WaitForImage(std::chrono::milliseconds timeout) = 0;
    // 연결한 뒤 카메라가 찍었지만 온전히 받지 못한 장의 수. Shoot을 다시 불러도 0으로 돌아가지 않는다 (명세 1.2, 가정 6)
    [[nodiscard]] virtual std::expected<uint64_t, CameraError> ReadLostFrameCount() = 0;
};

// cameraUsecase/IPresetRepository.h — 데이터 모델 1절, 3절
class IPresetRepository
{
    // 파일이 없으면 빈 목록. 읽지 못하면 원인
    [[nodiscard]] virtual std::expected<std::vector<CCameraPreset>, std::string> Load() const = 0;
    // 파일 전체를 다시 쓴다. 실패하면 전의 파일이 그대로 남는다
    [[nodiscard]] virtual std::expected<void, std::string> Save(std::span<const CCameraPreset> presets) = 0;
};

// cameraUsecase/ISetRecordWriter.h — 명세 6.5, 데이터 모델 4절
class ISetRecordWriter
{
    // folder/sets.csv의 끝에 set의 카메라마다 한 줄을 더한다. 파일이 없으면 BOM과 열 이름의 줄을 먼저 쓴다
    [[nodiscard]] virtual std::expected<void, StorageFailure> Append(const std::filesystem::path& folder, const SyncSet& set) = 0;
};
```

관찰자 포트. 여러 스레드에서 불린다. 구현은 받은 값을 복사해 넘기고 바로 돌아오며, 그 안에서 `cameraUsecase/`의 객체를 부르지 않는다.

```cpp
// cameraUsecase/IRosterObserver.h
class IRosterObserver
{
    // rows는 목록의 순서(이름 순서)다. 칸은 이 가운데 체크했고 연결됨, 연결 끊김, 검사 중인 줄이다 (명세 4.1의 1)
    virtual void OnRosterChanged(const std::vector<CameraRow>& rows, const std::optional<std::string>& selectedSerialNumber) = 0;
};

// cameraUsecase/ICameraSettingsObserver.h
class ICameraSettingsObserver
{
    // 그 카메라의 값을 다시 읽었거나, 화이트 밸런스를 맞추기 시작했거나 끝났다
    virtual void OnSettingsChanged(const std::string& sSerialNumber, const CameraSettings& settings, bool bBalancing) = 0;
};

// cameraUsecase/ICameraWatchObserver.h — Tick마다
class ICameraWatchObserver
{
    virtual void OnStats(const std::vector<CameraStats>& cameras, const std::vector<PortLoad>& ports) = 0;
    // 고른 카메라의 밝기 분포. 고른 카메라가 연결됨이 아니거나 아직 한 장도 오지 않았으면 없음 (명세 5.4의 5). 바뀌었을 때만 부른다.
    // 어느 카메라의 것인지가 함께 온다. 재는 동안 다른 스레드에서 고른 카메라가 바뀔 수 있기 때문이다
    virtual void OnBrightness(const std::optional<CameraBrightness>& brightness) = 0;
};

// cameraUsecase/ISetListObserver.h
class ISetListObserver
{
    virtual void OnCaptureChanged(const std::optional<size_t>& capturingSetNumber) = 0; // 찍는 중인 묶음의 번호. 끝났으면 없음
    virtual void OnSetsCleared(const std::filesystem::path& folder) = 0;                // 새 폴더로 시작했다 (명세 6.2의 4)
    virtual void OnSetAdded(const SyncSet& set) = 0;
};

// cameraUsecase/ICameraNoticeObserver.h
class ICameraNoticeObserver
{
    virtual void OnNoticeChanged(const std::optional<CameraNotice>& notice) = 0;
};

// cameraUsecase/IFrameObserver.h — SDK의 스레드에서 불린다
class IFrameObserver
{
    virtual void OnFrame(const std::string& sSerialNumber, const cv::Mat& image) = 0;
};
```

### cameraUsecase/ — 상태

`app/main.cpp`가 하나씩 만든다. `CCheckedCamera`만 `CCameraLink`가 만든다.

```cpp
// cameraUsecase/FrameFeed.h — 한 카메라에서 이어서 온 장. 어느 스레드에서 불러도 된다. 가장 새 장 하나만 갖는다
class CFrameFeed final
{
public:
    static constexpr std::chrono::seconds COUNTED_TIME{10}; // 받은 때를 기억하는 시간. 온종일 받아도 쌓이지 않게 한다
    void Accept(const CameraFrame& frame);
    struct Latest
    {
        cv::Mat image;        // 한 장도 받지 않았으면 빈 행렬
        uint64_t number = 0;  // 받은 순서. 같은 장인지 볼 때 쓴다
    };
    [[nodiscard]] Latest GetLatest() const;
    [[nodiscard]] size_t CountSince(TimePoint since) const;        // 그 뒤로 받은 장수 (명세 1.2, 4.3의 5). COUNTED_TIME보다 앞의 것은 세지 않는다
    [[nodiscard]] std::optional<TimePoint> GetLastArrival() const; // 명세 3.4의 1
};

// cameraUsecase/CheckedCamera.h — 체크한 카메라 한 대. 연결이 끊겼다 다시 이어져도 같은 객체다.
// CCameraRoster가 갖고 한 번에 한 스레드에만 내준다. GetFeed()만 여러 스레드에서 함께 써도 된다
struct CameraObservers
{
    ICameraSettingsObserver& settings;
    IFrameObserver& frames;
};
enum class BalanceProgress { Idle, Running, Done, TimedOut };
struct NotResent                          // 다시 연결된 뒤 다시 보내지 못한 것
{
    std::vector<CameraSetting> settings;  // 명세 3.4의 6
    CameraSettings used;                  // 카메라가 그때 쓰는 값. 알림에 적는다. 그 사이 묶음을 찍기 시작하면 CCameraRoster::Use로는 읽을 수 없다
    bool bClockSync = false;              // 시계를 맞추는 기능을 다시 켜지 못했다. 알리지 않고 로그에만 남긴다 (명세 3.4의 6)
};

class CCheckedCamera final
{
public:
    static constexpr std::chrono::seconds BALANCE_TIMEOUT{120}; // 명세 5.2의 4
    static constexpr std::chrono::seconds LATE_LOSS_TIME{2};    // 명세 4.3의 4

    // 연결한 직후에 만든다. 촬영 방식(읽을 수 있는 신호의 키를 포함해), 초당 장수, 시계를 맞추는 기능을 처음 값으로 읽어 두고 값과 범위를 읽는다.
    // 카메라는 바꾸지 않는다 (명세 3.2의 5). 읽지 못하면 실패이고 pCamera는 없어진다.
    // 성공하면 처음 값을 observers에 한 번 알린다. 화면은 받아 둔 값으로 설정 칸을 그린다. observers는 이 객체보다 오래 있어야 한다
    [[nodiscard]] static std::expected<std::unique_ptr<CCheckedCamera>, CameraError> Create(const CameraDescriptor& camera, std::unique_ptr<ILiveCamera> pCamera, const CameraObservers& observers, ILogger& logger);

    [[nodiscard]] const CameraDescriptor& GetCamera() const noexcept;
    [[nodiscard]] const CameraFormat& GetFormat() const noexcept;
    [[nodiscard]] const CameraSettings& GetSettings() const noexcept; // 마지막으로 다시 읽은 값. 연결이 끊긴 뒤에도 남는다
    [[nodiscard]] const CFrameFeed& GetFeed() const noexcept;

    // 값을 보내고 설정 넷의 값과 범위를 다시 읽는다. 「값의 모델」의 약속대로 남기고 알린다.
    // 카메라가 받지 않았거나 답하지 않았으면 실패이고, 그때도 다시 읽은 값이 GetSettings()에 있다 (명세 5.1의 7).
    // FrameRate를 User가 바꾼 뒤로는 Restore가 초당 장수를 되돌리지 않는다
    [[nodiscard]] std::expected<void, CameraError> Change(CameraSetting setting, double value, ChangedBy by);
    // 촬영 방식을 바꾼다. Continuous면 받은 장을 GetFeed()에 넣고 IFrameObserver에 알린다. Program이 바꾼 것으로 남긴다.
    // OnRequest로 바꿀 때 화이트 밸런스를 맞추는 중이면 먼저 그만두게 한다 (명세 5.2의 5)
    [[nodiscard]] std::expected<void, CameraError> Shoot(ShootingMode mode);
    // 다른 카메라와 시계를 맞추는 기능을 켠다. 이미 켜져 있으면 보내지도 남기지도 않는다. Program이 바꾼 것으로 남긴다 (명세 3.2의 5)
    [[nodiscard]] std::expected<void, CameraError> SyncClock();
    // 이 카메라가 맞춘 시계의 이름. 맞추지 못했거나 읽지 못했으면 없음 (명세 1.2). 묶음을 찍을 때마다 부른다
    [[nodiscard]] std::optional<std::string> ReadClock();
    [[nodiscard]] std::expected<void, CameraError> RequestImage();
    [[nodiscard]] std::expected<CameraFrame, CameraError> WaitForImage(std::chrono::milliseconds timeout);

    // 화이트 밸런스를 맞추기 시작한다. 맞추기를 시작한 때와 끝난 때마다 observers에 맞추는 중인지를 한 번 알린다. 끝나는 길은
    // PollBalance의 Done과 TimedOut, StopBalance, Shoot(OnRequest), Restore, Detach다. 시작하지 못했을 때도 맞추는 중이 아님을 알린다
    [[nodiscard]] std::expected<void, CameraError> StartBalance(TimePoint now);
    // Running이던 것이 끝났으면 두 값을 다시 읽고 Done을, BALANCE_TIMEOUT이 지났으면 그만두게 하고 두 값을 다시 읽고 TimedOut을 한 번 돌려준다
    [[nodiscard]] BalanceProgress PollBalance(TimePoint now);
    // 맞추는 중이면 그만두게 하고 두 값을 다시 읽는다. 맞추는 중이 아니면 아무것도 하지 않는다 (명세 5.2의 3).
    // 끝났든 그만뒀든, 바뀐 값은 User가 바꾼 것으로 `camera_value_changed`에 남긴다 (명세 8.4의 2)
    [[nodiscard]] std::expected<void, CameraError> StopBalance();

    [[nodiscard]] uint64_t ReadLostCount(); // 받지 못한 장수. ResetLostCount 뒤로 센 것이다. 읽지 못하면 지난번 값
    // 그 수를 0으로 되돌린다. now부터 LATE_LOSS_TIME 안에 받은 장이 드러낸 빠진 장은 되돌리기 전의 것이므로 세지 않는다 (명세 4.3의 4)
    void ResetLostCount(TimePoint now);

    // 명세 3.3의 2: 처음의 촬영 방식과 시계를 맞추는 기능, 그리고 쓰는 사람이 바꾸지 않은 초당 장수로 되돌린다.
    // Shoot(OnSignal)을 한 번이라도 했으면 동시 촬영 신호의 키도 되돌린다(RestoreShooting의 bSignalKeys).
    // 화이트 밸런스를 맞추는 중이면 먼저 그만두게 한다 (명세 5.2의 5).
    // 어느 명령에서든 TimedOut을 받으면 더 보내지 않고 false다. 답하지 않는 카메라를 끄는 시간이 이것에 달렸다 (명세 9.3의 2)
    // 하나라도 되돌리지 못했으면 false. 노출이 길어져 처음 초당 장수가 지금의 가장 큰 값보다 크면 가장 큰 값을 보내고, 되돌린 것으로 본다
    [[nodiscard]] bool Restore();
    // 명세 3.4의 1: 연결이 끊겼다. 끊긴 연결을 내놓는다. 그것을 없애는 데 몇 초가 걸릴 수 있다. 맞추던 화이트 밸런스는 끝난 것이다
    [[nodiscard]] std::unique_ptr<ILiveCamera> Detach();
    // 명세 3.4의 4: 다시 연결됐다. 끊기기 전의 설정을 다시 보내고, 시계를 맞추는 기능을 켜고, 이어서 찍는 방식으로 바꾸고,
    // 받지 못한 장수를 0으로 한다. 돌려주는 값: 다시 보내지 못한 것 (명세 3.4의 6).
    // 이어서 찍는 방식으로 바꾸지 못했으면 영상이 오지 않으므로 CCameraWatch가 다시 연결 끊김으로 바꾼다
    [[nodiscard]] NotResent Reattach(std::unique_ptr<ILiveCamera> pCamera);
};
```

```cpp
// cameraUsecase/CameraRoster.h — 찾은 카메라와 체크한 카메라. 명세 1.2의 여섯 상태를 가진 곳은 여기 하나다.
// 어느 스레드에서 불러도 된다. 줄이나 고른 카메라가 바뀔 때마다 observer에 알린다
struct CloseTask { std::unique_ptr<CCheckedCamera> pCamera; };                         // 체크가 풀렸다. 값을 되돌리고 끊는다
struct DropTask { CameraDescriptor camera; std::unique_ptr<ILiveCamera> pDead; };      // 연결 끊김이 됐다. 끊긴 연결을 없앤다
struct ConnectTask { CameraDescriptor camera; std::stop_token unchecked; };            // 연결하는 중. 체크가 풀리면 unchecked에 정지가 걸린다 (명세 3.2의 8)
struct ReconnectTask { CameraDescriptor camera; std::stop_token unchecked; };          // 연결 끊김이고 지난 시도에서 RETRY_INTERVAL이 지났다
using LinkTask = std::variant<CloseTask, DropTask, ConnectTask, ReconnectTask>;

struct SetMember                          // 체크한 카메라 한 대
{
    CameraDescriptor camera;
    std::optional<MissingReason> missing;  // 연결됨이 아니라 함께 찍지 못하는 까닭: NotConnected(연결 끊김) 또는 Inspecting. 함께 찍으면 없음
};
struct SetParty                           // 묶음 하나의 카메라. 누를 때 정해진다 (명세 6.1의 7, 6.3의 1)
{
    std::vector<SetMember> members;        // 체크한 카메라 모두. 목록의 순서. SyncSet::shots의 순서가 이것이다
    std::vector<std::string> portIds;      // 함께 찍는 카메라가 있는 포트. 포트 번호의 순서 (명세 6.1의 2)
    uint64_t checkRevision = 0;            // 체크한 카메라의 모임이 바뀐 횟수. 프로그램이 체크를 푼 것도 센다. 연결 끊김과 검사 중으로는 바뀌지 않는다 (명세 6.2의 4~5)
};
struct NumberedPort { int iNumber = 0; PortInfo port; };
enum class LendRefusal { NotChecked, Lost, TimedOut, Stopped };

class CCameraRoster final
{
public:
    static constexpr std::chrono::seconds RETRY_INTERVAL{10}; // 명세 3.4의 3

    explicit CCameraRoster(IRosterObserver& observer);

    // --- 찾기 (CSharedCameraGateway) ---
    // 명세 3.1의 4~7: 이름 순서, 같은 카메라는 한 번, 새 결과에 없는 줄은 빼되 체크한 카메라와 검사 중인 카메라는 남긴다.
    // 줄이 있는 포트에 이름 순서로 번호를 붙인다.
    // 빈 survey를 넣으면 체크한 카메라와 검사 중인 카메라의 줄만 남는다. 찾기가 실패했을 때 이렇게 부른다 (명세 3.1의 8)
    void ReplaceFound(const NetworkSurvey& survey);
    [[nodiscard]] bool IsEmpty() const;                       // 찾은 카메라도 체크한 카메라도 없다 (명세 3.1의 8)
    [[nodiscard]] std::vector<NumberedPort> GetPorts() const;

    // --- 체크와 고르기 (카메라 스레드) ---
    // 찾음 → 연결하는 중. 다른 상태면 아무것도 하지 않고 false
    [[nodiscard]] bool Check(const std::string& sSerialNumber);
    // 체크를 푼다. 고른 카메라였으면 명세 3.3의 6대로 다시 고른다. 사용 중, 검사 중, 체크하지 않은 카메라면 false.
    // 연결을 시도하는 중이면 그 시도가 끝난 뒤에 찾음이 된다 (명세 3.2의 8).
    // 묶음을 찍는 중이면 그 묶음에는 그대로 들고 EndSet 뒤에 끊을 일로 나온다 (명세 6.1의 8)
    [[nodiscard]] bool Uncheck(const std::string& sSerialNumber);
    void Select(const std::string& sSerialNumber);
    [[nodiscard]] std::optional<std::string> GetSelected() const;

    // --- 연결 (CCameraLink, 연결 스레드) ---
    // 다음에 할 일 하나. 없으면 없음. 끊을 것과 없앨 것이 먼저, 그다음 체크한 순서로 연결할 것, 그다음 다시 연결할 때가 된 것.
    // 부르는 쪽은 여기서 받은 연결(Admit이 돌려준 것도)을 다음에 부르기 전에 모두 끊는다. Lend의 기다림이 그것에 기댄다
    // 묶음을 찍는 중(BeginSet부터 EndSet까지)이면 없음이다. 그동안 체크하거나 체크를 푼 카메라의 일은 EndSet 뒤에 나온다 (명세 6.1의 8)
    [[nodiscard]] std::optional<LinkTask> TakeLinkTask(TimePoint now);
    // ConnectTask가 됐다. 연결됨이 되고 그 카메라를 고른다 (명세 3.2의 6). 그 사이 체크가 풀렸으면 받지 않고 돌려준다(부른 쪽이 끊는다)
    [[nodiscard]] std::unique_ptr<CCheckedCamera> Admit(std::unique_ptr<CCheckedCamera> pCamera, TimePoint now);
    // ConnectTask가 되지 않았다. 체크를 풀고 찾음이 된다 (명세 3.2의 4, 7)
    void Refuse(const std::string& sSerialNumber);
    // ReconnectTask가 됐다. CCheckedCamera::Reattach를 부르고 연결됨이 된다. 돌려주는 값: 다시 보내지 못한 것.
    // 그 사이 체크가 풀렸으면 없음이고, 새 연결은 없어졌거나 CloseTask로 끝난다
    [[nodiscard]] std::optional<NotResent> Readmit(const std::string& sSerialNumber, std::unique_ptr<ILiveCamera> pCamera, TimePoint now);
    // 끌 때. 가진 CCheckedCamera를 모두 내놓는다. 그 뒤로 Use와 UseSet은 false다.
    // 카메라를 쓰고 있는 스레드가 있으면 끝날 때까지 기다린다. BeginSet만 하고 UseSet이 시작되지 않은 묶음은 기다리지 않는다
    [[nodiscard]] std::vector<std::unique_ptr<CCheckedCamera>> TakeAll();

    // --- 연결됨인 카메라 쓰기 ---
    // 그 카메라를 혼자 쓴다. 다른 스레드가 쓰고 있으면 끝날 때까지 기다린다. 연결됨이 아니거나 묶음을 찍는 중이면 기다리지도 use를 부르지도 않고 false
    bool Use(const std::string& sSerialNumber, const std::function<void(CCheckedCamera&)>& use);
    // 연결됨인 카메라를 목록의 순서로 하나씩 혼자 쓴다. CCameraWatch가 쓴다. 묶음을 찍는 중이면 아무것도 부르지 않고 false
    // connectedAt은 영상이 오기를 기다리기 시작한 때다(Admit, Readmit, Return, EndSet에 넘긴 now). 첫 장이 오기 전의 5초를 여기서부터 잰다 (명세 3.4의 1, 7의 7)
    [[nodiscard]] bool UseEachConnected(const std::function<void(CCheckedCamera&, int iPortNumber, TimePoint connectedAt)>& use);
    // 연결됨 → 연결 끊김. 끊긴 연결은 DropTask로 나온다. now부터 RETRY_INTERVAL 뒤에 ReconnectTask가 나온다
    void MarkLost(const std::string& sSerialNumber, TimePoint now);

    // --- 묶음 (CSetCapture) ---
    // 연결됨인 카메라가 없거나, 연결하는 중인 카메라가 있거나, 이미 찍는 중이면 없음 (명세 6.1의 1).
    // 이때부터 EndSet까지 "찍는 중"이다. 연결하는 중은 체크한 카메라만 본다. 카메라를 잡지는 않는다
    [[nodiscard]] std::optional<SetParty> BeginSet();
    // BeginSet이 정한, 함께 찍는 카메라(SetMember::missing이 없음)를 members의 순서로 한꺼번에 혼자 쓴다. 그 사이 체크가 풀린 카메라도 든다 (명세 6.1의 8).
    // 다른 스레드가 쓰고 있으면 끝날 때까지 기다린다. TakeAll이 카메라를 이미 내놓았으면 use를 부르지 않고 false
    [[nodiscard]] bool UseSet(const std::function<void(std::span<CCheckedCamera* const>)>& use);
    void EndSet(TimePoint now); // 함께 찍은 카메라의 영상이 오는지는 now부터 본다

    // --- 검사에 넘겨주기 (CSharedCameraGateway, 작업 스레드) ---
    // 연결됨이면 검사 중으로 바꾸고 내준다. Return까지 부른 스레드만 쓴다.
    // 연결하는 중이거나 체크가 풀려 끊는 중이거나 묶음을 찍는 중이면 끝날 때까지 deadline 안에서 기다린다 (명세 7의 3).
    // 연결 끊김이면 기다리지 않고 Lost를 돌려주고, 그 카메라는 연결 끊김 그대로다 (명세 7의 8)
    [[nodiscard]] std::expected<CCheckedCamera*, LendRefusal> Lend(const std::string& sSerialNumber, TimePoint deadline, std::stop_token stopToken);
    void Return(const std::string& sSerialNumber, TimePoint now); // 검사 중 → 연결됨. 영상이 오는지는 now부터 본다
    // 체크하지 않은 카메라를 검사가 스스로 연결했다. 찾음 → 검사 중. 그 몇 초 사이에 사용 중이 됐거나 체크된 것이면 체크를 풀고 검사 중으로 바꾼다.
    // 목록에 줄이 없어도 EndInspection까지 기억해, 다음 찾기가 그 줄을 검사 중으로 넣는다
    void BeginInspection(const std::string& sSerialNumber);
    void EndInspection(const std::string& sSerialNumber);         // 검사 중 → 찾음
};
```

```cpp
// cameraUsecase/CameraNoticeBoard.h — 카메라 작업 공간의 알림 하나 (명세 8.2). 어느 스레드에서 불러도 된다
class CCameraNoticeBoard final
{
public:
    CCameraNoticeBoard(ICameraNoticeObserver& observer, ILogger& logger);
    // 앞의 알림을 바꾸고 LogCameraNotice로 한 번 남긴다.
    // ImagesNotReceived만은 앞의 알림을 바꾸지 않는다 (명세 4.3의 3, 데이터 모델 5절): 같은 카메라의 것이 보이면 수만 고치고 남기지 않는다.
    // 다른 알림이 보이면 그대로 두고, 그 알림이 보이는 동안 카메라마다 한 번 남긴다
    void Show(const CameraNotice& notice, std::string_view cause);
    // 그 카메라의 ImagesNotReceived가 보일 때만 문구의 수를 고친다. 새로 보여주지도 남기지도 않는다 (명세 4.3의 3)
    void UpdateImagesNotReceived(const ImagesNotReceived& notice);
    // 남기지 않고 보여준다. 다른 곳이 이미 남긴 것: CameraNotFound(CCameraSearch), UnexpectedError(CJobThread)
    void ShowLogged(const CameraNotice& notice);
    void Dismiss(); // 알림의 단추를 눌렀다
    // 알린 일이 풀렸다 (명세 8.2의 2). 보이는 알림이 그것일 때만 지운다
    void ResolveCameraNotFound();
    void ResolveCameraLost(const std::string& sSerialNumber);
    void ResolveImagesNotReceived(const std::string& sSerialNumber);
};

// cameraUsecase/PresetShelf.h — 저장한 설정 전부 (명세 5.3). 카메라 스레드에서만 쓴다
class CPresetShelf final
{
public:
    explicit CPresetShelf(IPresetRepository& repository);
    // 읽지 못하면 원인이고, 저장한 설정이 없는 상태가 된다 (명세 9.2의 3)
    [[nodiscard]] std::expected<void, std::string> Load();
    [[nodiscard]] const std::vector<CCameraPreset>& GetAll() const noexcept;
    [[nodiscard]] const CCameraPreset* Find(const std::string& sModel, const std::string& sName) const noexcept; // 없으면 nullptr
    // 같은 모델과 이름의 것이 있으면 바꾼다. 저장한 뒤에 바꾼다. 저장하지 못하면 전의 것이 남는다
    [[nodiscard]] std::expected<void, std::string> Save(CCameraPreset preset);
};
```

### cameraUsecase/ — 유스케이스

`screen/`의 뷰모델이 `CJobThread`의 작업 안에서 부른다. 함수마다 도는 스레드를 적었다.

```cpp
// cameraUsecase/SharedCameraGateway.h — 검사 작업 공간이 쓰는 ICameraGateway (명세 3.1의 2, 7절)
class CSharedCameraGateway final : public ICameraGateway
{
public:
    CSharedCameraGateway(ICameraNetwork& network, CCameraRoster& roster, CCameraNoticeBoard& notices, ILogger& logger);
    // 카메라 찾기 스레드. 찾은 결과를 roster에 넣고 그 카메라들을 돌려준다. 명세 3.1의 8:
    //   찾기가 실패했거나 timeout을 넘겼으면 빈 결과를 roster에 넣고(체크한 카메라와 검사 중인 카메라만 남는다)
    //     CameraNotFound를 ShowLogged로 보여준 뒤 그 실패를 돌려준다
    //   찾기가 끝났는데 roster가 비어 있으면 CameraNotFound를 ShowLogged로 보여준다
    //   그 밖에는 ResolveCameraNotFound를 부른다
    // 정지로 돌아올 때는 roster도 알림도 건드리지 않는다
    [[nodiscard]] std::expected<std::vector<CameraDescriptor>, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) override;
    // 작업 스레드. 「카메라를 누가 갖는가」의 순서대로 넘겨받거나 연결한다. `camera_handed_over`를 남긴다.
    // 그 카메라가 카메라 작업 공간에서 연결 끊김이면 기다리지 않고 Failed를 돌려준다 (명세 7의 8).
    // 돌려준 것을 없애면 돌려주거나 끊고 `camera_returned`를 남긴다
    [[nodiscard]] std::expected<std::unique_ptr<IConnectedCamera>, CameraError> Connect(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) override;
};

// cameraUsecase/CameraLink.h — 명세 3.2~3.4, 9.3
class CCameraLink final
{
public:
    static constexpr std::chrono::seconds CONNECT_TIMEOUT{30}; // 명세 3.2의 7
    static constexpr std::chrono::seconds RETRY_TIMEOUT{5};    // 명세 3.4의 3. 다시 연결하는 시도 한 번

    CCameraLink(CCameraRoster& roster, CCameraNoticeBoard& notices, ICameraNetwork& network, const CameraObservers& observers, ILogger& logger);

    // 카메라 스레드
    void Check(const std::string& sSerialNumber);
    void Uncheck(const std::string& sSerialNumber); // 그 카메라의 CameraLost와 ImagesNotReceived 알림을 지운다 (명세 8.2의 2)

    // 연결 스레드. roster의 다음 일 하나를 한다. 돌려주는 값: 일을 했다(더 있을 수 있다).
    //   CloseTask: Restore하고 끊는다. 되돌리지 못했으면 `camera_values_not_restored`를 남기고 알리지 않는다 (명세 3.3의 4). `camera_disconnected`
    //   DropTask: 끊긴 연결을 없앤다
    //   ConnectTask: Open → 픽셀 형식 확인 → CCheckedCamera::Create → 시계를 맞추는 기능 켜기 → 이어서 찍는 방식 → 처음 초당 장수
    //     → Admit. 시계를 먼저 켜는 까닭: 카메라들이 한 시계를 맞추는 데 20초쯤 걸린다. `camera_connected`. 되지 않으면 이미 바꾼 값을 Restore로 되돌리고 끊은 뒤 Refuse하고,
    //     CameraNotConnected나 PixelFormatNotSupported를 알린다 (명세 3.2의 4, 7, 9). 체크가 풀려서 그만둔 것은 알리지 않는다 (명세 3.2의 8)
    //   ReconnectTask: RETRY_TIMEOUT 안에서 Open → Readmit. `camera_reconnected`. CameraLost 알림을 지우고,
    //     다시 보내지 못한 설정이 있으면 CameraValueNotChanged를 알린다 (명세 3.4의 4, 6). 되지 않으면 아무것도 하지 않는다.
    //     시계를 맞추는 기능을 다시 켜지 못했으면(NotResent::bClockSync) 알리지 않고 `clock_sync_not_resent`를 남긴다 (명세 3.4의 6)
    // stopToken에 정지가 걸리면 하던 연결 시도가 끝나는 대로 돌아온다
    [[nodiscard]] bool SettleNext(TimePoint now, std::stop_token stopToken);
    // 연결 스레드. 끌 때 (명세 9.3의 2). 체크한 카메라를 모두, 카메라마다 스레드를 따로 써서 Restore하고 끊는다. 끝난 뒤에 돌아온다
    void CloseAll();
};

// cameraUsecase/CameraTuning.h — 명세 4.3의 4, 5.1~5.3. 모두 카메라 스레드.
// 그 카메라가 연결됨이 아니거나 묶음을 찍는 중이면 아무것도 하지 않는다 (명세 8.1)
class CCameraTuning final
{
public:
    CCameraTuning(CCameraRoster& roster, CPresetShelf& presets, CCameraNoticeBoard& notices, const IClock& clock, ILogger& logger);
    // 켠 뒤에 한 번. 저장한 설정을 읽는다. 읽지 못하면 PresetsUnreadable을 알린다. 돌려주는 값: 저장한 설정 전부
    [[nodiscard]] std::vector<CCameraPreset> StartUp();
    // Set, HalveFrameRate, LoadPreset 가운데 무엇이든 초당 장수를 낮췄으면 받지 못한 장수를 now(부른 때)부터 0에서 다시 세고, 그 카메라의
    // ImagesNotReceived 알림을 지운다 (명세 4.3의 4). 정수로 앞뒤를 견준다: 카메라가 정수를 조금 다르게 쓰는 것(2.99994)은 낮춘 것이 아니다
    // 값을 보낸다. 되지 않으면 CameraValueNotChanged를 알린다 (명세 5.1의 7)
    void Set(const std::string& sSerialNumber, CameraSetting setting, double value, TimePoint now);
    // 초당 장수를 반으로 낮춘다. 1장이라 더 낮출 수 없어도 받지 못한 장수는 0으로 되돌린다 (명세 4.3의 4)
    void HalveFrameRate(const std::string& sSerialNumber, TimePoint now);
    // 화이트 밸런스를 맞추기 시작한다. 끝나는 것은 CCameraWatch::Tick이 본다
    void BalanceOnce(const std::string& sSerialNumber, TimePoint now);
    // 맞추던 화이트 밸런스를 그만두게 한다 (명세 5.2의 3)
    void StopBalance(const std::string& sSerialNumber);
    // 저장한 설정의 값을 보낸다. 범위를 벗어난 값은 보내지 않고 PresetValueOutOfRange를 알린다. `preset_loaded` (명세 5.3의 6~7)
    void LoadPreset(const std::string& sSerialNumber, const std::string& sPresetName, TimePoint now);
    // 그 카메라가 쓰는 값을 sName으로 저장한다. 초당 장수만 GetAdjustable의 정수다 (데이터 모델 3절). `preset_saved`. 돌려주는 값: 저장한 뒤의 설정 전부.
    // 저장하지 못하면 없음이고 `preset_not_saved`를 남긴다. 알림은 내지 않는다(창 안에 보여준다, 명세 8.2의 4)
    [[nodiscard]] std::optional<std::vector<CCameraPreset>> SavePreset(const std::string& sSerialNumber, const std::string& sName);
};

// cameraUsecase/CameraWatch.h — 명세 3.4의 1, 4.3, 5.2의 2와 4, 5.4
class CCameraWatch final
{
public:
    static constexpr std::chrono::seconds RATE_WINDOW{2}; // 명세 1.2
    static constexpr std::chrono::seconds LOST_AFTER{5};  // 명세 3.4의 1
    static constexpr std::chrono::seconds LOSS_WINDOW{10}; // 명세 4.3의 3. 이 시간 안에
    static constexpr uint64_t MANY_LOST_IMAGES = 3;        // 이만큼 빠져야 알린다

    CCameraWatch(CCameraRoster& roster, CCameraNoticeBoard& notices, ICameraWatchObserver& observer);
    // 카메라 스레드. 연결됨인 카메라마다:
    //   받은 초당 장수와 받지 못한 장수를 낸다. 받지 못한 장수가 늘었고 LOSS_WINDOW 동안 는 것이 MANY_LOST_IMAGES 이상이면
    //   ImagesNotReceived를 알린다. 수가 0부터 다시 세어졌거나, 검사에서 돌아왔거나, 묶음을 찍었으면 그 앞의 것은 더하지 않는다.
    //   Tick이 늦게 돌 수 있으므로 now 뒤에 온 장은 뺀다: CountSince(now)를 먼저 읽고, CountSince(now - RATE_WINDOW)에서 뺀다
    //   이어서 찍는 중인데 LOST_AFTER 동안 장이 오지 않았으면 MarkLost하고 CameraLost를 알린다.
    //   마지막으로 받은 때와 연결됨이 된 때 가운데 늦은 것부터 잰다
    //   PollBalance가 TimedOut이면 WhiteBalanceNotDone을 알린다
    // 그리고 포트마다의 받는 양과, 고른 카메라의 밝기 분포를 낸다.
    // 묶음을 찍는 중이면 아무것도 하지 않는다. 화면에는 앞에 낸 값이 남는다 (명세 6.1의 4)
    void Tick(TimePoint now);
};

// cameraUsecase/SetCapture.h — 명세 6절. 「묶음」의 순서
struct SetCapturePorts
{
    ICameraNetwork& network;
    ICaptureStore& store;
    ISetRecordWriter& records;
    const IClock& clock;
    ILogger& logger;
};
class CSetCapture final
{
public:
    static constexpr std::chrono::seconds IMAGE_TIMEOUT{5};            // 명세 6.1의 3
    static constexpr uint64_t MINIMUM_FREE_BYTES = 100'000'000'000ULL; // 명세 6.2의 6

    CSetCapture(CCameraRoster& roster, CCameraNoticeBoard& notices, ISetListObserver& observer, const SetCapturePorts& ports);
    // 카메라 스레드. 「동시 촬영」을 누른 때. 찍을 수 없으면(CCameraRoster::BeginSet이 없음) false.
    // 찍을 수 있으면 묶음의 카메라와 번호를 정해 두고 OnCaptureChanged를 알린다
    [[nodiscard]] bool Request();
    // 연결 스레드. Request가 정해 둔 묶음을 찍고 저장한다. 정해 둔 것이 없으면 아무것도 하지 않는다. 취소할 수 없다 (명세 6.1의 6).
    // 신호는 SetParty::portIds의 순서로 SendSignals 한 번에 보낸다. SyncSet::requestedAt은 onSending 안에서 읽은 시각이다.
    // 그때 `set_requested`를, 카메라마다 `set_image_received`(`received_at`은 「묶음」의 약속)를, 끝에 `set_saved`(묶음 번호, 저장한 이미지의 수, 폴더)를 남긴다 (명세 8.4의 4).
    // 알림: DiskSpaceLow, SetImageNotArrived, SetNotSaved(이미지, 폴더, 기록 파일), SetNotCaptured.
    // 한 장도 저장하지 못했으면 묶음을 만들지 않고, 그 번호는 다음 묶음이 쓴다 (명세 6.3의 4).
    // 어떤 길로 나가든, 예외가 빠져나갈 때도, 카메라를 이어서 찍는 방식으로 되돌리고 CCameraRoster::EndSet을 부른다.
    // now는 이 작업이 돌기 시작한 때다. EndSet에는 걸린 시간을 재어 더한 때를 넘긴다.
    // 끝(OnCaptureChanged의 없음)은 EndSet 뒤에 알린다. 그것을 받고 넣은 일이 EndSet보다 먼저 돌면 사라지기 때문이다.
    // BeginSet과 번호 알림, EndSet과 끝 알림은 저마다 한 잠금 안에서 한다. 두 번 잇달아 눌러도 알림의 차례가 바뀌지 않는다.
    // UseSet은 그 잠금 밖에서 부른다. 안에서 부르면 그 사이의 Request가 카메라 스레드를 멈춘다
    void Run(TimePoint now);
};
```

남기는 사건(데이터 모델 5절)과 남기는 곳. 사건마다 남기는 곳은 하나다.

| 사건 | 남기는 곳 |
|---|---|
| `camera_connected`, `camera_disconnected`, `camera_reconnected`, `camera_values_not_restored`, `clock_sync_not_resent` | `CCameraLink` |
| `camera_value_changed` | `CCheckedCamera` |
| `preset_saved`, `preset_loaded`, `preset_not_saved` | `CCameraTuning` |
| `set_requested`, `set_image_received`, `set_saved` | `CSetCapture::Run` |
| `camera_handed_over`, `camera_returned` | `CSharedCameraGateway` |
| 알린 문제 (명세 8.2의 3) | `CCameraNoticeBoard::Show`. `camera_not_found`는 `CCameraSearch::Run`, `unexpected_error`는 `CJobThread`가 지금처럼 남긴다. `CSetCapture::Run`에서 예외가 둘 이상 나면 처음 것만 밖으로 나가므로, 나머지는 `CSetCapture`가 남긴다 |

### storage/, camera/, app/

| 클래스 | 구현하는 포트 | 생성자가 받는 것 |
|---|---|---|
| `storage/CPresetFile` | `IPresetRepository` | 프로그램 폴더(`AppFolders::program`). `camera-presets.json`을 `QJsonDocument`와 `files::WriteTextAtomically`로 읽고 쓴다 |
| `storage/CSetRecordFile` | `ISetRecordWriter` | 없음. 글자와 줄의 형식은 `CCsvResultWriter`와 같다(명세 6.5의 3). 임시 파일을 쓰지 않고 끝에 더한다(데이터 모델 4절) |
| `storage/CCaptureStore` | `ICaptureStore` | 그대로. `CreateSetFolder`를 더한다 |
| `storage/CSettingsFile` | `ISettingsRepository` | 그대로. `workspace`를 읽고 쓴다(데이터 모델 2절) |
| `camera/CGigECameraNetwork` | `ICameraNetwork`. `ILiveCamera`를 구현한 것을 만들어 준다 | `CLogFile`이 만든 로거. `CCameraHub` 하나를 갖고, `devices/camera`의 값을 `cameraUsecase/`의 값으로 이름만 옮긴다. 실패를 스스로 남기지 않는다 |

```cpp
// app/CameraWiring.h — main.cpp가 쓴다. 정의는 CameraWiring.cpp와 NoCameraWiring.cpp 가운데 하나
namespace wiring
{
// 카메라 SDK와 함께 빌드했으면 카메라 어댑터, 아니면 nullptr. 만드는 것만으로는 SDK를 켜지 않는다
[[nodiscard]] std::unique_ptr<ICameraNetwork> CreateCameraNetwork(std::shared_ptr<spdlog::logger> pLogger);
}
```

- `main.cpp`는 `ICameraNetwork`가 있을 때만 `CCameraEvents`, `CFrameRouter`, `CCameraRoster`, `CCameraNoticeBoard`, `CPresetShelf`, 유스케이스 다섯, 두 `CJobThread`, 카메라 작업 공간의 뷰모델을 이 순서로 만든다. `CCameraSearch`와 `CLiveCapture`에는 `CSharedCameraGateway`를 넘긴다.
- `ICameraNetwork`는 `cameraUsecase/`의 객체보다 오래 산다. `CCheckedCamera`가 가진 연결이 모두 없어진 뒤에 SDK의 시스템이 닫혀야 한다.
- `CImageProvider`는 지금 것 하나를 두 작업 공간이 함께 쓴다.

### screen/ — C++

```cpp
// screen/JobThread.h — 더하는 것
// 도는 작업과 기다리는 작업 모두에 정지를 걸고 바로 돌아온다. 그 뒤에 넣는 작업은 돌지 않는다. Shutdown()은 그대로다
void RequestStop() noexcept;

// screen/CameraEvents.h — 관찰자 포트 다섯을 구현한다. 생성자는 아무것도 받지 않는다.
// 받은 값을 복사해 화면 스레드에서 아래 시그널로 내보낸다. 한 포트의 일은 받은 순서대로 나간다
class CCameraEvents final : public QObject, public IRosterObserver, public ICameraSettingsObserver,
                            public ICameraWatchObserver, public ISetListObserver, public ICameraNoticeObserver
{
signals:
    void RosterChanged(const std::vector<CameraRow>& rows, const std::optional<std::string>& selectedSerialNumber);
    void SettingsChanged(const std::string& sSerialNumber, const CameraSettings& settings, bool bBalancing);
    void StatsChanged(const std::vector<CameraStats>& cameras, const std::vector<PortLoad>& ports);
    void BrightnessChanged(const std::optional<CameraBrightness>& brightness);
    void CaptureChanged(const std::optional<size_t>& capturingSetNumber);
    void SetsCleared(const std::filesystem::path& folder);
    void SetAdded(const SyncSet& set);
    void NoticeChanged(const std::optional<CameraNotice>& notice);
};

// screen/FrameRouter.h — IFrameObserver. 카메라마다 가장 새 장 하나만 둔다
class CFrameRouter final : public QObject, public IFrameObserver
{
public:
    void OnFrame(const std::string& sSerialNumber, const cv::Mat& image) override; // SDK의 스레드
    // 그 카메라의 가장 새 장. 한 장도 없으면 빈 행렬. 그리기 스레드에서 CVideoItem이 부른다
    [[nodiscard]] cv::Mat GetLatest(const std::string& sSerialNumber) const;
    // 그 카메라의 장을 놓는다. 화면 스레드. 칸이 사라질 때와, 줄이 연결하는 중이 될 때 부른다.
    // 체크를 풀면 칸이 먼저 사라지고 연결은 나중에 끊기므로, 그 사이에 온 장 하나가 남는다. 다시 연결할 때 그것이 보이지 않게 한다
    void Forget(const std::string& sSerialNumber);
signals:
    void FrameArrived(const QString& serialNumber); // 화면 스레드에서. 그 카메라를 그리는 CVideoItem이 update()를 부른다
};

// screen/SettingText.h — 설정의 이름과 값의 글 (명세 5.1의 4, 5.2의 1, 8.2의 3)
[[nodiscard]] QString GetSettingName(CameraSetting setting);               // "노출 시간", "게인", "초당 장수", "화이트 밸런스의 빨강", "화이트 밸런스의 파랑"
[[nodiscard]] QString GetSettingText(CameraSetting setting, double value); // "9.5 ms", "6.0 dB", "3장", "24"

// screen/SetText.h — 묶음 번호의 글 (명세 6.4의 1)
[[nodiscard]] QString GetSetNumberText(size_t number); // "003", "1000"

// screen/VideoItem.h — QML의 VideoItem. 카메라 한 대의 가장 새 장을 비율을 지켜 잘리지 않게 그린다 (명세 4.1의 3, 5).
// final이 아니다. QML이 만드는 형식(QML_UNCREATABLE이 없는 것)은 Qt가 그것을 상속한 클래스를 만들기 때문에
// final이면 빌드되지 않는다. 만들 수 없는 형식인 뷰모델과 CFrameRouter는 final이다
class CVideoItem : public QQuickItem
{
    // QML이 넣는 것: router(FrameRouter), camera(시리얼 번호)
protected:
    QSGNode* updatePaintNode(QSGNode* pOldNode, UpdatePaintNodeData* pData) override;
};
```

뷰모델과 모델은 `QObject`이고 화면 스레드에서만 쓴다. 생성자는 그 클래스를 만드는 쪽이 정한다. 쓰는 것은 다음과 같다.

| 클래스 | 쓰는 것 | 맡는 것 |
|---|---|---|
| `CWorkspaceViewModel` | 작업 스레드, `CSettingsKeeper`, `CCameraViewModel`, SDK가 있는지 | 보여주는 작업 공간. 바꾸면 `SetWorkspace`를 작업으로 넣는다. 카메라 작업 공간을 보여줄 때 `CCameraViewModel::FindOnce`를 부른다(명세 3.1의 1, 9.2의 1) |
| `CCameraDeskViewModel` | 카메라 스레드, 연결 스레드, `CCameraLink`, `CCameraRoster`(`Select`만), `CCameraNoticeBoard`(`Dismiss`, `ShowLogged`), `CSetCapture`, `CCameraWatch`, `CCameraTuning`(`HalveFrameRate`만), `CCameraEvents`, `CCameraViewModel`, 아래 다섯, `CFrameRouter`, 로그 파일의 경로 | 체크, 고르기, 동시 촬영을 작업으로 넣는다. 타이머. 도구 모음과 상태 줄의 글. 누를 수 있는 때(`GetCameraActions`) |
| `CCameraListModel` | `CCameraEvents` | 목록의 줄 |
| `CVideoCellModel` | `CCameraEvents`, `CFrameRouter`(`Forget`) | 영상의 칸과 칸 위의 글 |
| `CCameraSettingsViewModel` | 카메라 스레드, `CCameraTuning`, `CCameraEvents`, 로그 파일의 경로 | 고른 카메라의 설정과 밝기 분포. 저장한 설정의 사본. 카메라마다 받아 둔 값. 슬라이더의 값을 모아 보내기. `SendWaiting()`은 보내지 않고 둔 값을 모두 지금 넣는다: `CCameraDeskViewModel`이 묶음을 찍기 전에 부른다(「묶음」) |
| `CSetListModel` | `CCameraEvents` | 묶음 목록의 사본, 보고 있는 묶음과 그 이미지의 주소(`MakeImageUrl`). 묶음마다의 글(차이 또는 "<수>대만")과, 빠진 카메라가 없는 묶음만으로 정하는 머리의 "가장 큰 값"과 "시계가 다른 카메라 사이는 재지 못함"(명세 6.4의 1~3). 찍기가 끝나면(`CaptureChanged`가 없음을 알리면) 스스로 실시간 영상으로 돌아간다(명세 6.1의 5) |
| `CCameraNoticeViewModel` | `CCameraEvents` | 알림의 문구와 단추(명세 8.2의 3). 단추를 누르면 스스로 숨기고 그 알림과 함께 `ActionRequested`를 내보낸다 |

- `CCameraDeskViewModel`은 유스케이스와 뷰모델을 구조체 둘(`CameraDeskUseCases`, `CameraDeskParts`)로 받는다. 검사의 `InspectorUseCases`, `InspectorParts`와 같은 방법이다. 켤 때 `StartUp()`(저장한 설정을 읽게 하고 타이머를 켠다), 끌 때 `BeginShutdown()`(타이머를 멈추고 연결 스레드에 `CloseAll`을 넣고 바로 돌아온다)을 부른다. 첫 찾기는 이 객체를 만든 뒤에 시작한다.
- 뷰모델끼리 부르는 방향: `CCameraDeskViewModel`이 다른 다섯의 함수를 부르고, 반대 방향은 Qt 시그널이다. `CCameraNoticeViewModel::ActionRequested`를 `CCameraDeskViewModel`이 받아 화면 스레드에서 `CCameraNoticeBoard::Dismiss`를 바로 부르고, 그다음에 그 단추의 일(`CCameraViewModel::Find`, `CCameraTuning::HalveFrameRate`)을 작업으로 넣는다. `Dismiss`를 작업으로 넣으면 앞선 작업이 방금 띄운 알림을 사람이 읽기 전에 지울 수 있다.
- 작업을 넣는 뷰모델은 검사 설계처럼 `Post`에 `onFailure`를 넘긴다. `onFailure`는 그 작업 스레드에서 `CCameraNoticeBoard::ShowLogged(UnexpectedError{로그 파일의 경로})`를 부른다. 「이름 붙여 저장」의 작업만은 창 안의 글로 보여준다. 작업 공간의 저장(`CWorkspaceViewModel`)만은 알리지 않고 로그에만 남긴다: 카메라 SDK가 없는 프로그램에는 이 알림이 없고, 다음에 켤 때 전의 작업 공간으로 켜질 뿐이다.
- `CCameraViewModel`이 더하는 것:

```cpp
// screen/CameraViewModel.h — 더하는 것
void FindOnce(); // 프로그램을 켠 뒤 한 번도 찾지 않았을 때만 Find()를 부른다 (명세 3.1의 1)
// CInspectorViewModel이 검사를 시작하고 끝낼 때 부른다. 검사하는 동안 끝난 찾기는 검사 작업 공간에 알리지 않는다 (검사 명세 5.1의 7)
void SetInspecting(bool bInspecting);
signals:
    void SearchFailed(); // 찾기 작업이 예상하지 못한 오류로 끝났다. CCameraDeskViewModel이 받는다
```

- `SearchFailed`를 받으면 `CCameraDeskViewModel`이 카메라 스레드에 `CCameraNoticeBoard::ShowLogged(UnexpectedError{로그 파일의 경로})`를 넣는다. 그 작업은 `CCameraRoster`를 건드리지 않으므로 목록은 그대로다(명세 3.1의 10). 검사 작업 공간에는 지금처럼 실시간 캡처 모드일 때만, 그리고 검사 중이 아닐 때만 알린다.
- `CInspectorViewModel`은 켠 뒤에 `StartupOutcome::workspace`를 `CWorkspaceViewModel::ShowAtStart`에 넘긴다.
- 문구는 그것을 보여주는 뷰모델의 `.cpp`가 만든다(검사 설계). 열과 행의 수(명세 4.1의 2)는 `VideoGrid.qml`이 칸의 수에서 계산한다.

### QML이 보는 것

`main.cpp`가 `Main.qml`에 넣는 것에 둘을 더한다: `workspace`(`WorkspaceViewModel`), `cameraDesk`(`CameraDeskViewModel`, SDK가 없으면 `null`). `cameraDesk`는 `required`가 아니다. 나머지 카메라 작업 공간의 객체는 `cameraDesk`의 바뀌지 않는 속성으로 받는다.

| QML 파일 | 받는 것 | 보여주는 것 |
|---|---|---|
| `Main.qml` | 지금의 다섯과 `workspace`, `cameraDesk` | `WorkspaceSwitch`와, 두 작업 공간 가운데 하나. 다른 하나는 없애지 않고 숨긴다(명세 2의 3). 창을 닫는 길은 그대로다 |
| `WorkspaceSwitch.qml` | `workspace`, 두 알림이 보이는지 | 「카메라」와 「검사」, 알림의 점, "카메라 SDK가 없습니다"(명세 2의 1, 4, 5). 창 위에 다른 창이 열려 있으면 누를 수 없다 |
| `InspectWorkspace.qml` | 지금의 다섯 | 지금 `Main.qml`에 있는 검사 화면 전부와 세 창 |
| `CameraWorkspace.qml` | `cameraDesk`, `cameras` | 아래 파일들 |
| `CameraToolBar.qml` | `cameraDesk`, `cameras` | 「다시 찾기」, 연결한 수, 포트마다의 받는 양, 「동시 촬영」 |
| `NoticeBar.qml` (바뀜) | `shown`, `error`, `text`, `buttonText`와 시그널 `actionRequested` | 두 작업 공간이 저마다 하나씩 쓴다. 지금은 `NoticeViewModel`을 받는다(`visionInspector/screen/qml/NoticeBar.qml:7`) |
| `CameraList.qml` | `cameraDesk` | 목록과 체크 |
| `VideoGrid.qml`, `VideoCell.qml` | `cameraDesk` | 격자, 크게 보기, 칸 위의 글. 크게 보는 것은 QML의 상태다(명세 4.2) |
| `SetView.qml` | `cameraDesk.sets` | 고른 묶음의 저장된 이미지(`Image`, `image://inspection/…`), 「실시간으로」 |
| `CameraSettingsPanel.qml`, `BrightnessPanel.qml`, `PresetPanel.qml`, `PresetDialog.qml` | `cameraDesk.settings` | 오른쪽 칸의 세 상자와 「이름 붙여 저장」 창 |
| `SetStrip.qml` | `cameraDesk.sets` | 묶음 목록 |
| `CameraStatusLine.qml` | `cameraDesk` | 상태 줄 |

- 검사 화면의 항목은 `InspectWorkspace.qml`로 옮겨도 `objectName`을 그대로 둔다. 지금의 QML 테스트가 그 이름으로 항목을 찾는다.
- `cameraDesk`가 `null`인 채로 띄우는 것과, `VideoItem`이 QML에서 만들 수 없는 형식인 `FrameRouter`를 속성으로 받는 것은 경고 없이 뜨고 `all_qmllint`도 통과한다.
- 안쪽 컴포넌트에서 바깥의 id를 쓰는 QML 파일은 맨 위에 `pragma ComponentBehavior: Bound`를 둔다. 없으면 qmllint가 경고하고, 경고는 게이트에서 실패다. `Main.qml`이 `cameraDesk`가 있을 때만 `CameraWorkspace`를 띄우는 곳(`Loader`의 `sourceComponent`)이 여기에 든다.

**`workspace`**: 속성 `camera`(bool, 카메라 작업 공간을 보여준다), `cameraAvailable`(bool). 함수 `Show(bool bCamera)`.

**`cameraDesk`**

| 속성 | 형식 | 뜻 |
|---|---|---|
| `list`, `cells`, `settings`, `sets`, `notice`, `frames` | `CameraListModel`, `VideoCellModel`, `CameraSettingsViewModel`, `SetListModel`, `CameraNoticeViewModel`, `FrameRouter` | 바뀌지 않는다 |
| `selectedSerial` | string | 고른 카메라. 없으면 빈 문자열 |
| `connectedText` | string | 연결한 수 |
| `portLoads` | list | 하나가 `{ text: string, share: real, high: bool, limited: bool }`. 비어 있으면 "쓰는 포트 없음"(명세 4.3의 5~6) |
| `canFind`, `canCaptureSet` | bool | `CameraActions`의 값 |
| `captureText` | string | 「동시 촬영」과 그 수(명세 6.1의 1) |
| `statusText`, `setCountText` | string | 상태 줄의 왼쪽과 오른쪽. 왼쪽은 찍는 중, 찾는 중, 그 밖의 차례로 앞의 것이 이긴다. 저장 폴더는 그 밖의 글 뒤에만 붙는다 |

함수: `Check(string serial, bool checked)`, `Select(string serial)`, `CaptureSet()`.

**`list`의 role**: `serial`, `name`, `detailText`(모델 이름, 포트, 크기, 흑백 또는 컬러), `statusText`, `statusKind`(`found`, `connecting`, `connected`, `lost`, `inUse`, `inspecting`), `checked`, `checkable`.

**`cells`의 role**: `serial`, `name`, `rateText`, `lostText`(없으면 빈 문자열), `overlayText`(연결 끊김과 검사 중일 때의 글 두 줄. 줄은 `\n`으로 나눈다), `overlayKind`(`lost`, `inspecting`, 글이 없으면 빈 문자열. 시안에서 연결 끊김의 첫 줄만 빨갛다).

**`settings`**

| 속성 | 형식 | 뜻 |
|---|---|---|
| `kind` | string | `values`(값을 보여준다), `hint`(안내를 보여준다, 명세 5.1의 9) |
| `hintText` | string | 안내 |
| `canChange`, `canUsePresets` | bool | `CameraActions::bChangeSettings`, `bUsePresets` |
| `exposureText`, `gainText`, `frameRateText`, `balanceText` | string | 노출 시간과 게인과 초당 장수는 `GetSettingText`(명세 5.1의 4의 자릿수와 단위. 초당 장수는 `GetAdjustable`의 값으로). 화이트 밸런스는 카메라가 알려 준 숫자 그대로(명세 5.2의 1) |
| `exposurePosition` | real | 0~1. 로그 눈금의 자리(명세 5.1의 3) |
| `gain`, `gainMinimum`, `gainMaximum` | real | |
| `frameRate`, `frameRateMaximum` | int | |
| `color`, `balancing` | bool | 컬러 카메라다, 맞추는 중이다. 맞추는 동안 「한 번 맞추기」는 「그만」이다(명세 5.2의 2) |
| `histogram` | `list<real>` | 64칸. 비워 둘 때는 빈 목록 |
| `clippedText`, `clippedHigh` | string, bool | 하얗게 날아간 곳의 비율과, 1%를 넘는지 |
| `presetNames` | `list<string>` | 고른 카메라와 같은 모델의 것. 이름 순서 |
| `defaultPresetName`, `saveErrorText` | string | 저장 창에 처음 적을 이름, 창 안에 보여줄 문제 |

함수: `SetExposurePosition(real position, bool released)`, `SetGain(real value, bool released)`, `SetFrameRate(int value, bool released)`, `BalanceOnce()`, `StopBalance()`, `LoadPreset(int index)`, `bool HasPreset(string name)`, `SavePreset(string name)`. 시그널: `PresetSaved()`(창을 닫는다).

**`sets`**: role `numberText`, `missingFlags`(`list<bool>`, 카메라마다), `badgeText`, `badgeKind`(`ok`, 빠진 카메라가 있거나 차이가 목표를 넘으면 `ng`, 잴 수 없으면 `none`. 색은 이미지 목록의 판정과 같은 `Theme.getVerdictColor`가 준다. 명세 6.4의 1). 속성 `headText`, `worstText`(차이 가운데 가장 큰 값과 목표. 값이 `<b>`에 들어 있어 `Text.StyledText`로 보여준다. 묶음이 없으면 빈 문자열), `splitText`("시계가 다른 카메라 사이는 재지 못함". 둘 이상의 시계에 나뉜 묶음이 없으면 빈 문자열. 앞의 " · "는 QML이 붙인다). 뒤의 둘은 빠진 카메라가 없는 묶음만으로 정한다(명세 6.4의 3). 그리고 `viewedIndex`(-1이면 실시간), `viewedImages`(하나가 `{ source: url, name: string, caption: string }`. `caption`은 시안의 "묶음 003 · 14:03:26.412"다), `viewedText`(묶음을 보는 동안 아래에 보여줄 "묶음 003의 이미지 4장". 실시간이면 빈 문자열). 함수 `View(int index)`, `ShowLive()`. 묶음의 차이와 `splitText`는 `sets::MeasureSpread`의 값으로 만든다.

**`notice`**: `CNoticeViewModel`과 같은 속성(`visible`, `error`, `text`, `buttonText`)과 `InvokeAction()`.

### devices/

모두 `devices/camera/`에 있다. 새 헤더는 SDK 헤더를 포함하지 않는다.

지금 코드와 명세의 차이를 메우는 방법:

| 지금 코드 | 메우는 방법 |
|---|---|
| 찾을 때마다, 연결마다 SDK의 시스템을 따로 연다(`CameraFinder.cpp:65`, `:98`, `CameraConnection.cpp:190-191`) | `CCameraHub`가 시스템 하나를 처음 쓸 때 열어 끝까지 갖는다. 신호는 포트에서 보내고(`ActionCommand`) 포트는 시스템의 것이라, 연결들이 한 시스템에 있어야 한다 |
| 찾은 카메라에 포트와 사용 중이 없다 | `CameraInfo`에 더한다 |
| 연결하면 곧바로 소프트웨어 트리거로 바꾼다(`GigECamera.cpp:85`). 바꾸기 전의 값을 읽을 틈이 없다 | `CGigECamera::Connect`를 더한다. `CCameraConnection`은 이것으로 연결하고, 촬영 방식은 `Start`가 바꾼다 |
| 받은 장을 끝이 없는 큐에 넣는다(`GigECamera.cpp:281-295`) | `CGigECamera::SetBufferHandler`를 더한다. 정해 두면 큐에 넣지 않고 함수로 넘긴다 |
| 값을 읽고 쓰는 함수가 없다 | `CCameraConnection`의 `ReadValue`, `WriteValue` |
| 받지 못한 장수를 알 길이 없다 | `CCameraConnection::ReadLostFrameCount`. 받은 장의 번호(`GetFrameID`)의 빈 곳을 센다. SDK의 `StreamLostFrameCount`는 컴퓨터의 입력 버퍼가 없어서 받지 못한 장만 세므로, 포트가 넘쳐 빠진 장이 들지 않는다(가정 6) |
| 카메라의 시계를 맞추는 기능을 다루는 함수가 없다 | `CCameraConnection`의 `ReadClockSync`, `WriteClockSync`, `ReadClock` |
| 포트의 연결 속도가 SDK에 없다 | `net::ReadLinkSpeed`가 macOS에서 읽는다 |

```cpp
// CameraInfo.h — 더하는 것
struct CameraInfo
{
    // … 있던 세 값
    std::string sPortId;  // 이 카메라를 찾은 컴퓨터의 네트워크 어댑터. NetworkPort::sId
    bool bInUse = false;  // 다른 프로그램이 쓰고 있다
};
struct NetworkPort
{
    std::string sId;
    std::string sName;
    std::optional<uint64_t> linkBitsPerSecond; // 알 수 없으면 없음
};

// CameraValue.h — 새로
enum class CameraValueId { ExposureMs, GainDb, FrameRate, BalanceRed, BalanceBlue };
struct CameraValueState { double value = 0.0; double minimum = 0.0; double maximum = 0.0; };
struct TriggerState // 카메라가 알려 준 값 그대로
{
    std::string sMode;
    std::string sSource;
    int64_t groupKey = 0;  // 신호의 키 가운데 읽을 수 있는 둘. 쓰기만 되는 키(ActionDeviceKey)는 여기에 없다
    int64_t groupMask = 0;
};
enum class CaptureMode { Continuous, OnRequest, OnSignal };
enum class PixelClass { Mono8, Bayer8, Other };
struct ImageFormat
{
    int iWidth = 0;
    int iHeight = 0;
    PixelClass pixelClass = PixelClass::Other;
    std::string sPixelFormat;
    size_t bytesPerFrame = 0;
};

// GrabbedFrame.h — 새로
struct GrabbedFrame
{
    cv::Mat image;            // 8비트 1채널 또는 8비트 3채널(BGR). 장마다 새로 만든 것이다
    int64_t timestampNs = 0;  // 카메라가 이미지에 적은 시각. 노출이 끝난 때다
    std::chrono::steady_clock::time_point receivedAt;
};

// LinkSpeed.h — 새로
namespace net
{
// 그 IPv4 주소를 가진 컴퓨터의 네트워크 어댑터의 연결 속도(bit/s). 그런 어댑터가 없거나 운영체제가 0을 주면 없음 (명세 13.3의 2)
[[nodiscard]] std::optional<uint64_t> ReadLinkSpeed(uint32_t hostAddress);
}

// CameraHub.h — 새로. 컴퓨터에 이어진 카메라 전부. SDK는 처음 Find나 Open에서 켜고, 없어질 때 끈다.
// 어느 스레드에서 불러도 되고, 포트를 다루는 일은 안에서 차례로 한다. 이것이 만든 CCameraConnection이 모두 없어진 뒤에 없앤다
struct HubSurvey
{
    std::vector<CameraInfo> cameras;
    std::vector<NetworkPort> ports; // 카메라를 찾은 포트
};
class CCameraHub final
{
public:
    explicit CCameraHub(std::shared_ptr<spdlog::logger> pLogger);
    ~CCameraHub();

    // gige::FindCameras의 약속 그대로이고, 포트와 사용 중을 더 준다. 연결된 카메라의 영상을 끊지 않는다 (가정 7)
    [[nodiscard]] std::expected<HubSurvey, CameraFailure> Find(std::chrono::milliseconds timeout, std::stop_token stopToken);
    // 그 카메라에만 연결한다. IP 주소와 다시 찾기는 지금의 CCameraConnection::Open과 같다.
    // 촬영 방식을 바꾸지 않고, 이미지를 받기 시작하지 않는다
    [[nodiscard]] std::expected<std::unique_ptr<CCameraConnection>, CameraFailure> Open(const std::string& sSerialNumber, std::chrono::milliseconds timeout, std::stop_token stopToken);
    // portIds의 포트마다 신호 하나를, 받은 순서로 잇달아 보낸다. 잠금을 쥔 채로 보내므로 두 신호 사이에 찾기가 끼어들지 못한다.
    // 신호 하나는 그 포트에서 Start(OnSignal)로 기다리는 연결이 모두 함께 찍게 한다 (가정 1).
    // 첫 신호를 보내기 바로 전에 onSending을 한 번 부른다. 인자는 그때이고, GrabbedFrame::receivedAt과 같은 시계로 잰 것이다
    [[nodiscard]] std::expected<void, CameraFailure> SendSignals(std::span<const std::string> portIds, const std::function<void(std::chrono::steady_clock::time_point sentAt)>& onSending);
};

// CameraConnection.h — 바뀐다. 카메라 한 대와의 연결. 없애면 받기를 멈추고 연결을 끊는다. 카메라의 값은 되돌리지 않는다.
// 만드는 곳은 CCameraHub::Open 하나다. 값을 읽고 쓰는 함수는 1초 안에 돌아오고, 카메라가 답하지 않으면(SDK의 통신 오류나 시간 초과) TimedOut이다.
// 실패를 스스로 남기지 않는다
class CCameraConnection final
{
public:
    ~CCameraConnection();

    [[nodiscard]] const ImageFormat& GetFormat() const noexcept;
    [[nodiscard]] std::expected<CameraValueState, CameraFailure> ReadValue(CameraValueId id);
    [[nodiscard]] std::expected<void, CameraFailure> WriteValue(CameraValueId id, double value);
    [[nodiscard]] std::expected<void, CameraFailure> StartWhiteBalance();
    [[nodiscard]] std::expected<bool, CameraFailure> IsWhiteBalanceRunning();
    [[nodiscard]] std::expected<void, CameraFailure> StopWhiteBalance();
    [[nodiscard]] std::expected<TriggerState, CameraFailure> ReadTrigger();
    // 촬영 방식(sMode)과 촬영 신호를 받는 방법(sSource)을 trigger의 값으로 한다. 되돌릴 때 쓴다.
    // 카메라는 촬영 방식이 On인 동안에만 촬영 신호를 받는 방법을 쓰게 한다. 그 순서는 이 함수가 지킨다:
    // 촬영 방식이 Off면 On으로 바꾸고, 받는 방법을 쓰고, 그다음에 촬영 방식을 쓴다.
    // bSignalKeys가 true면 신호의 키도 쓴다: 읽을 수 있는 둘은 trigger의 값으로, 쓰기만 되는 키에는 0을. false면 키를 건드리지 않는다
    [[nodiscard]] std::expected<void, CameraFailure> WriteTrigger(const TriggerState& trigger, bool bSignalKeys);
    // 다른 카메라와 시계를 맞추는 기능 (가정 2)
    [[nodiscard]] std::expected<bool, CameraFailure> ReadClockSync();
    [[nodiscard]] std::expected<void, CameraFailure> WriteClockSync(bool bOn);
    // 이 카메라가 맞춘 시계의 이름. 같은 시계에 맞춘 카메라들은 같은 글을 준다.
    // 기능이 꺼져 있거나 아직 맞추는 중이면 없음. 카메라의 어느 값으로 아는지는 아래 글에 적었다 (가정 2)
    [[nodiscard]] std::expected<std::optional<std::string>, CameraFailure> ReadClock();

    using FrameHandler = std::function<void(const GrabbedFrame& frame)>;
    // 촬영 방식을 바꾸고 그 방식으로 받기 시작한다. 앞의 방식으로 와 있던 이미지는 버린다.
    // Continuous: 받은 장마다 onFrame을 SDK의 스레드에서 부른다. OnRequest, OnSignal: WaitForImage로 내준다.
    // OnRequest와 OnSignal로 바꿀 때는 촬영 방식을 On으로 바꾼 뒤에 촬영 신호를 받는 방법을 쓴다.
    // OnSignal은 신호의 키 셋도 카메라에 넣는다
    [[nodiscard]] std::expected<void, CameraFailure> Start(CaptureMode mode, FrameHandler onFrame);
    // OnRequest일 때. 약속은 그대로다
    [[nodiscard]] std::expected<void, CameraFailure> Trigger();
    // 전: std::expected<cv::Mat, CameraFailure>
    [[nodiscard]] std::expected<GrabbedFrame, CameraFailure> WaitForImage(std::chrono::milliseconds timeout);
    [[nodiscard]] std::expected<uint64_t, CameraFailure> ReadLostFrameCount(); // 연결한 뒤의 이미지 번호의 빈 곳. Start를 다시 불러도 이어서 센다 (가정 6)
};

// GigECamera.h — 더하는 것. 있던 함수의 약속은 그대로다
// Initialize에서 소프트웨어 트리거로 바꾸는 일만 뺀 것: IP 주소, 연결, 스트림과 콜백. 카메라의 촬영 방식을 건드리지 않는다
// pause는 연결 시도 사이마다 end까지 기다리고 그 포트를 다시 준다. 포트가 목록에 없으면 nullptr. CCameraHub가 기다리는 동안 잠금을 놓는 데 쓴다.
// 비어 있으면 그냥 기다린다(Initialize와 CGigEManager)
using Pause = std::function<IStInterface*(std::chrono::steady_clock::time_point end)>;
[[nodiscard]] std::expected<void, CameraFailure> Connect(IStInterface* pInterface, uint32_t deviceIndex, std::chrono::milliseconds timeout, std::stop_token stopToken, const Pause& pause = {});
// Connect나 Initialize가 성공한 뒤에만 부른다
[[nodiscard]] IStDevice& GetDevice() noexcept;
// 받은 버퍼마다 SDK의 콜백 스레드에서 부른다. 정해 두면 SetFrameQueue의 큐에는 넣지 않는다. Connect보다 먼저 정한다
using BufferHandler = std::function<void(IStStreamBuffer& buffer)>;
void SetBufferHandler(BufferHandler onBuffer);
// 소프트웨어 트리거로 바꾼다. Initialize가 하던 일이고, CCameraConnection::Start(OnRequest)도 쓴다
void SetUpSoftwareTrigger();
// 클래스 밖의 함수. 이 연결의 명령을 0.2초씩 두 번만 기다리게 한다. 값을 읽고 쓰는 1초의 약속과, 답하지 않는 카메라를 빨리 놓는 데 쓴다
void ShortenWaitForAnswers(IStDevice& device);
```

- 단위를 옮기는 곳은 `devices/camera`다. `ReadValue(ExposureMs)`는 카메라의 µs를 ms로 바꿔서 주고, `ReadValue(GainDb)`는 카메라의 숫자에 0.1을 곱해서 준다(가정 9). `WriteValue`는 거꾸로 한다. 여기에 둬야 `FakeCamera`로 테스트된다. `BalanceRed`와 `BalanceBlue`는 카메라의 숫자를 그대로 준다.
- 실제 카메라 4대로 확인한 것. 아래 이름은 카메라와 포트의 값이고, 이것들을 아는 곳은 `devices/camera`뿐이다.
  - 촬영 신호를 받는 방법(`TriggerSource`)은 촬영 방식(`TriggerMode`)이 Off인 동안 읽기만 된다.
  - 신호: 카메라에 `TriggerSelector`=FrameStart, `TriggerMode`=On, `TriggerSource`=Action0과 키 셋(`ActionDeviceKey`, `ActionGroupKey`, `ActionGroupMask`)을 넣고, 포트에 같은 키 셋을 넣은 뒤 `ActionCommand`를 실행한다. `ActionDeviceKey`는 쓰기만 된다.
  - 시계: `PtpEnable`이 맞추는 기능이다. `ReadClock`은 `PtpDataSetLatch`를 실행한 뒤 `PtpStatus`가 Master나 Slave면 `PtpGrandmasterClockID`의 글을, 아니면 없음을 돌려준다.
  - 초당 장수(`AcquisitionFrameRate`)는 읽고 쓸 수 있고, 낮춰도 노출 시간은 따라 바뀌지 않았다.
  - 받지 못한 장수: 포트를 넘치게 하면 이미지 번호의 빈 곳이 빠진 장수와 같았다. `StreamLostFrameCount`는 0이었다(가정 6).
  - 케이블이 빠진 카메라에서는 읽기도 쓰기도 0.4초 뒤에 `GC_ERR_IO`(-1010)로 끝난다.
- 로그의 규칙은 검사 설계의 `devices/`와 같다. 결과로 돌려주는 실패는 남기지 않는다.
- `gige::FindCameras`와 지금의 `CCameraConnection::Open`은 없어진다. `visionInspector/camera/CGigECameraGateway`만 쓰던 것이고(`visionInspector/camera/GigECameraGateway.cpp:87-101`), 그 클래스도 없어진다.

## 대안과 트레이드오프

| 정한 것 | 고른 안 | 버린 안과 그 이유 |
|---|---|---|
| 카메라 작업 공간의 유스케이스를 두는 곳 | 새 디렉터리 `cameraUsecase/`와 타깃 `visionCameraUsecase`. `usecase/`를 향한다 | **`usecase/`에 함께 둔다**: 타깃이 하나라 검사의 유스케이스와 카메라의 유스케이스가 서로를 이름으로 불러도 빌드된다. 방향을 리뷰로만 지켜야 하고, 헤더가 70개를 넘는다. 고른 안의 값: 타깃과 테스트 디렉터리가 하나씩 늘고, 두 작업 공간이 함께 쓰는 값은 `usecase/`에 남는다 |
| 카메라를 누가 갖는가 | `cameraUsecase/CCameraRoster`가 연결을 모두 갖고, 검사는 `ICameraGateway` 뒤에서 빌려 쓴다 | **`camera/` 어댑터가 연결을 나눠 준다**: 한 번에 한 작업 공간이라는 규칙(명세 7절)이 어댑터에 들어가 가짜로 테스트하지 못한다. **넘겨줄 때 끊고 검사가 새로 연결한다**: 명세 7의 2가 넘겨준다고 정했고, 넘겨줄 때마다 연결하는 4초가 든다. **`CLiveCapture`가 `CCameraRoster`를 직접 받는다**: `usecase/`가 `cameraUsecase/`를 향하게 되고, `CLiveCapture`의 테스트가 모두 바뀐다 |
| 찾은 카메라의 목록을 함께 쓰는 방법 | 찾기를 시작하는 곳은 `CCameraViewModel` 하나, 결과를 갖는 곳은 `CCameraRoster` 하나 | **`CSharedCameraGateway`가 두 요청을 하나로 묶는다**: 찾는 중이라는 표시가 두 뷰모델에 따로 있게 되고, 한쪽의 찾기가 끝난 것을 다른 쪽에 알리는 길이 더 필요하다. 검사 명세 6.1도 "카메라를 찾는 중"을 하나로 본다 |
| SDK의 시스템 | `CCameraHub`가 하나를 열어 둔다 | **지금처럼 찾을 때마다, 연결마다 연다**: 포트에서 보내는 신호를 보낼 시스템이 정해지지 않고, 한 프로세스에 시스템 여럿이 함께 있어도 되는지를 또 확인해야 한다. 고른 안의 값: `gige::FindCameras`와 그 테스트를 옮겨야 하고, 가정 7에 기댄다 |
| SDK를 부르는 스레드 | 포트의 일은 `CCameraHub`의 잠금 하나로, 카메라 한 대의 일은 `CCameraRoster`가 한 번에 한 스레드로. 서로 다른 카메라는 함께 | **SDK를 부르는 스레드를 하나로 한다**: 가정 8이 필요 없다. 그러나 연결하는 30초 동안 다른 카메라의 값을 보낼 수 없어 명세 3.2의 2를 지키지 못하고, 검사의 촬영 요청도 그 스레드로 넘겨야 한다. **연결을 짧은 조각으로 나눠 한 스레드에서 번갈아 돌린다**: `CGigECamera`의 연결을 상태 기계로 다시 써야 한다. 고른 안은 가정 8이 틀려도 잠금 하나로 그 안과 같아진다 |
| 카메라 작업 공간의 스레드 | 카메라 스레드(짧은 일)와 연결 스레드(오래 걸리고 한 번에 하나인 일) | **하나로 한다**: 위와 같은 까닭으로 연결이 값을 막는다. **묶음 찍기를 카메라 스레드에 둔다**: 5초 동안 살피기가 멈추고, 연결과 묶음 찍기가 함께 돌 수 있어 포트의 잠금에서 신호가 늦어진다. **카메라마다 스레드를 둔다**: 묶음과 차례로 하는 연결을 여러 스레드 사이에서 맞춰야 한다. 고른 안의 값: 누를 때 연결 스레드가 하던 일 하나가 끝난 뒤에 신호를 보낸다. 연결하는 중이면 누를 수 없으므로(명세 6.1의 1) 그 일은 다시 연결하는 시도(길어야 5초)이거나 카메라를 끊는 일이다(명세 6.1의 7) |
| 시간으로 일어나는 일 | 화면의 타이머가 `Tick(지금)`과 `SettleNext(지금)`을 작업으로 넣는다 | **`cameraUsecase/`가 스레드와 타이머를 갖는다**: 5초와 10초의 규칙을 테스트하려면 진짜로 기다리거나 시계 포트를 더 둬야 한다. **화면의 타이머가 규칙도 갖는다**: 끊김과 다시 연결의 규칙이 Qt 층에 들어간다 |
| 연결 끊김을 아는 방법 | `CFrameFeed`의 마지막으로 받은 때(5초) | **SDK의 `EventDeviceLost`**: 명세 3.4의 1과 다른 기준이 하나 더 생기고, 사건을 받는 스레드가 늘어난다 |
| 값의 포트 | 설정 다섯의 이름(`CameraSetting`)으로 읽고 쓴다 | **노드 이름과 글로 아무 값이나 읽고 쓴다**: 카메라의 말(`ExposureTime`)이 `cameraUsecase/`까지 올라온다. 지금 필요한 것은 다섯뿐이다 |
| 신호의 키의 처음 값을 두는 곳 | `ShootingSetup`에 함께 둔다. 되돌릴지는 `RestoreShooting`의 `bSignalKeys`로 알린다 | **`ILiveCamera`에 키를 읽고 되돌리는 함수를 따로 둔다**: 함수가 둘 늘고, 읽는 때와 되돌리는 때가 촬영 방식과 같은데 따로 부르게 된다. **어댑터가 처음 값을 기억한다**: 다시 연결하면 연결 객체가 새것이라 사라진다(명세 3.4의 5). **끊을 때 언제나 되돌린다**: 키를 넣은 적이 없는 카메라의, 읽지 못하는 키에도 0을 쓰게 된다 |
| 처음 값을 갖는 곳 | `CCheckedCamera`. 다시 연결돼도 같은 객체 | **`camera/` 어댑터나 `CCameraConnection`이 갖는다**: 다시 연결하면 연결 객체가 새것이라 처음 값이 사라지고(명세 3.4의 5), 무엇을 되돌리는지가 어댑터에 들어간다 |
| 알림을 갖는 곳 | `cameraUsecase/CCameraNoticeBoard` | **검사처럼 뷰모델이 갖는다**: 알림이 네 스레드에서 생기고, 알린 일이 풀리면 지우는 것과 같은 카메라의 알림이면 수만 고치는 것(명세 8.2의 2, 4.3의 3)이 Qt 층에 들어간다 |
| 알림의 형식 | `CameraNotice`를 따로 둔다. 겹치는 네 형식은 `usecase/Notice.h`의 것 | **`Notice`에 열 가지를 더한다**: 검사의 `CNoticeViewModel`과 `LogNotice`가 쓰지 않는 형식을 다뤄야 한다 |
| `CameraNotice`를 받는 두 함수의 이름 | `IsErrorCameraNotice`, `LogCameraNotice`로 따로 준다 | **`IsErrorNotice`, `LogNotice`의 오버로드로 두고 "variant로 감싸서 넘긴다"를 약속으로 적는다**: 겹치는 네 형식을 감싸지 않은 호출이 빌드되지 않으므로 잘못 도는 일은 없지만, 새 파일을 쓰는 사람마다 그 오류를 만나고 약속을 찾아봐야 한다. 이름이 다르면 약속이 필요 없다 |
| 관찰자 | 포트 다섯을 `screen/CCameraEvents` 하나가 구현하고 시그널로 내보낸다 | **뷰모델마다 자기 포트를 구현한다**: 관찰자가 유스케이스보다 먼저 있어야 해서, 유스케이스를 받는 뷰모델은 관찰자가 될 수 없다. 스레드를 넘기는 코드도 다섯 곳에 생긴다 |
| 영상을 그리는 방법 | `QQuickItem`과 `QSGSimpleTextureNode`(`CVideoItem`) | **`QQuickImageProvider`**: 장마다 주소를 바꿔 다시 읽게 해야 하고, 파일에서 읽는 지금의 것은 이 용도가 아니다. **Qt Multimedia의 `VideoOutput`**: 새 모듈을 링크해야 한다 |
| 묶음의 저장 | `ICaptureStore`에 `CreateSetFolder`를 더하고 `Save`를 그대로 쓴다. 기록 파일은 `ISetRecordWriter` | **새 포트 `ISetStore`에 모두 둔다**: 이미지를 저장하는 코드와 남은 공간을 재는 코드가 둘이 되고, 형식이 실시간 캡처와 같다는 것(명세 6.2의 1)을 테스트로만 지키게 된다. **`CreateFolder`를 카메라마다 부른다**: 카메라마다 다른 시각 폴더가 생긴다 |
| 묶음의 이미지를 보여주는 방법 | 파일에서 읽는 지금의 `CImageProvider` | **찍은 `cv::Mat`을 묶음 목록이 갖는다**: 묶음 수만큼 메모리가 는다(명세 6.4의 6) |
| 신호를 보내는 포트와 순서 | `cameraUsecase/`가 포트와 순서를 정하고(`SetParty::portIds`), `SendSignals` 한 번이 그 순서로 잇달아 보낸다 | **어댑터가 포트를 스스로 골라 보낸다**: 포트마다 하나씩, 포트 번호의 순서로 보낸다는 것은 명세 6.1의 2가 정한 동작인데 가짜로 테스트할 수 없는 곳에 들어가고, 포트 번호를 붙이는 규칙(이름 순서)이 `devices/camera`에도 있어야 한다. **포트 하나에 보내는 함수를 유스케이스가 포트마다 부른다**: 두 부름 사이에 다른 스레드의 찾기가 포트의 잠금을 얻으면 두 신호가 그만큼 벌어진다 |
| 첫 신호를 보낸 때 | `SendSignals`가 첫 신호 바로 전에 부르는 `onSending` 안에서 읽는다 | **`SendSignals`를 부르기 전에 읽는다**: 찾기가 포트를 쓰는 중이면 그것을 기다린 시간만큼 `requested_at`이 이르다. **돌아온 뒤에 읽는다**: 신호를 보내는 데 걸린 시간만큼 늦다 |
| 신호를 보내는 때 | 누른 때 바로 보낸다 | **정한 시각에 찍게 하는 예약 신호**: 시험에서는 네 대의 차이가 0.22ms로 묶음마다 같았고(바로 보내면 0.05~0.47ms), 남는 것은 모델마다 정해진 차이뿐이었다. 그러나 카메라의 지금 시각을 읽어 앞선 시각을 정하는 일과 그만큼 기다리는 일이 더해지고(시험에서는 0.5초), 시계를 맞추기 전의 카메라에는 정한 시각이 뜻이 없다. 명세 12절이 1차 버전에서 하지 않는다고 정했다. 넣게 되면 바뀌는 곳은 `SendSignals`와 그 구현이다 |
| 촬영 시각을 계산하는 곳 | `sets::MeasureSpread`가 적힌 시각에서 노출 시간을 뺀다. 묶음 목록과 파일에는 카메라가 적은 시각을 그대로 둔다 | **어댑터가 노출 시간을 뺀 시각을 준다**: 명세 6.5의 `camera_time`은 카메라가 적은 시각 그대로여야 하고, 무엇을 빼는지가 가짜로 테스트할 수 없는 곳에 들어간다 |
| 어느 시계에 맞췄는지를 아는 곳 | 카메라마다 `ILiveCamera::ReadClock`으로 읽고, 번호를 붙이고 차이를 재는 것은 `sets::`의 두 함수 | **`SendSignals`가 카메라들의 시계가 맞춰져 있었는지를 돌려준다**: 예와 아니오로는 둘 이상의 시계에 나뉜 묶음(명세 6.4의 2)을 나타내지 못하고, 신호(가정 1)와 시계(가정 2)에 기대는 코드가 한 함수에 섞인다. **어댑터가 시계의 번호까지 붙여 준다**: 번호를 줄의 순서로 붙이는 규칙(데이터 모델 4절)이 어댑터에 들어간다 |
| 밀리초 | `LocalTime`에 값 하나를 더한다 | **형식을 따로 둔다**: `IClock`에 함수가 늘고 가짜 시계도 바뀐다. 고른 안의 값: 시계에서 읽은 시각과 파일에서 읽은 시각은 밀리초가 달라 같지 않다. 그래서 쓴 것을 다시 읽어 견주는 `CReferenceFiles`와 `CPresetFile`은 파일에 적는 초까지만 견준다. 그러지 않으면 저장할 때마다 실패한다 |
| 단위를 옮기는 곳 | `devices/camera`(ms로 준다) | **`visionInspector/camera/`**: 그 어댑터에는 테스트가 없다 |
| 끌 때 끊는 방법 | 카메라마다 스레드를 따로 써서 함께 | **연결 스레드에서 차례로**: 끄기가 가정 8에 기대지 않게 되고, 네 대가 모두 답하면 약 2~3초라 된다. 그러나 스위치의 케이블이 빠져 네 대가 함께 답하지 않으면 약 7초로 5초를 넘는다(명세 9.3의 2, 「스레드」의 표). 고른 안의 값: 스레드를 카메라 수만큼 만들고, 가정 8에 기댄다 |
| 작업 공간의 저장 | 작업 스레드에 넣는다 | **카메라 스레드에 넣는다**: `CSettingsKeeper`를 두 스레드가 쓰게 되어 잠금이 필요하다. 고른 안의 값: 검사가 도는 동안 바꾼 작업 공간은 그 검사가 끝난 뒤에 저장된다. 명세 9.1의 3이 이것을 받아들였다 |
| 묶음을 찍는 중의 체크와 체크 풀기 | 「동시 촬영」을 누른 때부터 저장이 끝날 때까지 `TakeLinkTask`가 일을 내주지 않는다 | **연결 스레드의 차례에만 맡긴다**: 누르기 전에 넣어 둔 `SettleNext`가 누른 뒤에 돌면, 그 사이에 체크한 카메라에 먼저 연결하게 되어 명세 6.1의 8과 어긋나고 신호가 그만큼 늦는다 |
