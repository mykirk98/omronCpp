# VisionInspector 아키텍처 설계

Status: approved

코드 구조(모듈, 층, 공개 인터페이스)만 적는다. 동작은 동작 명세에 있다.

- 근거 문서: [동작 명세](spec.md), [데이터 모델](data-model.md), [검사 방법](inspection-method.md). "명세 5.2의 5"는 `spec.md` 5.2절의 5번 항목이다.
- 이 문서는 프로그램의 「검사」 작업 공간을 다룬다. 「카메라」 작업 공간의 구조는 [카메라 작업 공간 아키텍처 설계](../camera/architecture-design.md)(아래에서 "카메라 설계")가 정하고, 그것을 승인하면서(2026-12-29) 이 문서에서 바뀐 곳은 카메라 설계의 「배치 > 검사 아키텍처 설계에서 바뀌는 곳」에 모여 있다. "카메라 명세"는 [카메라 작업 공간 동작 명세](../camera/spec.md)다.
- 코드 블록의 주석은 그 인터페이스가 지킬 약속을 한국어로 적은 것이다. 실제 코드의 주석은 `cpp-code-style.md`대로 영어 Doxygen으로 쓴다.
- **가정**이라고 적은 것은 확인하지 못하고 둔 전제다. 기존 코드에 대한 사실은 `파일:줄`로 근거를 적었다.

## 배치

### 레포

```
omronCpp/
├── CMakeLists.txt          새로. 최상위. 아래 두 디렉터리를 함께 빌드한다
├── cmake/
│   ├── GoogleTest.cmake    새로. GoogleTest의 버전을 고정하는 한 곳
│   └── Spdlog.cmake        새로. spdlog의 버전을 고정하는 한 곳
├── devices/                기존. 카메라(camera/), 조명(light/), 콘솔 프로그램(app/). 바뀌는 것은 「devices/에서 바뀌는 파일」
└── visionInspector/        새로. 프로그램 VisionInspector
```

- 게이트(`cpp-code-style.md`)를 돌리는 곳이 레포 루트로 바뀐다. 빌드 디렉터리는 루트의 `build/`다.
- `devices/CMakeLists.txt`는 지금처럼 혼자서도 빌드된다.

### visionInspector/

디렉터리 하나가 CMake 타깃 하나이고, 그 디렉터리가 그 타깃의 include 경로다(`#include "Reference.h"`). `devices/`의 `camera/`, `light/`와 같은 방식이다. 그래서 헤더 파일의 이름은 `devices/`를 포함해 레포 전체에서 겹치지 않아야 한다. 파일 이름은 클래스 이름에서 `C`를 뗀 것이다.

```
visionInspector/
├── CMakeLists.txt
├── inspection/               판정과 검사 기준의 계산. 파일도 장치도 화면도 모른다
│   ├── LocalTime.h             현지 시각 값
│   ├── Sensitivity.h/.cpp      민감도 (명세 2.3)
│   ├── InspectionResult.h/.cpp 판정과 불량 위치 (명세 2.1, 2.2)
│   ├── Reference.h/.cpp        검사 기준 (데이터 모델 3절)
│   ├── PartGeometry.h/.cpp     부품 찾기와 맞추기 (검사 방법 2절)
│   ├── Comparison.h/.cpp       비교할 값과 규칙 (검사 방법 3~4절)
│   ├── Judge.h/.cpp            이미지 한 장의 판정 (검사 방법 5절, 명세 2.1의 2)
│   └── ReferenceBuilder.h/.cpp 검사 기준 만들기의 계산 (검사 방법 6절)
├── usecase/                  명세의 흐름과, 흐름이 바깥을 만나는 포트
│   ├── Mode.h/.cpp, Workspace.h/.cpp, InspectionItem.h/.cpp, Summary.h/.cpp, VerdictBasis.h, Notice.h/.cpp,
│   │   CameraDescriptor.h/.cpp, CameraError.h, Settings.h, ReferenceInfo.h, StorageFailure.h, Progress.h
│   │                           여러 모듈이 주고받는 값
│   ├── Overloaded.h            std::variant의 형식마다 함수 하나를 부르게 하는 템플릿
│   ├── LogEvent.h/.cpp         로그 한 줄을 조립해 남긴다 (데이터 모델 4.2)
│   ├── InspectionLog.h/.cpp    검사 한 번의 시작과 끝을 짝으로 남긴다 (데이터 모델 4.3)
│   ├── NameOrder.h/.cpp        이름 순서 (명세 1.2)
│   ├── ImageList.h/.cpp        폴더에서 이미지 찾기와 정답 (명세 4.1, 2.4)
│   ├── AllowedActions.h/.cpp   누를 수 있는 때 (명세 6.1)
│   ├── I*.h                    포트 13개 (「계층」의 표)
│   ├── SettingsKeeper.h/.cpp   지금의 설정. 바뀌면 저장한다 (명세 8.1)
│   ├── ReferenceShelf.h/.cpp   모드마다의 검사 기준 (명세 3.2)
│   ├── InspectionSession.h/.cpp 한 모드의 목록과 판정 (명세 4.2의 4~5, 4.3의 2)
│   ├── CurrentBasis.h/.cpp     한 모드의 지금 검사 기준과 민감도
│   ├── Startup.h/.cpp          켜기 (명세 8.2)
│   ├── FolderSelection.h/.cpp  이미지 폴더 고르기 (명세 4.1)
│   ├── DatasetInspection.h/.cpp 데이터셋 검사 (명세 4.2)
│   ├── Reinspection.h/.cpp     다시 검사 (명세 4.3)
│   ├── LiveCapture.h/.cpp      실시간 캡처 (명세 5.2~5.5)
│   ├── ReferenceCreation.h/.cpp 검사 기준 만들기 (명세 3.1)
│   ├── CameraSearch.h/.cpp     카메라 찾기 (명세 5.1)
│   └── ResultExport.h/.cpp     결과 저장 (명세 7절)
├── cameraUsecase/            카메라 작업 공간의 흐름과, 흐름이 바깥을 만나는 포트. 파일은 카메라 설계의 「배치」에 있다
├── storage/                  형식이 정해진 파일을 읽고 쓴다
│   ├── ImageFiles.h/.cpp       이미지 파일 읽기, 폴더의 파일 목록
│   ├── CaptureStore.h/.cpp     찍은 이미지의 폴더와 파일 (명세 5.4), 묶음의 폴더 (카메라 명세 6.2)
│   ├── ReferenceFiles.h/.cpp   검사 기준 파일 (데이터 모델 3절)
│   ├── SettingsFile.h/.cpp     settings.json (데이터 모델 2절)
│   ├── PresetFile.h/.cpp       camera-presets.json (카메라 설계)
│   ├── SetRecordFile.h/.cpp    sets.csv (카메라 설계)
│   ├── CsvResultWriter.h/.cpp  결과 CSV (명세 7절)
│   ├── FileNames.h/.cpp        시각 이름, 겹치지 않는 이름
│   └── AtomicWrite.h/.cpp      다 쓴 뒤 이름을 바꿔 넣기 (데이터 모델 1.1)
├── system/                   운영체제가 주는 것과 로그 파일
│   ├── SystemClock.h/.cpp      현지 시각
│   ├── LogFile.h/.cpp          켤 때마다 로그 파일 하나를 만들고 spdlog의 로거를 만든다 (데이터 모델 4.1)
│   ├── SpdLogger.h/.cpp        그 로거로 ILogger를 구현한다
│   └── AppFolders.h/.cpp       프로그램 폴더와 그 아래의 results/, logs/, 그리고 찍은 이미지의 위치
├── light/
│   └── VirtualLight.h/.cpp     가상 조명 (명세 5.5)
├── camera/                   카메라 SDK가 있을 때만 빌드한다
│   └── GigECameraNetwork.h/.cpp  devices/camera의 카메라를 포트에 맞춘다 (카메라 설계)
├── screen/                   Qt Quick 화면
│   ├── .qmllint.ini            qmllint가 경고에서도 실패하게 하는 설정
│   ├── JobThread.h/.cpp        작업을 차례로 돌리는 스레드
│   ├── InspectionListModel.h/.cpp  QML 목록 모델 (모드마다 하나)
│   ├── ImageProvider.h/.cpp    파일에서 읽은 이미지를 QML에 준다
│   ├── PathText.h/.cpp         경로를 화면의 글로, 폴더 고르기 창이 준 주소를 경로로 바꾼다
│   ├── InspectorViewModel.h/.cpp   모드, 시작과 정지, 민감도, 요약, 상태 줄, 끄기
│   ├── SelectionViewModel.h/.cpp   고른 이미지와 그 판정
│   ├── NoticeViewModel.h/.cpp      알림 하나 (명세 6.2)
│   ├── CameraViewModel.h/.cpp      카메라 찾기와 고르기
│   ├── ReferenceViewModel.h/.cpp   검사 기준 정보와 만들기 창
│   ├── CameraEvents, FrameRouter, VideoItem, WorkspaceViewModel, CameraDeskViewModel, CameraListModel,
│   │   VideoCellModel, CameraSettingsViewModel, SetListModel, CameraNoticeViewModel (.h/.cpp)
│   │                           작업 공간의 전환과 카메라 작업 공간의 화면 (카메라 설계)
│   └── qml/                    Main.qml(두 작업 공간 가운데 하나를 보여준다), WorkspaceSwitch,
│                               InspectWorkspace(검사 화면 전체)와, 기획서 「화면」 표의 영역마다 한 파일:
│                               TopBar, NoticeBar, ImageView, VerdictPanel, SensitivityPanel,
│                               ReferencePanel, SummaryBar, ImageStrip, StatusLine, ReferenceDialog, QuitDialog
│                               SummaryBar는 「요약」이다. 시안에서는 이미지 목록의 머리 줄이다
│                               함께 쓰는 것: Theme(시안의 색과 글자 크기, 싱글턴), Card(오른쪽 칸의 상자),
│                               ActionButton(시안의 단추), ModalWindow(두 창의 틀)
│                               카메라 작업 공간의 파일은 카메라 설계의 「배치」에 있다
├── app/                      프로그램을 조립하는 곳
│   ├── main.cpp
│   ├── CameraWiring.h
│   ├── CameraWiring.cpp        SDK가 있을 때 빌드한다
│   ├── NoCameraWiring.cpp      SDK가 없을 때 빌드한다
│   └── Info.plist              macOS 앱 번들의 정보. NSLocalNetworkUsageDescription과 NSDocumentsFolderUsageDescription이 든다
└── tests/
    ├── support/                포트의 가짜 구현. 포트마다 하나만 둔다 (Fake<포트 이름에서 I를 뗀 것>.h)
    ├── unit/<소스와 같은 디렉터리>/<파일>_test.cpp
    └── integration/            여러 층을 이어 붙인 테스트. QML 테스트(tst_*.qml)는 integration/screen/
```

`PartGeometry`와 `Comparison`은 `inspection/` 안에서만 쓴다(`Judge`, `ReferenceBuilder`, `Reference`가 쓴다). 그 함수들의 시그니처는 이 설계가 정하지 않는다. 먼저 만드는 쪽이 검사 방법의 단계에 맞춰 정하고, 뒤에 만드는 쪽이 그대로 쓴다.

### 소스 목록

소스 파일의 목록을 손으로 적지 않는다. 새 파일을 만드는 스텝이 `CMakeLists.txt`를 고치지 않아도 되게 하기 위해서다. 손으로 적으면 모든 스텝이 같은 `CMakeLists.txt`를 고치게 되어 동시에 돌 수 없다.

- 위 트리의 디렉터리마다 `CMakeLists.txt`를 하나씩 둔다: `inspection/`, `usecase/`, `cameraUsecase/`, `storage/`, `system/`, `light/`, `camera/`, `screen/`, `app/`, `tests/support/`, `tests/unit/`, `tests/unit/screen/`, `tests/integration/`, `tests/integration/screen/`. `visionInspector/CMakeLists.txt`는 패키지를 찾고 이것들을 `add_subdirectory`로 넣기만 한다.
- 각 `CMakeLists.txt`는 `file(GLOB … CONFIGURE_DEPENDS)`로 그 디렉터리의 `.h`와 `.cpp`를 모은다. `screen/`은 `qml/*.qml`도 같은 방법으로 모아 `qt_add_qml_module`에 넘긴다. 파일을 더하면 다음 빌드 때 다시 설정되어 빌드에 들어간다(작은 프로그램으로 확인했다).
- `tests/unit/`과 `tests/integration/`은 아래 디렉터리까지 `*_test.cpp`를 모으되 `screen/` 아래는 뺀다. `screen/` 아래는 그 디렉터리의 `CMakeLists.txt`가 모은다.
- `app/`만 손으로 적는다. 두 조립 파일 가운데 하나를 골라야 하기 때문이다.
- `devices/CMakeLists.txt`는 지금처럼 손으로 적는다. 그래서 `devices/`에 `.cpp`를 더하는 스텝들은 동시에 돌 수 없다.

### CMake 타깃

| 타깃 | 종류 | 디렉터리 | 링크하는 것 (이것만 이름을 부를 수 있다) |
|---|---|---|---|
| `visionInspection` | 정적 라이브러리 | `inspection/` | OpenCV `core`, `imgproc` |
| `visionUsecase` | 정적 라이브러리 | `usecase/` | `visionInspection` |
| `visionCameraUsecase` | 정적 라이브러리 | `cameraUsecase/` | `visionUsecase` |
| `visionStorage` | 정적 라이브러리 | `storage/` | `visionUsecase`, `visionCameraUsecase`, OpenCV `imgcodecs`, `Qt6::Core`(JSON만) |
| `visionSystem` | 정적 라이브러리 | `system/` | `visionUsecase`, `spdlog::spdlog` |
| `visionLight` | 정적 라이브러리 | `light/` | `visionUsecase` |
| `visionCamera` | 정적 라이브러리 | `camera/` | `visionCameraUsecase`, `deviceCamera`. `deviceCamera` 타깃이 있을 때만 만든다 |
| `visionScreen` | 정적 QML 모듈(`qt_add_qml_module`, URI `VisionInspector`). Qt가 `visionScreenplugin` 타깃도 함께 만든다 | `screen/` | `visionUsecase`, `visionCameraUsecase`, `Qt6::Quick` |
| `VisionInspector` | 실행 파일. macOS에서는 앱 번들(`MACOSX_BUNDLE`) | `app/` | 위의 전부와 `visionScreenplugin` |
| `visionTestSupport` | 정적 라이브러리 | `tests/support/` | `visionUsecase`, `visionCameraUsecase`, GoogleTest |
| `vision_unit_tests` | GoogleTest 실행 파일 | `tests/unit/` 가운데 `screen/`을 뺀 것 | `visionStorage`, `visionSystem`, `visionLight`, `visionTestSupport` |
| `vision_screen_tests` | GoogleTest 실행 파일. `QGuiApplication`을 offscreen으로 띄운다 | `tests/unit/screen/` | `visionScreen`, `visionScreenplugin`(QML의 형식 등록), `visionTestSupport` |
| `vision_integration_tests` | GoogleTest 실행 파일. `app/Launch_test.cpp`가 `VisionInspector`를 켜므로 그 뒤에 빌드한다 | `tests/integration/` 가운데 `screen/`을 뺀 것 | `visionStorage`, `visionLight`, `visionTestSupport` |
| `vision_qml_tests` | Qt Quick Test 실행 파일(offscreen) | `tests/integration/screen/` | `visionScreen`, `visionScreenplugin`, `visionTestSupport`, `Qt6::QuickTest` |

- `devices/`의 테스트 타깃 이름(`unit_tests`, `integration_tests`)은 그대로다. 한 빌드 안에서 이름이 겹치지 않게 이쪽은 `vision_`을 붙였다.
- `visionCamera`의 테스트는 두지 않는다. 값의 이름만 옮기는 어댑터이고, SDK를 다루는 코드는 `devices/`의 `unit_tests`가 가짜 카메라로 테스트한다.
- 의존 규칙을 지키게 하는 도구는 이 링크 표다. `visionInspection`과 `visionUsecase`는 Qt, 카메라 SDK, spdlog, 다른 디렉터리를 링크하지 않으므로 그 헤더를 포함하면 빌드되지 않는다. OpenCV는 include 경로가 하나라서 `imgcodecs`와 `cv::FileStorage`는 빌드가 막아 주지 못한다. 이 둘은 리뷰로 지킨다.
- spdlog를 아는 타깃은 `visionSystem`, `visionCamera`, `VisionInspector`와 `devices/`의 `deviceCamera`, `captureConsole`, 그리고 이것들의 테스트뿐이다. `deviceCamera`가 spdlog를 `PUBLIC`으로 링크하므로 `visionCamera`는 따로 링크하지 않는다.
- 설정 파일의 JSON은 `Qt6::Core`의 `QJsonDocument`로 읽고 쓴다. Qt는 이미 쓰는 라이브러리라 새 의존성이 생기지 않는다.
- `visionScreen`은 정적 QML 모듈이다. QML을 띄우는 실행 파일(`VisionInspector`, `vision_qml_tests`)은 `visionScreen`과 함께 `visionScreenplugin`도 링크한다. 그래야 `loadFromModule`과, `setInitialProperties`로 넣는 `required property`가 동작한다(작은 프로그램으로 확인했다).
- macOS에서는 `VisionInspector`를 앱 번들로 만들고, `app/Info.plist`에 `NSLocalNetworkUsageDescription`을 넣는다. 번들이라야 시스템 설정의 로컬 네트워크 목록에 이 프로그램의 이름이 나와서, 카메라를 찾지 못했을 때의 알림 문구(명세 6.2의 3)가 맞는다. 다른 운영체제에서는 그냥 실행 파일이다.
- 번들로 켜면 macOS가 문서 폴더에 접근해도 되는지 묻는다. 프로그램 폴더가 `~/Documents/VisionInspector/`이기 때문이다(데이터 모델 1절). 그래서 `app/Info.plist`에 `NSDocumentsFolderUsageDescription`도 넣는다.

### QML의 검사

`cpp-code-style.md`의 게이트는 C++ 파일만 다룬다. QML 파일에는 아래를 더한다. 실행하는 곳과 설정은 그 게이트와 같다(레포 루트, `cmake -S . -B build -DCMAKE_EXPORT_COMPILE_COMMANDS=ON` 뒤).

- 코드를 쓴 사람: `qmlformat -i <고친 .qml 파일>`을 돌리고, `cmake --build build --target all_qmllint`가 알려 주는 것을 고친다.
- 커밋하는 사람: 레포의 QML 전체를 고치지 않고 확인한다.
  - `git ls-files -z '*.qml' | xargs -0 -n 1 sh -c 'qmlformat "$0" | diff -q - "$0"'`
  - `cmake --build build --target all_qmllint`
- QML 테스트(`vision_qml_tests`)는 다른 테스트와 함께 `ctest`가 돌린다.

근거와 한계:

- `all_qmllint`는 `qt_add_qml_module`이 만드는 타깃이다. 그냥 쓰면 import 경고가 나오고도 성공으로 끝난다. 아래 둘을 두면 깨끗한 파일은 종료 코드 0에 경고 0, 나쁜 파일이 하나 있으면 종료 코드 2가 된다(작은 프로그램으로 확인했다).
  - `visionInspector/CMakeLists.txt`가 `screen/`을 넣기 전에 `set(QT_QML_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml")`을 둔다.
  - QML 파일 위의 폴더인 `visionInspector/screen/`에 `.qmllint.ini`를 두고 `[General]` 아래에 `MaxWarnings=0`을 적는다.
- `qmlformat`에는 고치지 않고 확인만 하는 옵션이 없다(`qmlformat --help`). 그래서 출력을 파일과 비교한다. 위 비교 명령은 QML 파일로 확인했다(맞는 파일은 0, 틀린 파일은 1로 끝난다).

### 카메라 SDK가 없을 때

SDK가 있는지는 CMake를 설정할 때 정해진다. 명세 1.2의 "카메라 SDK가 있는 프로그램"이 이것이다.

1. 최상위 `CMakeLists.txt`는 언제나 `add_subdirectory(devices)`를 한다. `devices/CMakeLists.txt`는 SDK를 찾지 못해도 멈추지 않고, SDK가 필요 없는 것만 만든다. 지금은 `FATAL_ERROR`로 멈춘다(`devices/CMakeLists.txt:26-30`). `devices/`를 혼자 빌드할 때도 아래 표와 같다.

| `devices/`의 타깃 | SDK가 있을 때 | SDK가 없을 때 |
|---|---|---|
| `deviceLight`, `integration_tests`(조명의 테스트) | 만든다 | 만든다 |
| `unit_tests` | 카메라, 조명, `app`의 테스트 | 조명과 `app`의 테스트만 넣고, `deviceCamera`를 링크하지 않는다 |
| `deviceCamera`, `captureConsole` | 만든다 | 만들지 않는다. 설정할 때 건너뛴 것을 알린다 |

2. `visionInspector/CMakeLists.txt`는 `deviceCamera` 타깃이 있을 때만 `camera/`를 넣는다(`visionCamera`). `app/CMakeLists.txt`는 그때 `CameraWiring.cpp`를, 아니면 `NoCameraWiring.cpp`를 `VisionInspector`에 넣는다.
3. 두 파일은 같은 함수 `wiring::CreateCameraNetwork`를 정의한다. 앞의 것은 `CGigECameraNetwork`를, 뒤의 것은 `nullptr`을 돌려준다. **프로그램은 이 값이 `nullptr`인 것으로 SDK가 없다는 것을 안다.** 매크로는 쓰지 않는다.
4. `main.cpp`는 SDK가 있는지를 `CStartup`(명세 8.2의 6)과 `CInspectorViewModel`(명세 6.1, 6.3의 4)에 넘긴다. 없으면 `CCameraSearch`와 `CLiveCapture`를 만들지 않는다. `cameraUsecase/`의 객체와 카메라 작업 공간의 뷰모델도 만들지 않는다(카메라 설계 「배치」의 카메라 SDK가 없을 때).
5. SDK가 있는 컴퓨터에서 SDK 없는 빌드를 확인하려면(명세 9.1의 4) `-DWITHOUT_CAMERA_SDK=ON`으로 설정한다. 이때 `devices/CMakeLists.txt`는 SDK가 없을 때와 똑같이 한다.

SDK와 함께 빌드한 실행 파일은 SDK가 없는 컴퓨터에서 켜지지 않는다(SDK의 동적 라이브러리를 찾지 못한다). SDK가 없는 컴퓨터에서는 그 컴퓨터에서 빌드한다(명세 1.2).

### devices/에서 바뀌는 파일

바뀌는 까닭은 넷이다.

- **검사**: VisionInspector가 카메라 한 대를 골라 쓰게 한다.
- **로거**: 직접 만든 `CLogger`를 없애고 spdlog를 쓴다.
- **트리거**: 트리거 설정에 실패해도 연결이 성공으로 끝나는 결함을 고친다(명세 5.2의 2).
- **이슈 #23**: `captureConsole`이 다시 촬영할 때 앞서 저장한 이미지를 덮어쓰는 결함을 고친다.

| 파일 (`devices/` 아래) | 바뀌는 것 | 까닭 |
|---|---|---|
| `camera/CameraInfo.h`, `camera/CameraFailure.h` | 새로. SDK 헤더를 포함하지 않는 값 형식 | 검사 |
| `camera/CameraFinder.h/.cpp` | 새로. 연결하지 않고 카메라를 찾는다 | 검사 |
| `camera/CameraConnection.h/.cpp` | 새로. 카메라 한 대에 연결해 촬영을 요청하고 이미지를 받는다 | 검사 |
| `camera/GigECamera.h/.cpp` | `Initialize`와 `StartAcquisition`의 시그니처. 생성자가 받는 로거. 실패를 스스로 남기지 않고 결과로 돌려준다. 없앨 때 답을 기다리는 시간을 줄인다. 연결하는 방법은 바꾸지 않는다 | 검사, 로거 |
| `camera/GigEManager.h/.cpp` | 생성자가 로거를 받는다. 카메라가 돌려준 실패의 원인을 남긴다. `StartAll`이 불릴 때마다 새 시각 폴더에 저장한다 | 로거, 이슈 #23 |
| `camera/ImageSaverThreadPool.h/.cpp` | 생성자가 받는 로거 | 로거 |
| `camera/GigEUtil.h/.cpp` | `UpdateDeviceIPAddress`가 받는 로거. `UpdateHeartbeatTimeout`의 출력을 없앤다 | 로거 |
| `camera/NodeMapUtil.h/.cpp` | `SetEnumeration`, `SetTriggerMode`는 설정의 이름과 넣으려던 값을 더해, `Save`, `Load`는 그대로 예외를 내보낸다 | 트리거, 로거 |
| `camera/ImageProcess.h/.cpp` | `PrintFrameInfo`, `SetSavePath`가 예외를 그대로 내보낸다 | 로거 |
| `camera/Logger.h/.cpp` | 없앤다 | 로거 |
| `app/main.cpp` | 로거를 만들어 `CGigEManager`에 넘긴다 | 로거 |
| `tests/unit/camera/` | 새 두 파일의 테스트. 지금 있는 `FakeCamera`, `FakeSystem`을 쓴다. 트리거를 설정할 수 없는 카메라의 테스트. `CapturedLog`는 `CLogger`의 출력 대신 테스트용 로거의 출력을 모으고, `CLogger`를 만들던 테스트는 그 로거를 쓴다. 다시 촬영해도 앞의 이미지가 남는지의 테스트 | 검사, 로거, 트리거, 이슈 #23 |
| `CMakeLists.txt` | 위 1번의 동작. 새 소스와 테스트. `deviceCamera`가 spdlog를 링크한다. GoogleTest와 spdlog는 `../cmake/`의 두 파일을 include한다. SDK 라이브러리를 찾는 경로는 고치지 않는다. `deviceCamera`를 링크한 `devices/` 밖의 실행 파일에도 CMake가 그 경로를 넣는 것을 확인했다(2026-12-27) | 검사, 로거 |

`light/`의 파일, `camera/config.h`, `camera/ThreadSafeQueue.h`는 바꾸지 않는다. VisionInspector는 `CGigEManager`, `CImageSaverThreadPool`, `deviceLight`를 쓰지 않는다.

카메라 작업 공간을 더하면서 바뀌는 파일은 카메라 설계의 「배치 > devices/에서 바뀌는 파일」에 있다. 위 표의 `camera/CameraFinder`는 거기서 없어지고, `camera/CameraConnection`과 `camera/CameraInfo.h`는 거기서 바뀐다.

## 계층

### 층과 의존 방향

| 디렉터리 | 층 | 맡는 것 |
|---|---|---|
| `inspection/` | 엔티티 | 이 프로그램이 없어도 있는 규칙: 판정, 민감도, 검사 기준과 그 계산 |
| `usecase/` | 유스케이스 | 명세의 흐름, 흐름이 쓰는 상태, 포트의 선언 |
| `cameraUsecase/` | 유스케이스 | 카메라 작업 공간의 흐름과 상태, 포트의 선언 (카메라 설계) |
| `storage/`, `system/`, `light/`, `camera/` | 인터페이스 어댑터 | 포트의 구현. 파일 형식, SDK, 운영체제의 말을 안쪽의 값으로 바꾼다 |
| `screen/` | 인터페이스 어댑터 | QML(뷰), 뷰모델과 목록 모델(컨트롤러와 화면에 보이는 데이터). 스레드를 넘기는 일 |
| `app/` | 프레임워크와 드라이버 | composition root. 어댑터를 골라 잇는다 |
| `devices/`, Qt, OpenCV `imgcodecs`, spdlog, 카메라 SDK | 프레임워크와 드라이버 | |

```
        ┌──▶ screen ───┐
        ├──▶ storage ──┼──▶ cameraUsecase ──┐
app ────┼──▶ camera ───┘                    ├──▶ usecase ──▶ inspection ──▶ OpenCV core, imgproc
        ├──▶ system ────────────────────────┤
        └──▶ light ─────────────────────────┘

camera ──▶ deviceCamera ──▶ 카메라 SDK, spdlog
screen ──▶ Qt Quick        storage ──▶ OpenCV imgcodecs, Qt Core        system ──▶ spdlog
```

- 모든 화살표는 안쪽을 향한다. `inspection/`은 `usecase/`를 모르고, `usecase/`는 어댑터와 Qt와 SDK와 spdlog를 모른다. 어댑터끼리는 서로를 모른다.
- `screen`, `storage`, `camera`는 `cameraUsecase/`를 향하고, `screen`과 `storage`는 `usecase/`도 바로 향한다. `usecase/`는 `cameraUsecase/`를 모른다(카메라 설계 「계층」).
- `cv::Mat`은 안쪽 두 층에서도 쓴다. 계산에 쓰는 배열이고, 검사 방법이 OpenCV의 연산으로 적혀 있기 때문이다. 파일을 읽고 쓰는 OpenCV 함수(`imread`, `imwrite`, `FileStorage`)는 `storage/`에서만 부른다.
- 안쪽 두 층이 주고받는 이미지는 언제나 8비트 1채널(흑백) 또는 8비트 3채널(BGR)의 `cv::Mat`이다. 어댑터가 이 형식으로 맞춰서 넘긴다.
- 포트는 예상한 실패를 예외로 던지지 않는다. 어댑터가 `cv::Exception`, `std::filesystem::filesystem_error`, SDK의 `GenICam::GenericException`을 잡아 결과 값으로 바꾼다.
- 유스케이스가 문제를 처리하는 곳에서 `LogNotice`로 한 번 남긴다. 알림의 이름과 원인이 들어간다(명세 6.2의 5, 데이터 모델 4.3). 어댑터와 카메라 코드는 원인을 결과에 실어 보내고 그 실패를 스스로 남기지 않는다. 같은 실패가 로그 파일에 두 번 남지 않는다.
- 예상하지 못한 오류(명세 6.2의 6)는 유스케이스도 어댑터도 잡지 않고 내보낸다. 잡는 곳은 `CJobThread` 하나다(「스레드」).
- 안쪽 두 층은 `ILogger`만 안다. 로그 파일을 여는 `app/`이 spdlog의 로거를 하나 만들어, `ILogger`의 구현(`system/CSpdLogger`)과 카메라 어댑터 양쪽에 넘긴다. 그래서 검사의 기록과 카메라 코드의 기록이 같은 파일에 들어간다(데이터 모델 4절).

### 포트

포트는 모두 `usecase/`가 선언한다.

| 포트 | 만나는 바깥 | 구현 | 쓰는 곳 |
|---|---|---|---|
| `IImageReader` | 이미지 파일 | `storage/CImageFiles` | `CDatasetInspection`, `CReinspection`, `CReferenceCreation`, `screen/CImageProvider` |
| `IImageFolder` | 폴더의 파일 목록 | `storage/CImageFiles` | `CStartup`, `CFolderSelection`, `CReferenceCreation` (`images::Find`, `images::MakeDatasetItems`를 거쳐) |
| `ICaptureStore` | 찍은 이미지의 저장, 남은 공간 | `storage/CCaptureStore` | `CLiveCapture`, `cameraUsecase/CSetCapture` |
| `IReferenceRepository` | 검사 기준 파일 | `storage/CReferenceFiles` | `CReferenceShelf` |
| `ISettingsRepository` | 설정 파일 | `storage/CSettingsFile` | `CSettingsKeeper` |
| `IResultWriter` | 결과 CSV | `storage/CCsvResultWriter` | `CResultExport` |
| `ICameraGateway`, `IConnectedCamera` | 카메라. 카메라 작업 공간과 함께 쓴다 | `cameraUsecase/CSharedCameraGateway` | `CCameraSearch`, `CLiveCapture` |
| `ILight` | 조명 | `light/CVirtualLight` | `CLiveCapture` |
| `IClock` | 시각 | `system/CSystemClock` | `CLiveCapture`, `CReferenceCreation`, `CResultExport` |
| `ILogger` | 로그 | `system/CSpdLogger` | 유스케이스 전부, `screen/CJobThread` |
| `ISessionObserver` | 화면(목록) | `screen/CInspectionListModel` | `CInspectionSession` |
| `ICaptureObserver` | 화면(조명, 저장 폴더) | `screen/CInspectorViewModel` | `CLiveCapture` |

남은 공간은 포트를 따로 두지 않고 `ICaptureStore`가 답한다. 어느 디스크인지는 저장하는 쪽이 안다.

카메라 작업 공간의 포트는 `cameraUsecase/`가 선언한다. 카메라 설계의 「계층 > 포트」에 있다. 카메라 SDK를 만나는 포트(`ICameraNetwork`, `ILiveCamera`)도 거기에 있고, `camera/CGigECameraNetwork`가 구현한다.

### 스레드

| 스레드 | 만드는 것 | 여기서 도는 것 |
|---|---|---|
| 화면 스레드 | Qt | QML, 뷰모델, 목록 모델. 파일도 장치도 건드리지 않는다 |
| 작업 스레드 | `CJobThread` 하나 | 켜기, 폴더 고르기, 데이터셋 검사, 다시 검사, 실시간 캡처(연결, 촬영, 저장, 검사), 검사 기준 만들기, 결과 저장, 설정 저장. 실시간 캡처의 연결은 `CSharedCameraGateway::Connect`이고, 카메라를 넘겨받고 돌려주는 일이 여기서 돈다 |
| 카메라 찾기 스레드 | `CJobThread` 또 하나 | `CCameraSearch::Run`만. 그 안에서 `CSharedCameraGateway::Find`가 돈다 |
| 카메라 스레드, 연결 스레드 | `CJobThread` 둘. 카메라 SDK가 있을 때만 | 카메라 작업 공간의 일 (카메라 설계 「스레드」) |
| SDK 콜백 스레드 | 카메라 SDK | `devices/camera` 안에서 받은 이미지를 큐에 넣는 데까지. 카메라 작업 공간의 영상은 카메라 설계 「스레드」를 따른다 |
| 이미지 읽기 스레드 | Qt Quick | `CImageProvider::requestImage` → `IImageReader::Read` |
| 로그 스레드 | `CLogFile`이 만드는 spdlog의 스레드 풀(스레드 하나) | 로그 파일 쓰기 |

- `CJobThread`는 넣은 작업을 넣은 순서대로 하나씩 돌린다. 그래서 `usecase/`의 상태(`CSettingsKeeper`, `CReferenceShelf`, `CInspectionSession`)와 `CCameraSearch`를 뺀 유스케이스는 작업 스레드에서만 불리고, 잠금 없이 쓴다.
- 카메라 찾기를 다른 스레드에 둔 이유: 찾는 동안에도 데이터셋 모드로 돌아가 검사를 시작할 수 있어야 한다(명세 5.1의 1). `CCameraSearch`는 상태를 갖지 않고, 마지막에 쓴 카메라의 시리얼 번호를 인자로 받는다.
- 여러 스레드에서 불리는 것은 `IImageReader`(작업, 이미지 읽기), `ILogger`(전부), `IClock`의 구현뿐이다. 이 셋은 어느 스레드에서 함께 불러도 된다. 카메라 작업 공간이 생기면서 `ICaptureStore`의 구현도 두 스레드(작업, 연결)에서 불린다. `CCaptureStore`는 바뀌는 상태를 갖지 않으므로 함께 불러도 된다.
- 검사 작업 공간의 단추만으로는 카메라 찾기와 실시간 캡처가 동시에 돌지 않는다(명세 6.1). 카메라 작업 공간의 「다시 찾기」는 검사 중에도 누를 수 있으므로 둘이 함께 돌 수 있다. 그때 SDK를 부르는 차례는 카메라 설계의 「스레드」가 정한다. 카메라 SDK는 서로 다른 스레드에서 차례로 불러도 된다. 실제 카메라 두 대로 확인했다(2026-12-28).

**화면 스레드로 넘기는 방법**

1. 뷰모델이 `CJobThread::Post`로 작업을 넣는다. 작업은 유스케이스의 `Run`을 부르고, 돌려받은 값을 `QMetaObject::invokeMethod(뷰모델, 람다, Qt::QueuedConnection)`으로 자기 뷰모델에 넘긴다.
2. 도는 중에 생기는 일(`ISessionObserver`, `ICaptureObserver`, `ProgressCallback`)은 작업 스레드에서 불린다. 구현은 받은 값을 복사해 같은 방법으로 화면 스레드에 넘기고 바로 돌아온다.
3. 넘기는 것은 값뿐이다. 포인터, 참조, `cv::Mat`은 넘기지 않는다. 카메라 작업 공간의 영상만은 `cv::Mat`을 넘긴다. 넘긴 뒤에는 아무도 고치지 않는다(카메라 설계 「스레드」).
4. "검사 중"(명세 1.2)은 화면 스레드의 `CInspectorViewModel`이 안다. 작업을 넣을 때 켜고, 끝났다는 값을 받을 때 끈다.

**예상하지 못한 오류 (명세 6.2의 3, 4, 6)**

잡는 곳은 `CJobThread` 하나다(Qt의 이미지 읽기 스레드에서 난 것만 `CImageProvider`가 잡는다). 작업 스레드와 카메라 찾기 스레드가 모두 `CJobThread`이므로 두 스레드가 같다.

1. 뷰모델은 `CJobThread::Post`에 작업과 함께 `onFailure`를 넘긴다. 작업 안에서는 예외를 잡지 않는다.
2. 작업이 예외를 내보내면 `CJobThread`가 잡아 `unexpected_error`를 `ILogger`에 Error로 한 번 남기고, `onFailure`를 부른 뒤 다음 작업을 돌린다.
3. `onFailure`는 화면 스레드로 넘어가 하던 일의 표시(검사 중, 카메라를 찾는 중, 만드는 중)를 풀고 알린다. 알림은 `UnexpectedError`이고 로그 파일의 경로가 들어간다. 검사 기준 만들기는 알림 대신 창 안에 명세 6.2의 4의 넷째 문구를 보여준다.
4. 그때까지의 판정과 찍은 이미지는 남는다. `CInspectionSession`은 함수 하나가 끝날 때마다 목록이 온전하고, 다시 검사와 검사 기준 만들기는 끝까지 간 뒤에만 바꾸기 때문이다.
5. `CLiveCapture::Run`은 예외가 빠져나갈 때도 켠 조명에 끄기를 부르고 카메라와의 연결을 끊는다.

**정지와 취소**

정지는 작업을 넣은 쪽이 쥔다. `CJobThread::Post`는 넣은 작업의 `std::stop_source`를 돌려주고, 넣은 뷰모델이 그것을 갖고 있다가 `request_stop()`을 부른다. 다른 작업에는 걸리지 않는다.

- 아직 돌지 않은 작업에도 걸린다. 「시작」은 작업을 넣자마자 "검사 중"이 되므로, 앞에 넣은 짧은 작업(설정 저장 등)이 도는 동안에도 「정지」를 누를 수 있다. 그 작업은 차례가 오면 이미 정지가 걸린 토큰을 받고 돈다.
- 그래서 토큰을 받는 `Run`은 첫 일을 하기 전에도 토큰을 확인한다. 정지가 걸려 있으면 파일도 카메라도 건드리지 않고 돌아온다.
- 넣은 작업은 버리지 않고 모두 한 번씩 돌린다. 정지가 걸린 작업도 돌아서 끝났다는 값을 화면 스레드에 넘기므로 "검사 중"이 풀린다.

| 정지를 쥐는 곳 | 넣는 작업 | 거는 때 |
|---|---|---|
| `CInspectorViewModel` | 「시작」과 「다시 검사」로 넣은 작업 | 「정지」, 끌 때의 「끄기」(명세 8.3의 2) |
| `CReferenceViewModel` | 검사 기준 만들기 작업, 창의 이미지 수 세기 | 「취소」, 다른 폴더를 골랐을 때(앞의 세기만). 끌 때는 `CInspectorViewModel`이 `CReferenceViewModel::Cancel()`을 부른다(명세 8.3의 3) |
| 쥐지 않는다 | 카메라 찾기, 켜기, 폴더 고르기, 그리고 설정 저장 같은 짧은 작업 | `CJobThread::Shutdown()`이 건다 |

| 명세 | 토큰을 확인하는 곳 |
|---|---|
| 4.2의 3 | `CDatasetInspection::Run`이 첫 장을 읽기 전에, 그리고 이미지 한 장을 마칠 때마다 |
| 4.3의 2 | `CReinspection::Run`이 첫 장을 읽기 전에, 그리고 한 장마다. 정지면 목록을 건드리지 않고 돌아온다 |
| 5.2의 5 | `CLiveCapture::Run`이 연결하기 전에, `ICameraGateway::Connect`가 연결 시도 사이에. 연결된 뒤 정지가 걸려 있으면 `CLiveCapture::Run`이 찍지 않고 끊는다 |
| 5.3의 5 | `CLiveCapture::Run`이 한 장의 저장과 검사를 마칠 때마다 |
| 3.1의 7 | `CReferenceCreation::Run`이 첫 장을 읽기 전에, 그리고 두 번의 읽기에서 이미지 한 장마다. 두 읽기 사이의 `CReferenceBuilder::FindParts`와 다 읽은 뒤의 `Finish`가 1초보다 짧은 간격으로 |
| 8.3의 1 | 카메라를 찾는 중에 끌 때: `Shutdown()`이 찾기 작업에 정지를 걸고, `ICameraGateway::Find`가 3초 안에 돌아온다. 창은 그 전에 닫혀 있다 |
| 8.3의 1 | 폴더를 훑는 중에 끌 때(켜기, 폴더 고르기, 이미지 수 세기): `Shutdown()`이 그 작업에 정지를 걸고, `IImageFolder::ListFiles`가 1초 안에 돌아온다(로컬 디스크에서). 목록도 설정도 바뀌지 않는다 |
| 8.3의 2 | 「끄기」는 검사 작업의 `request_stop()`을 부르고, 작업이 끝났다는 값을 받은 뒤 프로그램을 끝낸다 |
| 8.3의 3 | `CReferenceViewModel::Cancel()`이 만들기 작업의 `request_stop()`을 부르고, 끝났다는 값을 받은 뒤 끝낸다 |

- 명세 6.3의 1: 목록을 누르면 `CSelectionViewModel`이 화면 스레드에서 고른 이미지를 바꾸고, 이미지는 이미지 읽기 스레드가 파일에서 읽는다. 작업 스레드를 기다리지 않는다. 그 스레드는 하나이고 나중에 요청한 것부터 읽는다. 그래서 `ImageView`는 읽는 중에 주소를 바꾸지 않고 끝난 뒤 그때 고른 이미지를 읽으며, 그동안 목록의 칸은 새 그림을 요청하지 않는다. 그러지 않으면 검사가 읽기보다 빠를 때 큰 그림이 끝내 바뀌지 않는다.
- 명세 5.1의 5, 5.2의 4, 5.3의 6의 시간(30초, 30초, 5초)은 유스케이스의 상수이고, 포트의 `timeout` 인자로 내려간다. 포트의 구현은 그 시간 안에 돌아와야 한다.
- 끝낼 때 `main.cpp`는 `app.exec()`가 돌아온 뒤 두 `CJobThread`의 `Shutdown()`을 먼저 부르고, 그다음에 뷰모델을 없앤다. 작업이 뷰모델을 가리키기 때문이다. 카메라 SDK가 있는 프로그램은 `CJobThread`가 넷이다. 넷에 `RequestStop()`으로 정지를 먼저 모두 건 뒤에 차례로 `Shutdown()`을 부른다(카메라 설계 「스레드」의 끄기). `Shutdown()`은 도는 작업과 기다리는 작업 모두에 정지를 걸고, 남은 작업을 차례로 돌린 뒤 스레드를 끝낸다. 기다리던 설정 저장이 사라지지 않는다(명세 8.1의 2).
- 검사 중이 아닐 때 끄면 창은 바로 닫힌다(명세 8.3의 1). 이때 돌고 있을 수 있는 작업 가운데 카메라 찾기는 30초까지 걸린다. 그래서 `CCameraSearch::Run`, `ICameraGateway::Find`, `gige::FindCameras`가 토큰을 받고, 정지가 걸리면 3초 안에 돌아온다. SDK의 함수를 부르는 동안에는 토큰을 볼 수 없고, 가장 오래 걸리는 것은 `CreateIStSystem`이다. 실제 카메라가 있는 이 컴퓨터에서 세 번 재니 1.72~1.73초였다(2026-12-26). 이 함수가 네트워크마다 카메라를 찾아 두어서, 돌아온 뒤에는 카메라가 이미 목록에 있었다. 30초의 제한도 SDK의 함수를 부르는 사이에만 볼 수 있다.
- 폴더를 훑는 일도 토큰을 받는다. 파일이 아주 많은 폴더를 고른 직후에 꺼도 바로 꺼져야 하기 때문이다(명세 8.3의 1). `IImageFolder::ListFiles`, `images::Find`, `images::MakeDatasetItems`, `CStartup::Run`, `CFolderSelection::Run`, `CReferenceCreation::CountImages`가 받는다.
- 정지로 멈춘 것을 "폴더가 없다"나 "이미지가 없다"로 다루지 않는다. 그렇게 다루면 끌 때 저장된 이미지 폴더가 지워진다. 그래서 `ListFiles`의 실패는 `FolderUnreadable`과 `ListStopped`로 나뉘고, 정지로 멈춘 유스케이스는 목록도 설정도 바꾸지 않고 돌아온다.
- 토큰을 보지 않는 일은 결과 저장, 설정 저장, 다 만든 검사 기준의 저장뿐이다. 값이 메모리에 있고 파일 하나를 쓰면 끝난다.
- 명세 5.5의 4: `CLiveCapture::Run`은 어떤 길로 돌아오든 켠 조명에 끄기를 부른 뒤에 돌아온다. 끄지 못했으면 그것을 알린다(명세 5.3의 10). 프로그램은 작업 스레드가 끝난 뒤에 꺼진다.

### 메모리 (명세 6.3의 5)

- 목록의 한 줄(`InspectionItem`)은 경로, 이름, 판정, 불량 위치의 테두리만 갖는다. 픽셀은 갖지 않는다. 유스케이스 쪽 목록과 화면 쪽 사본, 둘 다 그렇다.
- 찍은 `cv::Mat`은 저장과 검사가 끝나면 버린다.
- 화면은 이미지를 언제나 파일에서 읽는다. 방금 찍은 이미지도 저장된 파일에서 읽는다(저장한 뒤에 목록에 넣으므로 파일이 있다). `CImageProvider`는 QML이 달라는 크기로 줄여서 준다.
- QML의 `Image`는 `asynchronous: true`, `cache: false`, `sourceSize`를 보이는 크기로 둔다. 목록의 작은 그림도 같은 방법이고, `ListView`가 보이는 칸만 만든다.

## 공개 인터페이스

### 공통 규칙

- 인터페이스(`I…`)는 순수 가상 함수와 가상 소멸자만 갖고, 복사와 이동을 지우고, 기본 생성자는 `protected`다(`cpp-code-style.md`). 아래에는 함수만 적는다.
- 예상한 실패는 `std::optional`이나 `std::expected`로 돌려준다. `std::expected<…, std::string>`의 문자열은 로그에 남길 원인이다.
- 함수의 인자는 5개까지다. 생성자도 같다.
- 결과로 돌려주는 것은 예상한 실패뿐이다. 예상하지 못한 예외는 잡지 않고 내보낸다(「스레드」의 예상하지 못한 오류).
- `std::jthread`, `std::stop_token`, `std::condition_variable_any`의 정지 토큰 대기, `std::expected`를 쓴다. 이 컴퓨터의 컴파일러에서 이것들과 `std::expected<cv::Mat, …>`이 동작하는 것을 작은 프로그램으로 확인했다. 시간대 라이브러리(`std::chrono::current_zone`)는 libc++에서 실험 기능이라 쓰지 않는다. 그래서 현지 시각은 `LocalTime`으로 주고받는다.

### inspection/

`usecase/`, `storage/`, `screen/`이 쓴다.

```cpp
// inspection/LocalTime.h
struct LocalTime
{
    int iYear = 0;
    int iMonth = 0;            // 1~12
    int iDay = 0;              // 1~31
    int iHour = 0;             // 0~23
    int iMinute = 0;           // 0~59
    int iSecond = 0;           // 0~59
    int iUtcOffsetMinutes = 0; // 현지 시각 - UTC, 분
    int iMillisecond = 0;      // 0~999. 시각 이름과 초까지 적는 파일은 이 값을 쓰지 않는다. 카메라 작업 공간의 묶음 기록이 쓴다
    bool operator==(const LocalTime&) const = default;
};
```

```cpp
// inspection/Sensitivity.h — 명세 2.3
class CSensitivity final
{
public:
    static constexpr int LOWEST = 1;
    static constexpr int HIGHEST = 10;
    static constexpr int INITIAL = 5;

    CSensitivity() noexcept;                                                          // INITIAL
    [[nodiscard]] static std::optional<CSensitivity> FromLevel(int iLevel) noexcept;  // 범위 밖이면 없음
    [[nodiscard]] int GetLevel() const noexcept;
    bool operator==(const CSensitivity&) const = default;
};
```

```cpp
// inspection/InspectionResult.h — 명세 2.1, 2.2
enum class Verdict { Ok, Ng, NotJudged, Unreadable };
enum class NotJudgedReason { NoReference, SizeDiffers, PartNotFound };

struct DefectRegion
{
    std::vector<cv::Point2f> outline; // 테두리. 원본 이미지의 픽셀 좌표
    int iArea = 0;                    // 넓이. 원본 이미지의 픽셀 수
    bool operator==(const DefectRegion&) const = default;
};

class CInspectionResult final
{
public:
    [[nodiscard]] static CInspectionResult Ok(cv::Size imageSize);
    // 넓은 것부터 놓는다. regions가 비어 있으면 std::invalid_argument
    [[nodiscard]] static CInspectionResult Ng(cv::Size imageSize, std::vector<DefectRegion> regions);
    [[nodiscard]] static CInspectionResult NotJudged(NotJudgedReason reason, cv::Size imageSize);
    [[nodiscard]] static CInspectionResult Unreadable();

    [[nodiscard]] Verdict GetVerdict() const noexcept;
    [[nodiscard]] std::optional<NotJudgedReason> GetReason() const noexcept;     // NotJudged일 때만 있다
    [[nodiscard]] const std::vector<DefectRegion>& GetRegions() const noexcept;  // Ng일 때만 차 있다. 번호는 자리 + 1
    [[nodiscard]] cv::Size GetImageSize() const noexcept;                        // 읽지 못했으면 0×0
    bool operator==(const CInspectionResult&) const = default;
};
```

```cpp
// inspection/Reference.h — 데이터 모델 3절
constexpr int MAP_SIZE = 350;

struct ReferenceData // 파일에 저장하는 값. 이름과 뜻은 데이터 모델 3절의 표와 같다
{
    std::string sName;
    LocalTime createdAt;
    int iImageCount = 0;
    int iImageWidth = 0;
    int iImageHeight = 0;
    int iLevel = 0;
    double scale = 0.0;
    int iSymmetry = 0;
    cv::Mat solid;                    // MAP_SIZE×MAP_SIZE, CV_8UC1
    cv::Mat open;                     // CV_8UC1
    cv::Mat mean;                     // CV_32FC3
    cv::Mat spread;                   // CV_32FC3
    std::array<double, 3> limits{};
    std::vector<cv::Mat> otherShapes; // 각각 CV_32FC1
};

class CReference final
{
public:
    static constexpr int MINIMUM_IMAGE_COUNT = 20; // 데이터 모델 3절의 image_count, 명세 3.1의 4

    // 데이터 모델 3절의 범위와 행렬의 크기·형식을 확인하고, 저장하지 않는 값을 계산해 둔다.
    // 오류: 범위를 벗어난 값의 이름
    [[nodiscard]] static std::expected<CReference, std::string> Create(ReferenceData data);
    [[nodiscard]] const ReferenceData& GetData() const noexcept;
    // 계산해 둔 값을 꺼내는 함수는 inspection/ 안에서만 쓰므로 여기서 정하지 않는다
};
```

```cpp
// inspection/Judge.h — 검사 방법 2~5절
namespace inspection
{
// 명세 2.1의 2의 순서로 판정한다: image가 없으면 읽지 못함, pReference가 nullptr이면 검사 기준 없음,
// 그다음 크기가 다름, 부품을 찾지 못함, OK 또는 NG. 여러 스레드에서 함께 불러도 된다
[[nodiscard]] CInspectionResult Judge(const std::optional<cv::Mat>& image, const CReference* pReference, CSensitivity sensitivity);
}
```

```cpp
// inspection/ReferenceBuilder.h — 검사 방법 6절. 파일은 부르는 쪽이 읽어서 넣어 준다
enum class ReferenceBuildError { TooFewImages, Cancelled };

struct ReferenceBuildFailure
{
    ReferenceBuildError error = ReferenceBuildError::Cancelled;
    size_t usableCount = 0; // TooFewImages일 때, 쓸 수 있는 이미지 수
};

class CReferenceBuilder final
{
public:
    static constexpr size_t MINIMUM_IMAGES = CReference::MINIMUM_IMAGE_COUNT; // 명세 3.1의 4

    // 6절의 1, 첫 번째 읽기. 읽은 이미지마다 한 번 부른다. index는 이미지를 가리키는 번호
    // false: 크기가 앞서 받은 이미지와 달라서 받지 않았다 (명세 3.1의 5)
    [[nodiscard]] bool Survey(size_t index, const cv::Mat& image);
    // 6절의 2와, 3 가운데 scale을 정하는 데까지. 두 읽기 사이에 한 번 부른다. Survey를 모두 마친 뒤다.
    // 돌려주는 값: 부품을 찾아 남은 이미지의 index, 작은 것부터. 두 번째 읽기에서는 이것만 읽는다. 비어 있을 수 있다.
    // 정지가 걸리면 1초 안에 Cancelled로 돌아온다. 다른 실패는 없다
    [[nodiscard]] std::expected<std::vector<size_t>, ReferenceBuildFailure> FindParts(std::stop_token stopToken);
    // 6절의 3의 나머지, 두 번째 읽기. FindParts가 돌려준 index마다 한 번 부른다. 부르지 않은 index는 뺀다
    void Add(size_t index, const cv::Mat& image);
    // 6절의 4~9. 정지가 걸리면 1초 안에 Cancelled로 돌아온다.
    // 6절의 6까지 하고 남은 이미지가 MINIMUM_IMAGES보다 적으면 TooFewImages이고, usableCount는 그 남은 수다
    [[nodiscard]] std::expected<CReference, ReferenceBuildFailure> Finish(const std::string& sName, const LocalTime& createdAt, std::stop_token stopToken);
};
```

- 부르는 순서는 `Survey`(이미지마다), `FindParts`(한 번), `Add`(남은 이미지마다), `Finish`(한 번)다.
- 20장보다 적은지는 `Finish` 한 곳에서 정한다. `FindParts`에서 미리 끝내지 않는다. 남은 이미지가 20장보다 적으면 두 번째 읽기가 읽는 것도 그만큼뿐이라 미리 끝내도 아끼는 것이 거의 없다. 그리고 6절의 6에서 더 빠질 수 있어서, `FindParts`의 때에는 쓸 수 있는 수를 아직 모른다.
- `FindParts`는 코어 하나로 한 장에 약 9ms, 300장이면 약 3초가 걸린다(검사 방법 6절). 그래서 토큰을 받는다.

### usecase/ — 주고받는 값

```cpp
// usecase/Mode.h
enum class Mode { Dataset, Live };
[[nodiscard]] std::string_view GetModeName(Mode mode) noexcept; // "dataset", "live". 설정 파일(데이터 모델 2절)과 로그가 함께 쓴다

// usecase/Workspace.h — 카메라 명세 2절
enum class Workspace { Inspect, Camera };
[[nodiscard]] std::string_view GetWorkspaceName(Workspace workspace) noexcept; // "inspect", "camera". 설정 파일(데이터 모델 2절)이 쓴다

// usecase/InspectionItem.h — 목록의 한 줄. 번호는 자리 + 1
enum class Truth { Good, Defect };          // 명세 2.4의 1
enum class Mismatch { Missed, FalseAlarm }; // 놓침, 잘못 봄

struct InspectionItem
{
    std::filesystem::path file;              // 이미지 파일의 전체 경로
    std::string sName;                       // 데이터셋: 고른 폴더에서 시작하는 경로. 실시간 캡처: 파일 이름
    std::optional<Truth> truth;              // 모르면 없음
    std::optional<LocalTime> capturedAt;     // 촬영을 요청한 때 (명세 5.3의 11). 데이터셋의 이미지는 없음
    std::optional<CInspectionResult> result; // 검사하지 않았으면 없음
};
[[nodiscard]] std::optional<Mismatch> GetMismatch(const InspectionItem& item) noexcept; // 명세 2.4의 7
[[nodiscard]] bool IsUnreadable(const InspectionItem& item) noexcept;                   // 검사했지만 읽지 못했다

// usecase/Summary.h — 명세 2.4의 3~6, 8
struct Rate
{
    size_t count = 0;
    size_t total = 0;
};
struct Summary
{
    size_t imageCount = 0;
    size_t inspectedCount = 0;      // 읽지 못함도 센다
    size_t okCount = 0;
    size_t ngCount = 0;
    size_t notJudgedCount = 0;
    size_t withoutReferenceCount = 0; // 검사 기준 없이 검사한 것. notJudgedCount에도 든다
    size_t unreadableCount = 0;
    std::optional<Rate> caught;     // 불량을 잡은 비율. 보여주지 않을 때는 없음
    std::optional<Rate> falseAlarm; // 정상을 불량으로 잘못 본 비율. 보여주지 않을 때는 없음
};
// 한 줄이 바뀔 때마다 목록 전체를 다시 세지 않게 한다. CInspectionSession이 쓴다
class CSummaryCounter final
{
public:
    void Add(const InspectionItem& item);
    void Remove(const InspectionItem& item);
    [[nodiscard]] Summary GetSummary() const;
};

// usecase/VerdictBasis.h — 목록의 판정을 만든 검사 기준과 민감도 (명세 4.2의 5)
struct VerdictBasis
{
    std::shared_ptr<const CReference> pReference; // nullptr이면 검사 기준 없이 판정했다
    CSensitivity sensitivity;
    bool operator==(const VerdictBasis&) const = default; // 검사 기준은 같은 객체인지로 비교한다
};

// usecase/CameraDescriptor.h
struct CameraDescriptor
{
    std::string sSerialNumber;
    std::string sModelName;
    std::string sTableName; // 카메라 표의 이름. 표에 없으면 빈 문자열
    bool operator==(const CameraDescriptor&) const = default;
};
[[nodiscard]] std::string GetCameraName(const CameraDescriptor& camera); // 명세 5.1의 3

// usecase/CameraError.h
enum class CameraErrorKind { TimedOut, Stopped, Failed };
struct CameraError
{
    CameraErrorKind kind = CameraErrorKind::Failed;
    std::string sCause; // 로그에 남길 원인
};

// usecase/Settings.h — 데이터 모델 2절
struct Settings
{
    Mode mode = Mode::Dataset;
    std::optional<std::filesystem::path> datasetFolder;
    std::optional<std::string> cameraSerial;
    CSensitivity sensitivity;
    Workspace workspace = Workspace::Inspect; // 마지막에 쓴 작업 공간 (명세 8.1의 1)
};

// usecase/ReferenceInfo.h — 화면에 보여주는 검사 기준 정보 (명세 3.2의 2)
struct ReferenceInfo
{
    std::string sName;
    int iImageCount = 0;
    LocalTime createdAt;
};

// usecase/StorageFailure.h
struct StorageFailure
{
    std::filesystem::path folder; // 쓰지 못한 폴더. 알림에 넣는다
    std::string sCause;           // 로그에 남길 원인
};
```

```cpp
// usecase/Notice.h — 명세 6.2의 3의 표. 한 형식이 표의 한 줄이고, 순서도 표와 같다
struct CameraNotFound {};
struct CameraNotConnected { std::string sCameraName; };
struct ImageNotArrived { size_t capturedCount = 0; };
struct LightNotResponding {};
struct ImageNotSaved { std::filesystem::path folder; };
struct DiskSpaceLow { uint64_t availableBytes = 0; };
struct ResultNotSaved { std::filesystem::path folder; };
struct ImagesUnreadable { size_t unreadableCount = 0; size_t inspectedCount = 0; };
struct FolderHasNoImages {};
struct LastFolderMissing { std::filesystem::path folder; };
struct ReferenceUnreadable { Mode mode = Mode::Dataset; };
struct SettingsUnreadable {};
struct UnexpectedError { std::filesystem::path logFile; };

using Notice = std::variant<CameraNotFound, CameraNotConnected, ImageNotArrived, LightNotResponding,
                            ImageNotSaved, DiskSpaceLow, ResultNotSaved, ImagesUnreadable,
                            FolderHasNoImages, LastFolderMissing, ReferenceUnreadable, SettingsUnreadable,
                            UnexpectedError>;

// 명세 6.2의 3의 종류가 오류인가. 아니면 알림이다. LogNotice와 screen/CNoticeViewModel이 쓴다
[[nodiscard]] bool IsErrorNotice(const Notice& notice) noexcept;

// 알린 문제를 한 번 남긴다 (데이터 모델 4.3): `<이름> <알림에 든 값> cause=<원인>`. 줄은 LogEvent로 만든다.
// 이름은 형식의 이름을 소문자와 밑줄로 바꾼 것이다. 예: CameraNotConnected → camera_not_connected.
// 수준은 종류가 오류면 Error, 알림이면 Warn이다
void LogNotice(ILogger& logger, const Notice& notice, std::string_view cause);
```

어느 상황에 어느 알림을 낼지는 유스케이스가 정하고, 문구와 단추는 `screen/CNoticeViewModel`이 정한다. 알림을 만든 곳이 `LogNotice`도 부른다. `UnexpectedError`만은 유스케이스가 만들지 않는다. 예외를 잡은 `CJobThread`가 `unexpected_error`를 남기고, 그것이 부른 `onFailure`에서 뷰모델이 알림을 만든다.

```cpp
// usecase/NameOrder.h — 명세 1.2의 이름 순서
namespace names
{
[[nodiscard]] bool Less(std::string_view left, std::string_view right) noexcept;
}

// usecase/ImageList.h — 명세 4.1의 1~2, 2.4의 1~2. ListFailure는 IImageFolder.h에 있다
namespace images
{
// folder 아래의 이미지 파일. folder에서 시작하는 경로, 이름 순서.
// 폴더를 읽지 못하면 FolderUnreadable, 정지가 걸리면 ListStopped. 돌아오는 시간은 IImageFolder와 같다.
// 건너뛴 아래 폴더는 그대로 전한다
[[nodiscard]] std::expected<FolderFiles, ListFailure> Find(const IImageFolder& lister, const std::filesystem::path& folder, std::stop_token stopToken);
// Find의 결과로 목록을 만든다. file, sName, truth를 채운다. 실패는 Find와 같다
struct DatasetItems { std::vector<InspectionItem> items; std::vector<SkippedFolder> skippedFolders; };
[[nodiscard]] std::expected<DatasetItems, ListFailure> MakeDatasetItems(const IImageFolder& lister, const std::filesystem::path& folder, std::stop_token stopToken);
// 건너뛴 폴더가 있으면 `folders_skipped`를 Warn으로 한 번 남긴다. CStartup, CFolderSelection, CReferenceCreation::Run이 부른다
void LogSkippedFolders(ILogger& logger, std::span<const SkippedFolder> skippedFolders);
}

// usecase/AllowedActions.h — 명세 6.1의 표
struct ScreenState
{
    Mode mode = Mode::Dataset;
    bool bCameraSdk = false;      // 카메라 SDK가 있다
    bool bInspecting = false;     // 검사 중 (명세 1.2)
    bool bSearching = false;      // 카메라를 찾는 중
    bool bCameraSelected = false;
    bool bReference = false;      // 지금 모드의 검사 기준이 있다
    size_t imageCount = 0;        // 지금 모드의 목록
    size_t inspectedCount = 0;
};
struct AllowedActions
{
    bool bChangeMode = false;
    bool bEnterLive = false;      // 「실시간 캡처」. SDK가 있어야 한다
    bool bSelectFolder = false;
    bool bSelectCamera = false;   // 카메라, 다시 찾기
    bool bStart = false;
    bool bStop = false;
    bool bChangeSettings = false; // 민감도, 검사 기준 만들기
    bool bReinspect = false;
    bool bSaveResults = false;
};
[[nodiscard]] AllowedActions GetAllowedActions(const ScreenState& state) noexcept;
```

`GetAllowedActions`는 `screen/CInspectorViewModel`이 쓴다. Qt 없이 테스트하려고 `usecase/`에 둔다.

### usecase/ — 포트

```cpp
// usecase/IImageReader.h
class IImageReader
{
    // 8비트 1채널 또는 8비트 3채널(BGR). 이미지로 읽지 못하면 없음. 여러 스레드에서 함께 불러도 된다
    [[nodiscard]] virtual std::optional<cv::Mat> Read(const std::filesystem::path& file) const = 0;
};

// usecase/IImageFolder.h
struct ListStopped {};                           // 정지가 걸려 그만뒀다
struct FolderUnreadable { std::string sCause; }; // 폴더가 없거나 읽지 못했다. 운영체제가 준 까닭
using ListFailure = std::variant<ListStopped, FolderUnreadable>;
struct SkippedFolder { std::filesystem::path folder; std::string sCause; }; // 읽지 못해 건너뛴 아래 폴더. 전체 경로
struct FolderFiles
{
    std::vector<std::filesystem::path> files; // folder에서 시작하는 경로. 순서는 정하지 않는다
    std::vector<SkippedFolder> skippedFolders;
};
class IImageFolder
{
    // folder와 그 아래 모든 폴더의 파일.
    // 이름이 점으로 시작하는 파일과 폴더는 건너뛴다. 폴더가 없거나 읽지 못하면 FolderUnreadable.
    // 파일과 폴더 하나마다 stopToken을 확인하고, 정지가 걸렸으면 ListStopped로 돌아온다 (명세 8.3의 1).
    // 로컬 디스크에서는 1초 안이다. 느린 네트워크 폴더에서는 하나를 읽는 시간만큼 더 걸릴 수 있다
    [[nodiscard]] virtual std::expected<FolderFiles, ListFailure> ListFiles(const std::filesystem::path& folder, std::stop_token stopToken) const = 0;
};

// usecase/ICaptureStore.h — 명세 5.4
class ICaptureStore
{
    // 이미지를 저장할 디스크에서 지금 바로 쓸 수 있는 바이트 수. 저장 위치가 아직 없으면 있는 것 가운데 가장 가까운 위 폴더의
    // 디스크를 본다. 알 수 없으면 0
    [[nodiscard]] virtual uint64_t GetAvailableBytes() const = 0;
    // <저장 위치>/<시각 이름>[-2, -3, …]/<카메라 이름>을 만들어 그 경로를 돌려준다 (5.4의 2~4)
    [[nodiscard]] virtual std::expected<std::filesystem::path, StorageFailure> CreateFolder(const LocalTime& startedAt, const std::string& sCameraName) = 0;
    // 카메라 작업 공간의 묶음이 쓴다 (카메라 명세 6.2의 2~3, 7).
    // <저장 위치>/<시각 이름>[-2, -3, …]을 만들고 그 아래에 카메라 이름마다 폴더를 만든다. 돌려주는 값: 시각 폴더.
    // 카메라의 이미지는 Save(시각 폴더 / 카메라 이름, 시리얼 번호, 묶음 번호, 이미지)로 저장한다
    [[nodiscard]] virtual std::expected<std::filesystem::path, StorageFailure> CreateSetFolder(const LocalTime& startedAt, std::span<const std::string> cameraNames) = 0;
    // folder/<시리얼 번호>-<번호>.bmp로 저장하고 그 경로를 돌려준다. 실패하면 파일을 남기지 않는다 (5.4의 5)
    [[nodiscard]] virtual std::expected<std::filesystem::path, StorageFailure> Save(const std::filesystem::path& folder, const std::string& sSerialNumber, size_t number, const cv::Mat& image) = 0;
};

// usecase/IReferenceRepository.h — 데이터 모델 1절, 3절
class IReferenceRepository
{
    // 파일이 없으면 빈 optional. 읽지 못하면 원인 (데이터 모델 1.2)
    [[nodiscard]] virtual std::expected<std::optional<CReference>, std::string> Load(Mode mode) const = 0;
    // 실패하면 전의 파일이 그대로 남는다 (데이터 모델 1.1)
    [[nodiscard]] virtual std::expected<void, std::string> Save(Mode mode, const CReference& reference) = 0;
};

// usecase/ISettingsRepository.h — 데이터 모델 1절, 2절
class ISettingsRepository
{
    [[nodiscard]] virtual std::expected<std::optional<Settings>, std::string> Load() const = 0;
    [[nodiscard]] virtual std::expected<void, std::string> Save(const Settings& settings) = 0;
};

// usecase/IResultWriter.h — 명세 7절
struct ResultRow // 필드 하나가 CSV의 열 하나 (7의 3)
{
    size_t number = 0;
    std::filesystem::path image;
    Verdict verdict = Verdict::Unreadable;
    std::optional<NotJudgedReason> reason;
    size_t defectCount = 0;
    std::optional<Truth> truth;
    int iSensitivity = 0;
    std::string sReferenceName; // 없으면 빈 문자열
};
class IResultWriter
{
    // <결과 위치>/<시각 이름>[-2, -3, …].csv를 쓰고 그 경로를 돌려준다 (7의 2~4). 실패하면 파일을 남기지 않는다 (7의 6)
    [[nodiscard]] virtual std::expected<std::filesystem::path, StorageFailure> Write(const LocalTime& savedAt, std::span<const ResultRow> rows) = 0;
};

// usecase/ICameraGateway.h — 명세 5.1, 5.2
class ICameraGateway
{
    // 어떤 카메라에도 연결하지 않고, 설정도 IP 주소도 바꾸지 않는다. 한 대도 없으면 빈 목록.
    // timeout 안에 돌아온다. 그 안에 끝내지 못하면 TimedOut.
    // stopToken에 정지가 걸리면 3초 안에 Stopped로 돌아온다 (명세 8.3의 1).
    // 찾은 결과는 카메라 작업 공간의 목록에도 함께 들어간다 (5.1의 1). 카메라 작업 공간에서 연결됨인 카메라의 영상을 끊지 않는다
    [[nodiscard]] virtual std::expected<std::vector<CameraDescriptor>, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) = 0;
    // camera에만 연결하고 소프트웨어 트리거로 바꾼다 (5.2의 1~3). timeout 안에 연결하지 못하면 TimedOut.
    // 연결 시도 사이에 stopToken을 확인하고, 정지가 걸렸으면 Stopped.
    // 그 카메라가 카메라 작업 공간에서 연결됨이면 새로 연결하지 않고 넘겨받는다. 연결하는 중이거나 묶음을 찍는 중이면
    // 그 일이 끝날 때까지 timeout 안에서 기다린다. 어느 쪽이든 그 뒤로는 요청할 때만 찍는다 (5.2의 1).
    // 카메라 작업 공간에서 연결 끊김이면 기다리지 않고 Failed다 (5.2의 4)
    [[nodiscard]] virtual std::expected<std::unique_ptr<IConnectedCamera>, CameraError> Connect(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) = 0;
};

// usecase/IConnectedCamera.h — 연결된 카메라 한 대. 없애면 연결을 끊는다. 넘겨받은 카메라는 끊지 않고 돌려준다 (5.2의 6)
class IConnectedCamera
{
    // 촬영을 요청한다. 그 전에 와 있던 이미지는 버린다
    [[nodiscard]] virtual std::expected<void, CameraError> RequestImage() = 0;
    // 요청한 이미지를 기다린다. timeout 안에 오지 않으면 TimedOut
    [[nodiscard]] virtual std::expected<cv::Mat, CameraError> WaitForImage(std::chrono::milliseconds timeout) = 0;
};

// usecase/ILight.h — 명세 5.3의 2, 7
class ILight
{
    [[nodiscard]] virtual std::expected<void, std::string> TurnOn() = 0;
    [[nodiscard]] virtual std::expected<void, std::string> TurnOff() = 0;
};

// usecase/IClock.h
class IClock
{
    [[nodiscard]] virtual LocalTime Now() const = 0;
};

// usecase/ILogger.h — logging-principles.md의 수준
enum class LogLevel { Error, Warn, Info, Debug, Trace };
class ILogger
{
    // 한 줄을 남긴다. 시각은 부른 때의 것이다. 어느 스레드에서 불러도 되고, 파일에 쓰는 것을 기다리지 않는다.
    // message는 `사건 키=값 키=값` 꼴이다. 직접 조립하지 않고 LogEvent로 남긴다.
    // 로그 파일에는 Error, Warn, Info만 남는다 (데이터 모델 4.2)
    virtual void Log(LogLevel level, std::string_view message) noexcept = 0;
};

// usecase/LogEvent.h — 데이터 모델 4.2의 한 줄. usecase/의 클래스, screen/CJobThread, app/main.cpp가 쓴다
struct LogField
{
    std::string_view key; // 소문자와 밑줄. 예: number, cause
    std::string sValue;   // 적을 값 그대로. 감싸고 바꿔 적는 일은 LogEvent가 한다
};
// `event key=value key=value`를 만들어 logger에 남긴다. fields의 순서대로 적는다.
// 값에 공백, 큰따옴표, `=`, 줄바꿈이 있거나 값이 비어 있으면 큰따옴표로 감싸고,
// 감싼 값 안의 `\`, `"`, 줄바꿈은 `\\`, `\"`, `\n`으로 적는다. 그래서 기록 하나가 언제나 한 줄이다
void LogEvent(ILogger& logger, LogLevel level, std::string_view event, const std::vector<LogField>& fields = {});

// usecase/ISessionObserver.h — 목록이 바뀐 것을 받는다. 작업 스레드에서 불린다
class ISessionObserver
{
    virtual void OnListReplaced(const std::vector<InspectionItem>& items, const Summary& summary) = 0;
    virtual void OnItemAppended(const InspectionItem& item, const Summary& summary) = 0;
    virtual void OnItemJudged(size_t index, const CInspectionResult& result, const Summary& summary) = 0;
};

// usecase/ICaptureObserver.h — 촬영하는 동안의 일을 받는다. 작업 스레드에서 불린다
class ICaptureObserver
{
    virtual void OnCaptureStarted(const std::filesystem::path& folder) = 0; // 연결했고, 저장할 폴더를 만들었다
    virtual void OnLightChanged(bool bOn) = 0;
};
```

### usecase/ — 상태

작업 스레드에서만 쓴다. `app/main.cpp`가 하나씩(세션은 모드마다 하나씩) 만든다.

```cpp
// usecase/SettingsKeeper.h — 명세 8.1
class CSettingsKeeper final
{
public:
    CSettingsKeeper(ISettingsRepository& repository, ILogger& logger);
    // false: 파일을 읽지 못해 처음 켠 상태로 뒀다 (명세 8.2의 5). 파일이 없는 것은 true다.
    // false일 때 SettingsUnreadable을 LogNotice로 남긴다. 원인을 아는 곳이 여기다
    [[nodiscard]] bool Load();
    [[nodiscard]] const Settings& Get() const noexcept;
    // 값이 바뀌었으면 저장한다. 저장하지 못하면 알리지 않고 `settings_not_saved`를 Warn으로 남기며,
    // 바뀐 값으로 계속한다 (명세 8.1의 5)
    void SetMode(Mode mode);
    void SetDatasetFolder(std::optional<std::filesystem::path> folder);
    // 사람이 카메라를 골랐을 때와 「시작」을 눌렀을 때만 부른다. 프로그램이 골라 둔 카메라로는 부르지 않는다 (명세 8.1의 4)
    void SetCameraSerial(const std::string& sSerialNumber);
    void SetSensitivity(CSensitivity sensitivity);
    // 작업 스레드에 넣는 작업이므로, 검사가 도는 중에 바꾼 작업 공간은 그 검사가 끝난 뒤에 저장된다 (명세 8.1의 2, 카메라 명세 9.1의 3)
    void SetWorkspace(Workspace workspace);
};

// usecase/ReferenceShelf.h — 명세 3.2
class CReferenceShelf final
{
public:
    CReferenceShelf(IReferenceRepository& repository, ILogger& logger);
    // mode의 검사 기준을 불러온다. false: 파일을 읽지 못해 없는 상태로 뒀다 (명세 8.2의 4). 파일이 없는 것은 true다.
    // false일 때 ReferenceUnreadable을 LogNotice로 남긴다. 원인을 아는 곳이 여기다.
    [[nodiscard]] bool Load(Mode mode);
    [[nodiscard]] std::shared_ptr<const CReference> Get(Mode mode) const noexcept; // 없으면 nullptr
    [[nodiscard]] std::optional<ReferenceInfo> GetInfo(Mode mode) const;
    // 저장한 뒤에 바꾼다. 저장하지 못하면 전의 것이 남는다 (명세 3.1의 8)
    [[nodiscard]] std::expected<void, std::string> Replace(Mode mode, CReference reference);
};

// usecase/CurrentBasis.h — 한 모드의 지금 검사 기준과 민감도
class CCurrentBasis final
{
public:
    CCurrentBasis(Mode mode, const CReferenceShelf& references, const CSettingsKeeper& settings);
    [[nodiscard]] VerdictBasis Get() const;
};

// usecase/InspectionSession.h — 한 모드의 목록. 바뀔 때마다 observer에 알린다
class CInspectionSession final
{
public:
    explicit CInspectionSession(ISessionObserver& observer);
    // 새 목록으로 바꾸고 판정 근거를 지운다
    void Replace(std::vector<InspectionItem> items);
    // 명세 4.2의 4~5: 판정 근거가 basis와 다르거나 모두 검사했으면 판정을 지운다. basis를 판정 근거로 둔다.
    // 돌려주는 값: 검사하지 않은 첫 이미지의 자리. 없으면 이미지 수
    [[nodiscard]] size_t BeginRun(const VerdictBasis& basis);
    void SetResult(size_t index, CInspectionResult result);
    void Append(InspectionItem item);
    // 명세 4.3의 2: 검사한 이미지의 판정을 목록 순서대로 results로 한꺼번에 바꾸고, basis를 판정 근거로 둔다.
    // results의 수는 검사한 이미지의 수와 같아야 한다
    void ReplaceResults(std::vector<CInspectionResult> results, const VerdictBasis& basis);
    [[nodiscard]] const std::vector<InspectionItem>& GetItems() const noexcept;
    [[nodiscard]] const std::optional<VerdictBasis>& GetBasis() const noexcept;
    [[nodiscard]] Summary GetSummary() const;
};
```

### usecase/ — 유스케이스

`screen/`의 뷰모델이 `CJobThread`의 작업 안에서 부른다. `CCameraSearch`만 카메라 찾기 스레드에서, 나머지는 작업 스레드에서 돈다.

```cpp
using ProgressCallback = std::function<void(size_t done, size_t total)>; // usecase/Progress.h

// usecase/Startup.h — 명세 8.2
struct StartupOutcome
{
    Settings settings;                             // 켠 뒤의 값. 8.2의 3, 5, 6을 적용했다
    std::optional<ReferenceInfo> datasetReference;
    std::optional<ReferenceInfo> liveReference;
    // 확인한 순서 (8.2의 7): SettingsUnreadable, LastFolderMissing, 지금 모드의 ReferenceUnreadable.
    // 화면은 이 순서로 보여주므로 마지막 것이 남는다
    std::vector<Notice> notices;
    // 다른 모드의 검사 기준을 읽지 못했다. CInspectorViewModel이 그 모드로 처음 바꿨을 때 알린다 (8.2의 4)
    bool bOtherReferenceUnreadable = false;
    // 켤 작업 공간 (8.2의 2, 카메라 명세 9.2). 저장된 값이 Camera여도 SDK가 없는 프로그램이면 Inspect이고,
    // 이때 저장된 값은 바꾸지 않는다
    Workspace workspace = Workspace::Inspect;
};
struct StartupPorts
{
    const IImageFolder& lister;
    ILogger& logger;
};
class CStartup final
{
public:
    // bCameraSdk: 카메라 SDK가 있는 프로그램이다
    CStartup(CSettingsKeeper& settings, CReferenceShelf& references, CInspectionSession& datasetSession, const StartupPorts& ports, bool bCameraSdk);
    // 설정, 이미지 폴더, 지금 모드의 검사 기준의 순서로 확인하고 (8.2의 7), 다른 모드의 검사 기준도 불러온다.
    // "지금 모드"는 8.2의 6을 적용한 뒤의 모드다.
    // 정지로 멈췄으면 없음. 이때 저장된 설정을 바꾸지 않는다
    [[nodiscard]] std::optional<StartupOutcome> Run(std::stop_token stopToken);
};

// usecase/FolderSelection.h — 명세 4.1
struct FolderSelectionOutcome
{
    std::optional<size_t> imageCount; // 목록을 새 폴더의 것으로 바꿨을 때, 찾은 이미지 수
    std::optional<Notice> notice;     // FolderHasNoImages (4.1의 4)
};
class CFolderSelection final
{
public:
    CFolderSelection(const IImageFolder& lister, CInspectionSession& datasetSession, CSettingsKeeper& settings, ILogger& logger);
    // 이미지가 없거나 정지로 멈췄으면 전의 폴더와 목록과 설정이 그대로 남는다.
    // 정지로 멈췄으면 imageCount도 notice도 없다
    [[nodiscard]] FolderSelectionOutcome Run(const std::filesystem::path& folder, std::stop_token stopToken);
};

// usecase/InspectionLog.h — CDatasetInspection, CReinspection, CLiveCapture가 쓴다.
// 만들 때 `<이름>_started`를, 사라질 때 `<이름>_finished count=<CountImage를 부른 수>`를 남긴다.
// 그래서 정지하거나 예외가 빠져나가도 끝이 남는다. 소멸자는 예외를 내보내지 않는다
class CInspectionLog final
{
public:
    // sName: inspection, reinspection, capture. about: 시작에 먼저 적을 값(image_count나 camera). 그 뒤에 민감도와 검사 기준의 이름을 적는다
    CInspectionLog(ILogger& logger, std::string sName, const LogField& about, const VerdictBasis& basis);
    void CountImage() noexcept; // 이미지 한 장에 판정을 줬다
};

// usecase/DatasetInspection.h — 명세 4.2
struct InspectionOutcome
{
    bool bCompleted = false;      // false: 정지로 멈췄다
    std::optional<Notice> notice; // ImagesUnreadable (4.2의 6)
};
class CDatasetInspection final
{
public:
    CDatasetInspection(CInspectionSession& session, const CCurrentBasis& basis, const IImageReader& reader, ILogger& logger);
    [[nodiscard]] InspectionOutcome Run(std::stop_token stopToken);
};

// usecase/Reinspection.h — 명세 4.3. 모드마다 하나씩 만든다
class CReinspection final
{
public:
    CReinspection(CInspectionSession& session, const CCurrentBasis& basis, const IImageReader& reader, ILogger& logger);
    // true: 모두 다시 판정해서 바꿨다. false: 정지로 멈췄고 전의 판정이 남았다
    [[nodiscard]] bool Run(const ProgressCallback& onProgress, std::stop_token stopToken);
};

// usecase/LiveCapture.h — 명세 5.2~5.5
struct LiveCapturePorts
{
    ICameraGateway& camera;
    ILight& light;
    ICaptureStore& store;
    const IClock& clock;
    ILogger& logger;
};
struct CaptureOutcome
{
    size_t capturedCount = 0;     // 목록에 넣은 이미지 수
    std::optional<Notice> notice; // 문제가 생겨 멈췄을 때
};
class CLiveCapture final
{
public:
    static constexpr std::chrono::seconds CONNECT_TIMEOUT{30};         // 5.2의 4
    static constexpr std::chrono::seconds IMAGE_TIMEOUT{5};            // 5.3의 6
    static constexpr uint64_t MINIMUM_FREE_BYTES = 100'000'000'000ULL; // 5.4의 6

    CLiveCapture(CInspectionSession& liveSession, const CCurrentBasis& basis, const LiveCapturePorts& ports);
    // 어떤 길로 돌아오든, 예외가 빠져나갈 때도, 켠 조명에는 TurnOff를 부르고 카메라와의 연결을 끊는다 (5.2의 6, 5.5의 4).
    // TurnOff가 실패했으면 이미 받은 이미지를 저장하고 검사한 뒤에 멈추고 LightNotResponding을 알린다 (5.3의 10).
    // 이때는 조명이 꺼져 있다고 약속하지 못한다.
    // 문제가 둘 이상 생겼으면 나중에 생긴 것이 notice다 (6.2의 1). 문제마다 한 번씩 LogNotice로 남긴다.
    // 연결은 어떤 까닭으로 실패했든 CameraNotConnected다. 연결된 뒤 촬영을 요청하지 못했거나 받은 이미지를 쓸 수 없으면
    // ImageNotArrived다. 무엇이었는지는 로그의 원인이 말한다.
    // 폴더를 만든 뒤 observer의 OnCaptureStarted를 한 번, 조명을 켜거나 끄는 데 성공할 때마다 OnLightChanged를 부른다.
    // 목록의 판정 근거는 이 촬영에 쓴 basis다. 그래서 찍은 직후에도 결과를 저장할 수 있다 (7의 3).
    // 장마다 `light_on`, `image_requested`, `image_received`, `light_off`를 `number=<번호>`와 함께 Info로 남긴다 (5.5의 3)
    [[nodiscard]] CaptureOutcome Run(const CameraDescriptor& camera, ICaptureObserver& observer, std::stop_token stopToken);
};

// usecase/ReferenceCreation.h — 명세 3.1
struct ReferenceImageCount
{
    size_t foundCount = 0; // 폴더에서 찾은 이미지 수 (3.1의 2)
    size_t usedCount = 0;  // 그 가운데 만드는 데 쓸 수. foundCount와 MAXIMUM_IMAGES 가운데 작은 것 (3.1의 10)
};
struct ReferenceCreated
{
    ReferenceInfo info;
    size_t excludedCount = 0; // 쓰는 이미지 가운데 읽지 못했거나 부품을 찾지 못해 뺀 수 (3.1의 3)
};
struct TooFewImages { size_t usableCount = 0; };         // 명세 6.2의 4의 표, 첫 줄
struct ImageSizeDiffers { std::filesystem::path file; }; // 둘째 줄
struct ReferenceNotSaved {};                             // 셋째 줄
struct CreationCancelled {};
using ReferenceCreationFailure = std::variant<TooFewImages, ImageSizeDiffers, ReferenceNotSaved, CreationCancelled>;

class CReferenceCreation final
{
public:
    static constexpr size_t MAXIMUM_IMAGES = 300; // 명세 3.1의 10

    CReferenceCreation(const IImageFolder& lister, const IImageReader& reader, CReferenceShelf& references, const IClock& clock, ILogger& logger);
    // 창에 보여줄 수. 폴더를 읽지 못하면 둘 다 0. 정지로 멈췄으면 없음
    [[nodiscard]] std::optional<ReferenceImageCount> CountImages(const std::filesystem::path& folder, std::stop_token stopToken) const;
    // 찾은 이미지가 MAXIMUM_IMAGES보다 많으면 이름 순서에서 첫 장과 마지막 장을 넣고
    // 그 사이를 같은 간격으로 골라 MAXIMUM_IMAGES장만 쓴다 (3.1의 10).
    // onProgress(처리한 수, 전체 수)의 약속 (3.1의 6):
    //   - 전체 수는 쓰는 이미지의 수 N이고 바뀌지 않는다. 첫 장을 읽기 전에 (0, N)을 알린다
    //   - 파일을 두 번 읽으므로 한 번의 읽기를 반으로 센다. 첫 번째 읽기에서 i장을 지났으면 i / 2,
    //     두 번째 읽기에서 j장을 지났으면 (N + j) / 2다. 나머지는 버린다
    //   - i와 j는 쓰는 이미지 N장을 차례로 지나간 수다. 읽지 못한 장도, FindParts가 빼서 두 번째에는 읽지 않는 장도 지난 것으로 센다
    //   - 두 읽기 사이의 계산(CReferenceBuilder::FindParts) 동안에는 처리한 수가 N / 2에 머문다
    //   - (N, N)을 알린 뒤에 마지막 계산(CReferenceBuilder::Finish)을 시작한다. 그 전에는 처리한 수가 N보다 작다
    [[nodiscard]] std::expected<ReferenceCreated, ReferenceCreationFailure> Run(Mode mode, const std::string& sName, const std::filesystem::path& folder, const ProgressCallback& onProgress, std::stop_token stopToken);
};

// usecase/CameraSearch.h — 명세 5.1
struct CameraSearchOutcome
{
    std::vector<CameraDescriptor> cameras; // 이름 순서. 같은 시리얼 번호는 한 번
    std::optional<size_t> selectedIndex;   // 골라 둘 카메라 (5.1의 4)
    std::optional<Notice> notice;          // CameraNotFound (5.1의 5)
};
class CCameraSearch final
{
public:
    static constexpr std::chrono::seconds TIMEOUT{30};

    CCameraSearch(ICameraGateway& gateway, ILogger& logger);
    // 한 대도 없을 때, 30초 안에 끝나지 않았을 때, 찾기에 실패했을 때 모두 CameraNotFound다. 로그의 원인이 셋을 가른다 (5.1의 5)
    // 정지가 걸리면 3초 안에 돌아온다. 그때 cameras는 비어 있고 notice는 없다
    [[nodiscard]] CameraSearchOutcome Run(const std::optional<std::string>& lastSerialNumber, std::stop_token stopToken);
};

// usecase/ResultExport.h — 명세 7절. 모드마다 하나씩 만든다
class CResultExport final
{
public:
    CResultExport(const CInspectionSession& session, IResultWriter& writer, const IClock& clock, ILogger& logger);
    // 돌려주는 값: 저장한 파일의 경로. 실패하면 ResultNotSaved
    [[nodiscard]] std::expected<std::filesystem::path, Notice> Run();
};
```

남기는 사건은 데이터 모델 4.3의 표를 따른다. 사건마다 남기는 곳은 하나이고, 줄은 모두 `LogEvent`로 만든다(알린 문제는 `LogNotice`를 거쳐서).

| 사건 | 남기는 곳 |
|---|---|
| `app_started`, `app_stopped` | `app/main.cpp` |
| `cameras_found` | `CCameraSearch::Run` |
| `inspection_started`, `inspection_finished` | `CDatasetInspection::Run` |
| `reinspection_started`, `reinspection_finished` | `CReinspection::Run` |
| `capture_started`, `capture_finished` | `CLiveCapture::Run` |
| `light_on`, `image_requested`, `image_received`, `light_off` | `CLiveCapture::Run` |
| `reference_created` | `CReferenceCreation::Run` |
| `results_saved` | `CResultExport::Run` |
| `settings_not_saved` | `CSettingsKeeper`의 `Set…` |
| `log_file_not_created` | `system/CLogFile`. 표준 오류로 간다 |
| `folders_skipped` | `CStartup::Run`, `CFolderSelection::Run`, `CReferenceCreation::Run`이 `images::LogSkippedFolders`로 |
| `unexpected_error` | `screen/CJobThread`. Qt의 이미지 읽기 스레드에서 난 것은 `screen/CImageProvider`, 창을 만들지 못했거나 `app/main.cpp`까지 나온 것은 `app/main.cpp`. 화면 스레드가 이벤트를 처리하다가 난 것은 Qt가 그 자리에서 프로그램을 끝내므로 남지 않는다 |
| 그 밖의 알린 문제 (명세 6.2의 3) | 그 알림을 만든 곳이 `LogNotice`로 남긴다. `SettingsUnreadable`은 `CSettingsKeeper::Load`, `ReferenceUnreadable`은 `CReferenceShelf::Load`, `LastFolderMissing`은 `CStartup::Run`, `FolderHasNoImages`는 `CFolderSelection::Run`, `ImagesUnreadable`은 `CDatasetInspection::Run`, `CameraNotFound`는 `CCameraSearch::Run`, `ResultNotSaved`는 `CResultExport::Run`, 나머지 다섯은 `CLiveCapture::Run` |
| 만들기 창의 문제 (명세 6.2의 4의 앞 세 줄) | `CReferenceCreation::Run`이 `LogEvent`로 남긴다. 이름은 형식의 이름을 같은 방법으로 바꾼 것이다. `too_few_images`와 `image_size_differs`는 Warn, `reference_not_saved`는 Error다 |

- 시작과 끝이 짝인 사건은 `Run`이 불리면 시작을 남기고, 어떤 길로 나가든 끝을 남긴다. 정지로 멈출 때도, 문제가 생겨 멈출 때도, 예외가 빠져나갈 때도 그렇다.
- 데이터셋 검사와 다시 검사는 이미지마다 남기지 않는다.

모드와 민감도와 카메라를 바꾸는 일은 유스케이스 클래스를 따로 두지 않는다. 뷰모델이 `CSettingsKeeper`의 `Set…`을 작업으로 넣는다. `SetCameraSerial`은 사람이 카메라를 골랐을 때(`CCameraViewModel`의 `Select`)와 실시간 캡처 모드에서 「시작」을 눌렀을 때(`CInspectorViewModel`의 `Start`, 촬영 작업보다 먼저)만 넣는다. 카메라를 찾은 뒤 프로그램이 골라 둔 것으로는 넣지 않는다(명세 8.1의 4).

### storage/, system/, light/, camera/

`app/main.cpp`가 만든다. 다른 모듈은 포트로만 쓴다.

| 클래스 | 구현하는 포트 | 생성자가 받는 것 |
|---|---|---|
| `CImageFiles` | `IImageReader`, `IImageFolder` | 없음 |
| `CCaptureStore` | `ICaptureStore` | 저장 위치(`AppFolders::captures`) |
| `CReferenceFiles` | `IReferenceRepository` | 프로그램 폴더(`AppFolders::program`). 그 아래 `references/`에 쓴다 |
| `CSettingsFile` | `ISettingsRepository` | 프로그램 폴더(`AppFolders::program`) |
| `CCsvResultWriter` | `IResultWriter` | 결과 위치(`AppFolders::results`) |
| `CSystemClock` | `IClock` | 없음 |
| `CSpdLogger` | `ILogger` | `CLogFile`이 만든 로거 |
| `CVirtualLight` | `ILight` | 없음. 켜짐과 꺼짐만 기억하고(`IsOn()`), 어디로도 보내지 않는다 |
| `CPresetFile` | `IPresetRepository` (카메라 설계) | 프로그램 폴더(`AppFolders::program`) |
| `CSetRecordFile` | `ISetRecordWriter` (카메라 설계) | 없음 |
| `CGigECameraNetwork` | `ICameraNetwork` (카메라 설계). `ILiveCamera`를 구현한 것을 만들어 준다 | `CLogFile`이 만든 로거. `devices/camera`의 `CCameraHub` 하나를 갖고, `devices/camera`의 값을 `cameraUsecase/`의 값으로 이름만 옮긴다. 실패를 스스로 남기지 않는다 |

`storage/` 안의 여러 클래스가 함께 쓰는 함수:

```cpp
// storage/FileNames.h — CCaptureStore, CCsvResultWriter가 쓴다
namespace files
{
// 명세 1.2의 시각 이름. 예: 2026-12-27_13-03-26
[[nodiscard]] std::string FormatTimeName(const LocalTime& time);
// folder / (sStem + sSuffix). 이미 있으면 sStem 뒤에 -2, -3, …을 붙인 것 가운데 없는 첫 경로 (명세 5.4의 3, 7의 2)
[[nodiscard]] std::filesystem::path FindFreePath(const std::filesystem::path& folder, const std::string& sStem, const std::string& sSuffix);
}

// storage/AtomicWrite.h — CCaptureStore, CReferenceFiles, CSettingsFile, CCsvResultWriter가 쓴다
namespace files
{
// target과 같은 폴더의 임시 파일에 write가 쓰게 한 뒤 target으로 이름을 바꾼다 (데이터 모델 1.1).
// 임시 파일의 이름은 `.tmp-` 뒤에 target의 파일 이름을 붙인 것이다. 점으로 시작하므로 이미지 찾기가 건너뛰고,
// 확장자가 같으므로 OpenCV가 같은 형식으로 쓴다.
// write는 다 쓰였는지 확인하고, 아니면 원인을 돌려준다. write가 원인을 돌려주거나 std::exception을 던지거나
// 이름을 바꾸지 못하면 임시 파일을 지우고 그 원인을 돌려준다. 부르는 쪽이 원인을 로그에 남긴다
[[nodiscard]] std::expected<void, std::string> WriteAtomically(const std::filesystem::path& target, const std::function<std::expected<void, std::string>(const std::filesystem::path& temporary)>& write);
// 글 하나를 같은 방법으로 쓴다. CSettingsFile과 CCsvResultWriter가 쓴다
[[nodiscard]] std::expected<void, std::string> WriteTextAtomically(const std::filesystem::path& target, std::string_view text);
}
```

```cpp
// system/AppFolders.h — app/main.cpp가 쓴다
struct AppFolders
{
    std::filesystem::path program;  // ~/Documents/VisionInspector. settings.json과 references/를 둔다 (데이터 모델 1절)
    std::filesystem::path results;  // program 아래의 results (명세 7의 2)
    std::filesystem::path logs;     // program 아래의 logs (데이터 모델 4.1)
    std::filesystem::path captures; // ~/Pictures/SentechExperiments (명세 5.4의 2)
};
// 홈 폴더를 알 수 없으면 없음
[[nodiscard]] std::optional<AppFolders> ResolveAppFolders();
```

프로그램 폴더는 macOS와 Linux가 같다. 운영체제마다 다른 자리를 쓰지 않는다(데이터 모델 1절).

```cpp
// system/LogFile.h — app/main.cpp가 쓴다
class CLogFile final
{
public:
    // 이번에 켠 프로그램의 로그 파일 하나를 만들고, 거기에 쓰는 로거를 만든다 (데이터 모델 4.1, 4.2).
    // 이름은 logsFolder/<startedAt의 날짜>-<두 자리 번호>.log다. 번호는 그 날짜의 파일 가운데 가장 큰 번호 + 1이고,
    // 그 이름을 다른 프로그램이 먼저 만들었으면 다음 번호를 쓴다. 있는 파일에는 쓰지 않는다.
    // 크기로 나누지 않고, 지난 파일을 지우지 않는다. Error·Warn·Info만 남기고 한 줄마다 바로 쓴다.
    // 폴더가 없으면 만든다. 파일을 만들 수 없으면 예외를 내보내지 않고, 표준 오류에 쓰는 로거를 만든다
    CLogFile(const std::filesystem::path& logsFolder, const LocalTime& startedAt);
    // 이 객체가 살아 있는 동안만 쓴다. 검사의 기록과 카메라 코드의 기록이 이 로거 하나로 들어간다
    [[nodiscard]] std::shared_ptr<spdlog::logger> GetLogger() const noexcept;
    // 이번에 만든 로그 파일의 경로. 만들지 못했으면 만들려던 경로다. 예상하지 못한 오류를 알릴 때 넣는다 (명세 6.2의 3, 4)
    [[nodiscard]] const std::filesystem::path& GetPath() const noexcept;
};

// system/SpdLogger.h
class CSpdLogger final : public ILogger
{
public:
    explicit CSpdLogger(std::shared_ptr<spdlog::logger> pLogger);
    void Log(LogLevel level, std::string_view message) noexcept override;
};
```

- spdlog의 전역 레지스트리를 쓰지 않는다. 로거와 그 스레드 풀은 `CLogFile`이 갖고, 필요한 곳에 넘긴다.
- 사본에서 확인한 구성: `std::make_shared<spdlog::details::thread_pool>(8192, 1)`, `spdlog::async_logger(…, async_overflow_policy::block)`, `flush_on(info)`. 이렇게 하면 도는 중에도 줄이 바로 파일에 보이고, `spdlog::shutdown()` 없이 객체를 없애도 5,002줄이 모두 남았다. 시각은 부른 때의 것이다.
- 파일을 차지하는 방법도 확인했다. `std::ofstream`의 `std::ios::noreplace`(C++23)가 이 컴퓨터의 컴파일러에서 된다. 가장 큰 번호 + 1부터 이 방법으로 파일을 차지한 뒤 `spdlog::sinks::basic_file_sink_mt`로 여니, 40개를 동시에 켜도 파일이 겹치지 않았고 앞 번호의 파일을 지워도 번호가 되돌아가지 않았다.
- 로그 파일을 만들 수 없어도 프로그램은 켜진다(데이터 모델 4.1). 이 경우를 위한 알림은 두지 않는다.

### screen/ — C++

```cpp
// screen/JobThread.h — Qt를 쓰지 않는다. 뷰모델이 쓴다
class CJobThread final
{
public:
    using Job = std::function<void(std::stop_token)>;
    using FailureHandler = std::function<void()>;

    explicit CJobThread(ILogger& logger);
    ~CJobThread(); // Shutdown()
    // 화면 스레드에서 부른다. 작업은 넣은 순서대로 하나씩, 모두 한 번씩 돈다.
    // 돌려주는 값: 이 작업에만 정지를 거는 것. 작업이 돌기 전에 걸어도 되고, 그러면 작업은 정지가 걸린 토큰을 받고 돈다.
    // 작업이 예외를 내보내면 여기서 잡는다 (명세 6.2의 6): LogEvent로 `unexpected_error`를 Error로 한 번 남기고(std::exception이면 cause에 what()),
    // onFailure를 이 스레드에서 부른 뒤 다음 작업을 돌린다. 예상하지 못한 예외를 잡는 곳은 여기 하나다
    std::stop_source Post(Job job, FailureHandler onFailure);
    // 도는 작업과 기다리는 작업 모두에 정지를 걸고, 남은 작업을 차례로 돌린 뒤 스레드가 끝나기를 기다린다.
    // 그 뒤에 넣는 작업은 돌지 않는다. 두 번 불러도 된다
    void Shutdown();
    // 도는 작업과 기다리는 작업 모두에 정지를 걸고 바로 돌아온다. 기다리지 않는다. 그 뒤에 넣는 작업은 돌지 않는다.
    // 끌 때 여러 CJobThread에 정지를 먼저 모두 거는 데 쓴다 (카메라 설계 「스레드」의 끄기)
    void RequestStop() noexcept;
};

// screen/ImageProvider.h — QML의 `image://inspection/…`
class CImageProvider final : public QQuickImageProvider
{
public:
    CImageProvider(const IImageReader& reader, ILogger& logger);
    // id에서 파일 경로를 꺼내 읽고, requestedSize에 맞게 비율을 지켜 줄여서 돌려준다. 읽지 못하면 빈 QImage.
    // requestedSize의 한쪽이 0 이하면 다른 쪽에 맞춰 줄인다. QML이 sourceSize.width만 주면 높이가 0으로 온다.
    // 둘 다 0 이하면 줄이지 않는다. 예외를 밖으로 내보내지 않는다 (Qt의 스레드에서 불린다):
    // 예상하지 못한 예외는 잡아서 파일과 원인을 `unexpected_error`로 남기고 빈 QImage를 준다
    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
};
// 그 파일을 가리키는 `image://inspection/…` 주소. CInspectionListModel과 CSelectionViewModel이 쓴다
[[nodiscard]] QUrl MakeImageUrl(const std::filesystem::path& file);

// screen/PathText.h — 경로를 다루는 뷰모델이 쓴다
[[nodiscard]] QString GetPathText(const std::filesystem::path& path);
[[nodiscard]] std::filesystem::path GetPath(const QUrl& address); // 폴더 고르기 창이 준 주소
```

뷰모델은 `QObject`이고 화면 스레드에서만 쓴다. 아래는 뷰모델끼리 부르는 C++ 쪽 함수다. QML이 보는 것은 다음 절에 있다.

```cpp
// screen/InspectionListModel.h — 한 모드의 목록의 화면 쪽 사본
// 작업 스레드가 알린 변화를 잠금 안에 모아 두고, 화면 스레드가 한 번에 반영한다. 화면에 넣는 일은 언제나 하나뿐이다.
// 한 장마다 하나씩 넣으면, 이미지가 아주 빨리 끝나는 긴 목록에서 일이 쌓여 창이 멈춘다 (명세 4.2의 3, 6.3의 1)
class CInspectionListModel final : public QAbstractListModel, public ISessionObserver
{
public:
    [[nodiscard]] const std::vector<InspectionItem>& GetItems() const noexcept;
    [[nodiscard]] const Summary& GetSummary() const noexcept;
signals:
    void ListReplaced();
    // iFirst부터 iLast까지의 줄. 천천히 바뀌면 한 줄이고, 밀렸다가 모이면 여러 줄이다. iLast가 가장 나중의 것이다
    void ItemsAppended(int iFirst, int iLast);
    void ItemsJudged(int iFirst, int iLast);
};

// screen/NoticeViewModel.h — 명세 6.2
enum class NoticeAction { FindCameras, Restart, SaveAgain, ShowInList, SelectFolder, CreateReference, Close };
class CNoticeViewModel final : public QObject
{
public:
    void Show(const Notice& notice); // 앞의 알림을 바꾼다
    void Clear();
    // 알린 일이 다시 해서 되었을 때 그 알림만 지운다. 다른 알림은 그대로 둔다 (명세 6.2의 2)
    void ClearCameraNotFound();
    void ClearResultNotSaved();
    void ClearReferenceUnreadable(Mode mode);
signals:
    void ActionRequested(NoticeAction action); // 알림의 단추를 눌렀다. 알림은 이미 지워졌다
};

// screen/SelectionViewModel.h — 명세 4.2의 2
class CSelectionViewModel final : public QObject
{
public:
    void SetList(CInspectionListModel* pList); // 모드를 바꿨을 때
    void FollowLatest();                       // 「시작」을 눌렀을 때. 방금 검사한 이미지를 따라간다
    void SelectFirstUnreadable();              // 「목록에서 보기」
};

// screen/CameraViewModel.h — 명세 5.1. 찾기는 두 작업 공간이 함께 쓴다. 카메라 작업 공간의 「다시 찾기」도 이것의 Find()다 (5.1의 1)
class CCameraViewModel final : public QObject
{
public:
    void SetLastSerial(const std::optional<std::string>& lastSerialNumber); // 켠 뒤에 한 번
    // 모드가 바뀌었다. 실시간 캡처 모드가 되면 찾기를 시작하고, 이미 찾는 중이면 그 결과를 기다린다 (5.1의 1).
    // 데이터셋 모드인 동안 끝난 찾기는 알리지 않는다 (5.1의 6)
    void SetLiveMode(bool bLive);
    // 검사가 시작되고 끝날 때 CInspectorViewModel이 부른다. 검사하는 동안 끝난 찾기는 알리지 않는다 (5.1의 7)
    void SetInspecting(bool bInspecting);
    // 프로그램을 켠 뒤 한 번도 찾지 않았을 때만 Find()를 부른다. 카메라 작업 공간을 보여줄 때 CWorkspaceViewModel이 부른다 (카메라 명세 3.1의 1)
    void FindOnce();
    [[nodiscard]] std::optional<CameraDescriptor> GetSelected() const;
    [[nodiscard]] bool IsSearching() const noexcept;
signals:
    void Changed(); // 찾는 중인지, 목록, 고른 카메라가 바뀌었다
    void SearchFailed(); // 찾기 작업이 예상하지 못한 오류로 끝났다. 카메라 작업 공간의 CCameraDeskViewModel이 받는다 (카메라 명세 3.1의 10)
};

// screen/ReferenceViewModel.h — 명세 3.1, 3.2
class CReferenceViewModel final : public QObject
{
public:
    void SetMode(Mode mode);
    void SetInfo(Mode mode, const std::optional<ReferenceInfo>& info); // 켠 뒤에 모드마다 한 번
    [[nodiscard]] bool Has(Mode mode) const noexcept;
    [[nodiscard]] bool IsCreating() const noexcept;
    void Cancel(); // QML의 「취소」. 만드는 중에 끌 때 CInspectorViewModel도 부른다 (명세 8.3의 3)
signals:
    void Created(const QString& status); // 다 만들었다. status는 상태 줄에 보여줄 글
    void CreatingChanged();
};

// screen/InspectorViewModel.h
class CInspectorViewModel final : public QObject, public ICaptureObserver
{
public:
    void StartUp(); // main.cpp가 QML을 띄운 뒤 한 번 부른다. CStartup을 작업으로 넣는다
};
```

- 뷰모델의 생성자는 그 클래스를 만드는 쪽이 정한다. 쓰는 것은 다음과 같다.

| 뷰모델 | 쓰는 것 |
|---|---|
| `CInspectorViewModel` | 작업 스레드, 유스케이스(`CStartup`, `CFolderSelection`, `CDatasetInspection`, 모드마다의 `CReinspection`과 `CResultExport`, `CLiveCapture`), `CSettingsKeeper`, 두 목록 모델, 나머지 네 뷰모델, `CWorkspaceViewModel`(카메라 설계), SDK가 있는지, 로그 파일의 경로 |
| `CSelectionViewModel` | 목록 모델 |
| `CNoticeViewModel` | 없음 |
| `CCameraViewModel` | 작업 스레드, 카메라 찾기 스레드, `CCameraSearch`, `CSettingsKeeper`, `CNoticeViewModel`, 로그 파일의 경로 |
| `CReferenceViewModel` | 작업 스레드, `CReferenceCreation`, 로그 파일의 경로 |

- `CInspectorViewModel`은 켠 뒤에 `StartupOutcome::workspace`를 `CWorkspaceViewModel::ShowAtStart`에 넘겨, 보여줄 작업 공간을 알린다.
- `CInspectorViewModel`은 다른 네 뷰모델의 함수를 부르고, `CCameraViewModel`은 `CNoticeViewModel`의 `Show`와, 카메라를 찾았을 때 `ClearCameraNotFound`를 부른다. 그 반대 방향은 Qt 시그널이다(`ActionRequested`, `Changed`, `InfoChanged`, `Created`, `CreatingChanged`). 그래서 뷰모델 사이에 서로를 부르는 고리가 없다.
- `CInspectorViewModel`과 `CReferenceViewModel`은 자기가 넣은 긴 작업의 `std::stop_source`를 갖고 있는다(「정지와 취소」). 작업이 끝났다는 값을 받으면 버린다.
- 작업을 넣는 세 뷰모델은 `Post`에 넘기는 `onFailure`에서 화면 스레드로 넘어가, 하던 일의 표시를 풀고 예상하지 못한 오류를 알린다. `CInspectorViewModel`과 `CCameraViewModel`은 `CNoticeViewModel::Show(UnexpectedError{로그 파일의 경로})`를 부른다. `CReferenceViewModel`의 작업은 모두 만들기 창의 일이므로 창 안의 `errorText`에 명세 6.2의 4의 넷째 문구를 넣는다. 끄려고 작업이 끝나기를 기다리던 중이었으면(명세 8.3의 2, 3) 프로그램을 끝낸다.
- `CCameraViewModel`은 사람이 `Select`로 고른 카메라만 `CSettingsKeeper::SetCameraSerial`에 넣는다. 찾은 뒤 골라 둔 카메라는 넣지 않는다(명세 8.1의 4).
- `CReferenceViewModel`은 `ProgressCallback`으로 받은 처리한 수가 전체 수와 같아지면 "계산하는 중"으로 바꾼다(명세 3.1의 6). `CReferenceCreation::Run`이 그 값을 알린 뒤에 계산을 시작한다.
- 알림과 상태 줄과 요약의 문구는 그 문구를 보여주는 뷰모델의 `.cpp`가 만든다. QML은 받은 글을 보여주기만 한다. 단추의 이름처럼 바뀌지 않는 글은 QML에 둔다.
- `CNoticeViewModel`은 알림의 종류(오류인지 알림인지)를 `usecase/`의 `IsErrorNotice`로 안다. 로그의 수준을 정하는 것과 같은 함수다.

### QML이 보는 것

`main.cpp`가 뷰모델 다섯 개를 `setInitialProperties`로 `Main.qml`의 `required property`에 넣고, `loadFromModule("VisionInspector", "Main")`으로 띄운다: `inspector`, `selection`, `notice`, `cameras`, `reference`. 속성은 모두 읽기 전용이고 바뀌면 알린다. 바꾸는 일은 함수로 한다.

카메라 작업 공간이 생기면서 달라진 것(카메라 설계 「QML이 보는 것」):

- `Main.qml`이 받는 것에 `workspace`(`WorkspaceViewModel`)와 `cameraDesk`(`CameraDeskViewModel`, SDK가 없으면 `null`)가 더해진다.
- 검사 화면은 `Main.qml`이 아니라 `InspectWorkspace.qml`에 있다. 위의 다섯을 그대로 받는다. `Main.qml`은 `WorkspaceSwitch`와 두 작업 공간 가운데 하나를 보여준다. 항목의 `objectName`은 옮겨도 그대로다.
- `NoticeBar.qml`은 `NoticeViewModel` 대신 값(`shown`, `error`, `text`, `buttonText`)과 시그널 `actionRequested`를 받는다. 두 작업 공간이 저마다 하나씩 쓴다.

**QML이 뷰모델을 형식으로 아는 방법**

뷰모델 다섯과 목록 모델에 모두 해당한다. 작은 프로그램으로 확인한 방법이다.

- 클래스에 `QML_NAMED_ELEMENT(<C를 뗀 이름>)`과 `QML_UNCREATABLE("…")`을 둔다. QML이 형식의 이름은 알지만 만들 수는 없다. 만드는 곳은 C++이다(기본 생성자가 없다).

| C++ 클래스 | QML에서의 이름 |
|---|---|
| `CInspectorViewModel` | `InspectorViewModel` |
| `CSelectionViewModel` | `SelectionViewModel` |
| `CNoticeViewModel` | `NoticeViewModel` |
| `CCameraViewModel` | `CameraViewModel` |
| `CReferenceViewModel` | `ReferenceViewModel` |
| `CInspectionListModel` | `InspectionListModel` |

- `main.cpp`는 `setInitialProperties`에 `QVariant::fromValue(&viewModel)`로 넘긴다.
- QML은 그 형식의 `required property`로 받는다. 예: `required property InspectorViewModel inspector`. 자식 QML 파일도 자기가 보여주는 것을 가진 뷰모델이나 목록 모델을 같은 방법으로 받는다. 형식 없이(`var`) 받지 않는다.
- 이렇게 하면 `MaxWarnings=0`의 `all_qmllint`가 경고 없이 0으로 끝나고, 속성 이름을 잘못 쓰면 2로 끝난다.
- QML 테스트(`vision_qml_tests`)는 `QUICK_TEST_MAIN_WITH_SETUP`으로 뷰모델을 만들어 넘긴다. 눌러 볼 부품은 `TestCase` 밖에 둔다. `TestCase`는 보이지 않는 항목이라 그 안의 단추는 눌리지 않는다.

**`inspector` (`CInspectorViewModel`)**

| 속성 | 형식 | 뜻 |
|---|---|---|
| `liveMode` | bool | 실시간 캡처 모드다 |
| `cameraSdkAvailable` | bool | 카메라 SDK가 있다 (명세 6.3의 4) |
| `inspecting` | bool | 검사 중 |
| `canChangeMode`, `canEnterLive`, `canSelectFolder`, `canSelectCamera`, `canStart`, `canStop`, `canChangeSettings`, `canReinspect`, `canSaveResults` | bool | `AllowedActions`의 값 그대로 |
| `datasetFolder` | string | 고른 폴더. 없으면 빈 문자열 |
| `sensitivity` | int | 1~10 |
| `lowestSensitivity`, `highestSensitivity` | int | 민감도의 처음과 끝. 바뀌지 않는다 |
| `lightOn` | bool | 조명이 켜져 있다 |
| `list` | `InspectionListModel` | 지금 모드의 목록 |
| `summaryText` | string | 이미지 수, 판정마다의 수. 「요약」이고, `SummaryBar.qml`이 이것과 아래 세 속성을 보여준다 |
| `caughtRateText`, `falseAlarmRateText` | string | 예: `96% (89/93)`. 보여주지 않을 때는 빈 문자열 |
| `ratesNoteText` | string | 비율을 보여주지 않는 이유. 없으면 빈 문자열 |
| `statusText`, `progressText` | string | 상태 줄의 왼쪽과 오른쪽 |
| `quitPromptVisible` | bool | "검사를 멈추고 끌까요?"를 묻는 중 |

| 함수 | 하는 일 |
|---|---|
| `SetLiveMode(bool bLive)` | 모드를 바꾼다 |
| `SelectFolder(QUrl folder)` | 이미지 폴더를 고른다 |
| `SetSensitivity(int iLevel)` | 민감도를 바꾼다 |
| `Start()`, `Stop()`, `Reinspect()`, `SaveResults()` | 그 단추 |
| `bool RequestClose()` | 창을 닫으려 할 때. true면 바로 닫는다. false면 닫지 않고 기다린다 (명세 8.3) |
| `ConfirmQuit()`, `KeepRunning()` | 묻는 창의 「끄기」, 「계속」 |

| 시그널 | 뜻 |
|---|---|
| `FolderDialogRequested()` | 폴더 고르는 창을 열어야 한다 (알림의 「폴더 선택」) |
| `ReferenceDialogRequested()` | 검사 기준 만들기 창을 열어야 한다 (알림의 「검사 기준 만들기」) |
| `ReadyToQuit()` | 이제 프로그램을 끝내도 된다 |

- 대문자로 시작하는 시그널은 QML의 처리기(`Connections`의 `function on…()`)로 받을 수 없다. 실행할 때 경고만 나오고 불리지 않으며 `all_qmllint`도 잡지 못한다. 이름을 그대로 불러 잇는다: `Component.onCompleted: inspector.ReadyToQuit.connect(close)`.
- 이름, 경로, 알림처럼 밖에서 온 글이 들어가는 `Text`에는 `textFormat: Text.PlainText`를 준다. 기본값은 `<b>` 같은 글을 서식으로 해석한다.

**`list` (`CInspectionListModel`)의 role**

| role | 형식 | 뜻 |
|---|---|---|
| `number` | int | 1부터 |
| `name` | string | `InspectionItem::sName` |
| `thumbnail` | url | `MakeImageUrl`의 주소 |
| `inspected` | bool | 판정이 있다 |
| `unreadable` | bool | 읽지 못함 |
| `badgeText` | string | `OK`, `NG`, `–`, 빈 문자열 |
| `badgeKind` | string | `ok`, `ng`, `none`, 빈 문자열 |
| `mismatchText` | string | `놓침`, `잘못 봄`, 빈 문자열 |

**`selection` (`CSelectionViewModel`)**

| 속성 | 형식 | 뜻 |
|---|---|---|
| `index` | int | 고른 자리. 없으면 -1 |
| `source` | url | 고른 이미지의 주소. 없으면 빈 주소 |
| `caption` | string | 이미지 위에 적는 글. 데이터셋의 이미지는 이름이고, 찍은 이미지는 `카메라 이름 · 파일 이름 · 찍은 시각`이다 (명세 5.3의 11). 카메라 이름은 그 이미지가 든 폴더의 이름이다 (명세 5.4의 2와 4) |
| `imageWidth`, `imageHeight` | int | 원본의 픽셀 수. 불량 위치를 그릴 때 쓴다. 모르면 0 |
| `verdictKind` | string | `ok`, `ng`, `none`, `unreadable`, 빈 문자열(검사하지 않음) |
| `verdictText`, `detailText` | string | 판정 칸의 큰 글과 작은 글 |
| `noReference` | bool | 이미지 위에 "검사 기준 없음"을 보여준다 |
| `regions` | list | 불량 위치 전부. 하나가 `{ number: int, points: list<point> }`. 좌표는 원본의 픽셀 |
| `listedRegions` | list | 판정 칸에 적을 다섯 곳까지. 하나가 `{ number: int, areaText: string }` (명세 2.2의 3) |
| `moreRegionsText` | string | `외 N곳`. 없으면 빈 문자열 |
| `truthText`, `matchText` | string | 정답과, 판정이 정답과 같은지. 모르면 빈 문자열 |
| `matchKind` | string | `match`, `miss`, 빈 문자열 |

함수: `Select(int iIndex)` — 목록의 이미지를 눌렀을 때.

**`notice` (`CNoticeViewModel`)**

| 속성 | 형식 | 뜻 |
|---|---|---|
| `visible` | bool | 알림이 있다 |
| `error` | bool | 종류가 오류다. 아니면 알림 |
| `text`, `buttonText` | string | 명세 6.2의 3의 문구와 단추 |

함수: `InvokeAction()` — 알림의 단추를 눌렀을 때.

**`cameras` (`CCameraViewModel`)**

| 속성 | 형식 | 뜻 |
|---|---|---|
| `searching` | bool | 카메라를 찾는 중 |
| `names` | list<string> | 찾은 카메라의 이름 |
| `selectedIndex` | int | 고른 카메라. 없으면 -1 |

함수: `Find()` — 다시 찾기. `Select(int iIndex)` — 카메라를 고른다.

**`reference` (`CReferenceViewModel`)**

| 속성 | 형식 | 뜻 |
|---|---|---|
| `exists` | bool | 지금 모드의 검사 기준이 있다 |
| `name`, `detailText` | string | 이름과, 정상 이미지 수와 만든 때 |
| `foundText` | string | 창에서 고른 폴더에서 찾은 이미지 수. 300장보다 많으면 300장을 골라 쓴다는 것도 적는다 (명세 3.1의 2, 10). 세지 않았으면 빈 문자열 |
| `creating` | bool | 만드는 중 |
| `progressDone`, `progressTotal` | int | 처리한 수와 전체 수. 전체 수는 쓰는 이미지의 수다 (명세 3.1의 6) |
| `computing` | bool | 이미지를 모두 읽었고 계산하는 중이다. 이때 "계산하는 중"을 보여준다 |
| `errorText` | string | 창 안에 보여줄 문제 (명세 6.2의 4의 네 가지). 없으면 빈 문자열 |

함수: `CountImages(QUrl folder)`, `Create(QString name, QUrl folder)`, `Cancel()`.

### app/

```cpp
// app/CameraWiring.h — main.cpp가 쓴다. 정의는 CameraWiring.cpp와 NoCameraWiring.cpp 가운데 하나
namespace wiring
{
// 카메라 SDK와 함께 빌드했으면 카메라 어댑터, 아니면 nullptr. pLogger는 카메라 코드가 쓸 로거다.
// 만드는 것만으로는 SDK를 켜지 않는다. SDK는 카메라를 찾거나 연결할 때 처음 켠다. 데이터셋 모드로 켠 프로그램은 네트워크를 건드리지 않는다.
// ICameraNetwork는 cameraUsecase/의 포트다 (카메라 설계)
[[nodiscard]] std::unique_ptr<ICameraNetwork> CreateCameraNetwork(std::shared_ptr<spdlog::logger> pLogger);
}
```

- `main.cpp`만 구체 어댑터의 이름을 부른다. 목록 모델을 먼저 만들고 그것을 `CInspectionSession`에 넘긴다.
- `main.cpp`는 `ICameraNetwork`가 있을 때 카메라 작업 공간의 객체를 만들고(카메라 설계 「storage/, camera/, app/」), `CCameraSearch`와 `CLiveCapture`에는 `ICameraGateway`로 `cameraUsecase/CSharedCameraGateway`를 넘긴다.
- `main.cpp`는 `CSystemClock` 다음에 `CLogFile`을 만들고 가장 나중에 없앤다. 받는 것은 `AppFolders::logs`와 `CSystemClock`이 준 지금 시각이다. 그 로거 하나를 `CSpdLogger`와 `wiring::CreateCameraNetwork`에 넘기고, 로그 파일의 경로를 작업을 넣는 세 뷰모델에 넘긴다.
- `main.cpp`는 `CSpdLogger`에 `LogEvent`로 `app_started`와 `app_stopped`를 남긴다(데이터 모델 4.3). `app_started`는 로거를 만든 바로 뒤에 `camera_sdk=<SDK가 있는지>`와 함께, `app_stopped`는 모든 `CJobThread`의 `Shutdown()`이 끝난 뒤에 남긴다.
- 창을 만들지 못하면 QML 엔진이 알려 준 까닭을 `unexpected_error`의 원인으로 남기고 0이 아닌 코드로 끝낸다. 화면 스레드에서 빠져나온 예외도 같다. 홈 폴더를 알 수 없으면 표준 오류에 까닭을 쓰고 끝낸다(데이터 모델 1절).
- macOS에서는 글꼴 목록에 "Apple SD Gothic Neo"를 더한다. Qt의 기본 글꼴만으로는 한글의 굵은 글씨가 보통 굵기로 나온다.
- 창을 닫는 길은 하나다. 닫기 단추, macOS의 Cmd+Q와 Dock의 「종료」가 모두 창의 `closing`을 지나 `RequestClose()`를 부른다. `ReadyToQuit`은 창을 다시 닫고, 그때는 `RequestClose()`가 언제나 true다.

### devices/

아래의 파일은 모두 `devices/camera/`에 있다.

지금 코드와 명세의 차이를 메우는 방법:

| 지금 코드 | 메우는 방법 |
|---|---|
| `CGigEManager::Initialize()`가 찾은 카메라 전부에 연결한다 (`GigEManager.cpp:17-55`) | VisionInspector는 `CGigEManager`를 쓰지 않는다. `gige::FindCameras`는 연결하지 않고 `IStInterface::GetIStDeviceInfo`만 읽는다 |
| 이미지를 밖에서 받을 길이 없다 | `CCameraConnection`이 `CGigECamera::SetFrameQueue`로 받아 `WaitForImage`로 내준다 |
| 없는 카메라의 촬영 요청, 오지 않은 이미지, `StartAcquisition`의 실패를 알 수 없다 | `CCameraConnection`의 함수가 결과로 돌려준다. `StartAcquisition`은 반환형을 바꾼다 |
| 연결을 기다리는 30초 동안 멈출 수 없다 (`GigECamera.cpp:50-69`) | `Initialize`가 `timeout`과 `stopToken`을 받는다. 부르는 곳은 작업 스레드다 |
| 트리거 설정에 실패해도 `Initialize`가 성공을 돌려준다 (`NodeMapUtil.cpp:91-126`이 예외를 잡아 출력만 한다) | `SetEnumeration`과 `SetTriggerMode`가 설정의 이름과 값을 더한 예외를 내보내고(`Cannot set TriggerMode to On: …`), `Initialize`가 실패로 돌려준다 (명세 5.2의 2) |
| 카메라 표에 없으면 이름이 비어 있다 | `CameraInfo::sModelName`을 주고, 이름은 `usecase/`의 `GetCameraName`이 정한다 |
| `GenICam::GenericException`이 `std::exception`이 아니다 | 새 두 `.cpp`가 잡아서 `CameraFailure`로 바꾼다. 밖으로 나가지 않는다 |
| 저장 경로와 저장(`CImageProcess::SetSavePath`, `CImageSaverThreadPool`) | 쓰지 않는다. `ICaptureStore`가 맡는다 |
| `ILightController`에 켜기와 끄기가 없다 | 쓰지 않는다. `usecase/`의 `ILight`가 맡는다 |
| `CLogger`가 표준 출력에만 쓴다 | `CLogger`를 없앤다. 카메라 코드는 받은 spdlog의 로거에 쓰고, VisionInspector에서는 그 로거가 검사 프로그램의 로그 파일이다 (데이터 모델 4절) |
| 헤더에 SDK 형식과 `using namespace`가 있다 | 새 헤더 넷은 SDK 헤더를 포함하지 않는다. `visionCamera`는 이 넷과 spdlog의 헤더만 포함한다 |

새로 생기는 것. `visionInspector/camera/`가 쓴다.

카메라 작업 공간을 더하면서 이 가운데 둘이 바뀌었다(카메라 설계 「공개 인터페이스」의 `devices/`). `gige::FindCameras`는 없어지고 하던 일은 `CCameraHub::Find`가 한다. `CCameraConnection`은 카메라 설계의 것으로 바뀌고, 만드는 곳이 `CCameraHub::Open`이 된다. `CameraInfo`에는 값이 더해진다. 아래의 두 선언은 그 전의 것이고, 이 문서의 다른 곳이 그 이름으로 적은 약속(찾는 동안 바꾸지 않는 것, 정지에 돌아오는 시간, 로그의 규칙)은 `CCameraHub`의 같은 일에 그대로 남는다.

```cpp
// CameraInfo.h
struct CameraInfo
{
    std::string sSerialNumber;
    std::string sModelName;
    std::string sTableName; // CAMERA_MAP의 이름. 표에 없으면 빈 문자열
};

// CameraFailure.h
enum class CameraFailureKind { TimedOut, Stopped, Failed };
struct CameraFailure
{
    CameraFailureKind kind = CameraFailureKind::Failed;
    std::string sCause; // SDK가 알려준 원인
};

// CameraFinder.h
namespace gige
{
// 네트워크의 카메라를 찾는다. 연결하지 않고, 어떤 카메라의 설정도 IP 주소도 바꾸지 않는다.
// 한 카메라가 여러 번 나올 수 있다. timeout 안에 돌아온다.
// stopToken에 정지가 걸리면 3초 안에 Stopped로 돌아온다.
// pLogger에는 찾은 것만 Info로 남긴다. 실패는 남기지 않고 돌려준다
[[nodiscard]] std::expected<std::vector<CameraInfo>, CameraFailure> FindCameras(std::chrono::milliseconds timeout, std::stop_token stopToken, std::shared_ptr<spdlog::logger> pLogger);
}

// CameraConnection.h — 카메라 한 대와의 연결. 없애면 촬영을 멈추고 연결을 끊는다
class CCameraConnection final
{
public:
    // 그 시리얼 번호의 카메라에만 연결하고, 소프트웨어 트리거로 바꾸고, 이미지를 받기 시작한다.
    // 카메라가 CAMERA_MAP에 있고 표의 주소가 컴퓨터와 같은 네트워크이면 IP 주소를 표의 주소로 바꾼다.
    // 다른 카메라는 건드리지 않는다. 소프트웨어 트리거로 바꾸지 못했으면 Failed다 (명세 5.2의 2).
    // 그 카메라가 보이지 않으면 timeout까지 다시 찾는다. 케이블을 다시 꽂은 카메라는 주소를 다시 받는 동안 보이지 않는다 (명세 9.2의 4)
    // pLogger에는 연결의 진행만 남긴다. 실패는 남기지 않고 돌려준다
    [[nodiscard]] static std::expected<std::unique_ptr<CCameraConnection>, CameraFailure> Open(const std::string& sSerialNumber, std::chrono::milliseconds timeout, std::stop_token stopToken, std::shared_ptr<spdlog::logger> pLogger);
    ~CCameraConnection();

    // 촬영을 요청한다. 그 전에 와 있던 이미지는 버린다
    [[nodiscard]] std::expected<void, CameraFailure> Trigger();
    // 8비트 1채널 또는 8비트 3채널(BGR). timeout 안에 오지 않으면 TimedOut, 그 형식으로 바꿀 수 없으면 Failed
    [[nodiscard]] std::expected<cv::Mat, CameraFailure> WaitForImage(std::chrono::milliseconds timeout);
};
```

- `CImageProcess::ConvertToMat`은 8비트 흑백과 8비트 Bayer만 위의 형식으로 바꾼다. 8비트보다 깊은 형식은 16비트로, 그 밖의 색 형식은 빈 행렬로 돌려준다(`ImageProcess.cpp:74-94`, `devices/tests/unit/camera/ImageProcess_test.cpp:69-82`). 나머지 형식을 어떻게 맞출지는 `CCameraConnection`을 만드는 쪽이 정한다.
- SDK에는 장치를 찾는 시간을 정하는 `IStInterface::SetUpdateDeviceListTimeout`이 있다(SDK 헤더 `StApi/IStInterface.h`). 카메라의 설정이 아니라 컴퓨터 쪽의 값이다.

바뀌는 것:

```cpp
// GigECamera.h
constexpr std::chrono::seconds CONNECT_TIMEOUT{30};

// 전: explicit CGigECamera(std::string sRootDir, std::shared_ptr<CLogger> pLogger);
explicit CGigECamera(std::string sRootDir, std::shared_ptr<spdlog::logger> pLogger);

// 전: bool Initialize(IStInterface* pInterface, uint32_t deviceIndex);
[[nodiscard]] std::expected<void, CameraFailure> Initialize(IStInterface* pInterface, uint32_t deviceIndex, std::chrono::milliseconds timeout = CONNECT_TIMEOUT, std::stop_token stopToken = {});

// 전: void StartAcquisition();
[[nodiscard]] std::expected<void, std::string> StartAcquisition();

// GigEManager.h
// 전: explicit CGigEManager(std::string sRootDir);
CGigEManager(std::string sRootDir, std::shared_ptr<spdlog::logger> pLogger);

// ImageSaverThreadPool.h
// 전: 마지막 인자가 std::shared_ptr<CLogger> pLogger
CImageSaverThreadPool(size_t threadCount, const std::string& sRootDir, std::shared_ptr<CThreadSafeQueue<FrameData>> pQueue, std::shared_ptr<spdlog::logger> pLogger);

// GigEUtil.h
// 전: 마지막 인자가 std::shared_ptr<CLogger> pLogger
static void UpdateDeviceIPAddress(IStInterface* pInterface, uint32_t deviceIndex, std::string& sUserDefinedName, std::shared_ptr<spdlog::logger> pLogger);

// NodeMapUtil.h — 시그니처는 그대로이고 약속이 바뀐다. 전에는 예외를 잡아 출력만 했다
// 노드가 없거나 값을 쓸 수 없으면, 설정의 이름과 넣으려던 값과 SDK의 설명을 담은 예외를 내보낸다.
// SDK의 설명만으로는 어느 설정인지 알 수 없다
static void SetEnumeration(GenApi::INodeMap* pInodeMap, const char* pszEnumerationName, const char* pszValueName);
static void SetTriggerMode(GenApi::CNodeMapPtr& pINodeMap, const char* pszTriggerSelector, const char* pszTriggerMode, const char* pszTriggerSource);
```

- `Initialize`는 연결 시도 사이에 `stopToken`을 확인하고(`Stopped`), `timeout`이 지나면 그만둔다(`TimedOut`). 트리거를 설정하지 못한 것을 포함해 실패하면 원인을 결과에 싣는다(`Failed`).
- `StartAcquisition`은 실패하면 원인을 돌려준다.
- `CGigECamera`를 없앨 때는 첫 명령보다 먼저, 답을 기다리는 시간을 0.2초로, 다시 보내는 횟수를 한 번으로 줄인다. `IStDevice::GetLocalIStPort()`의 노드 `LinkCommandTimeout`(µs)과 `LinkCommandRetryCount`이고, 컴퓨터 쪽의 설정이라 카메라에는 남지 않는다. 줄이지 못해도 촬영을 멈추고 연결을 끊는다. SDK의 기본값은 1.01초와 세 번이어서, 케이블이 빠진 카메라를 놓는 데 13초가 걸렸다(실제 카메라, 2026-12-28).
- 트리거의 결함은 가짜 카메라의 `TriggerMode`를 읽기 전용으로 만들어 확인했다. 지금은 `Initialize`가 성공을 돌려준다. `SetEnumeration`과 `SetTriggerMode`가 예외를 내보내면 실패를 돌려주고, 나머지 카메라 테스트도 모두 통과한다.

로그의 규칙:

- 카메라 코드는 받은 로거에 쓴다. 로거는 `nullptr`이 아니어야 한다. `CLogger`의 `Start`와 `Stop`을 부르던 곳은 없어진다.
- 같은 실패를 두 번 남기지 않는다(`logging-principles.md`). 실패를 결과로 돌려주는 함수(`Initialize`, `StartAcquisition`, `gige::FindCameras`, `CCameraConnection`의 함수)는 그 실패를 로거에 남기지 않는다. 받은 쪽이 한 번 남긴다. VisionInspector에서는 유스케이스가 `ILogger`로, `captureConsole`에서는 `CGigEManager`가 남긴다.
- 카메라 코드가 스스로 남기는 것은 돌려줄 곳이 없는 것뿐이다: 연결과 촬영의 진행(Info), 이미지가 없는 버퍼(Warn), SDK 콜백 안에서 난 예외(Error), 소멸자가 부른 `StopAcquisition`의 실패와 소멸자가 줄이지 못한 기다림(Warn), `CImageSaverThreadPool`이 저장하지 못한 이미지(Error), `CGigEManager`가 만들지 못한 촬영 폴더(촬영마다 한 번, Error).
- 장마다 남기는 프레임 정보(`CImageProcess::PrintFrameInfo`)는 Debug다. 되풀이되는 기록은 Debug로 내리라는 규칙 때문이고, 로그 파일에는 Info부터 남는다(데이터 모델 4절).
- `captureConsole`의 로거는 `devices/app/main.cpp`가 만들어 `CGigEManager`에 넘긴다. 표준 출력에 쓰고, SDK의 콜백을 기다리게 하지 않도록 전처럼 다른 스레드가 쓴다. 전처럼 프레임 정보도 보이도록 Debug까지 보여준다.

로거를 거치지 않고 바로 출력하는 17곳(`rg -n 'std::(cout|cerr|wcout)' devices/camera devices/light`에서 `Logger.cpp`를 뺀 것):

| 함수 | 곳 | 정한 것 |
|---|---|---|
| `CNodeMapUtil::SetEnumeration`, `SetTriggerMode` | 2 | 설정의 이름과 값을 더한 예외를 내보낸다. `CGigECamera::Initialize`가 잡아 결과로 바꾼다 |
| `CNodeMapUtil::Save`, `Load` | 6 | 진행을 알리는 출력 4곳은 없애고, 실패는 예외를 그대로 내보낸다. 지금 부르는 곳이 없고, 나중에 부르는 쪽이 처리한다 |
| `CNodeMapUtil::DisplayNodes` | 2 | 그대로 둔다. 노드를 표준 출력에 보여주는 것이 이 함수의 일이고, 한 노드를 읽지 못해도 나머지를 계속 보여준다. 지금 부르는 곳이 없다 |
| `CGigEUtil::UpdateHeartbeatTimeout` | 3 | 출력을 없애고, 실패는 SDK의 예외를 그대로 내보낸다. 지금 부르는 곳이 없다 |
| `CImageProcess::PrintFrameInfo` | 1 | 예외를 그대로 내보낸다. 부르는 `CGigECamera`의 콜백이 잡아 한 번 남긴다 |
| `CImageProcess::SetSavePath` | 1 | 잡는 블록을 없앤다. 경로를 만드는 일뿐이라 잡을 SDK의 예외가 없다 |
| `CLightManager::AddController` (`devices/light/`) | 2 | 그대로 둔다. VisionInspector도 `captureConsole`도 이 클래스를 쓰지 않고, `deviceLight`는 spdlog를 링크하지 않는다. 실제 조명을 붙일 때 정한다 |

`CNodeMapUtil::DisplayNodes`, `Save`, `Load`는 나중에 만들 카메라 제어 프로그램이 쓸 것이라 지우지 않는다.

확인한 것:

- 연결하는 방법은 바꾸지 않는다. IP 주소를 바꾸지 않은 카메라에도 지금 코드가 연결한다. 실제 카메라로 확인했다(2026-12-27): 표의 주소가 컴퓨터와 다른 네트워크인 카메라에서 `CGigEUtil::UpdateDeviceIPAddress`는 주소를 바꾸지 않고 돌아왔고, `GevDeviceForceIPAddress` 노드의 처음 값이 카메라의 지금 주소여서 `ConnectToDevice`가 그 주소로 장치를 찾아 연결했다. 카메라 표에 없는 카메라도 코드에서 같은 길을 탄다(`GigEUtil.cpp:39-56`, `GigECamera.cpp:52-64`). 그래서 명세 5.1의 3과 5.2의 1, 3은 지금의 연결 방법으로 된다.
- 전송 중에 일부가 빠진 이미지는 SDK가 버린다. 두 카메라에서 스트림의 `StreamIncompleteBufferHandlingMode`가 기본값 `Discard`였다(실제 카메라, 2026-12-28). 그래서 카메라 코드는 `IsIncomplete`를 보지 않고, 그런 이미지는 오지 않은 이미지와 같은 알림이 된다(명세 5.3의 6).
- `Initialize`와 `StartAcquisition`의 반환형만 바꾼 사본에서는 다른 코드를 고치지 않고 빌드했고, 테스트 103개가 모두 통과했다(2026-12-27). `if`와 `ASSERT_TRUE`가 `std::expected`를 그대로 받는다. `Initialize`의 새 인자에는 기본값이 있다.
- `CLogger`를 spdlog로 바꾼 사본에서도 테스트 103개가 모두 통과했고, clang-tidy가 지적한 것이 없었다.
- `captureConsole`에서 달라지는 것은 넷이다.
  - 연결을 그만두는 기준. 지금은 1초 간격으로 30번 시도하고(`GigECamera.cpp:56-64`), 바뀐 뒤에는 `timeout`(기본값 30초)이 지나면 그만둔다.
  - 트리거를 설정하지 못한 카메라. 지금은 연결된 것으로 치고, 바뀐 뒤에는 연결에 실패한 것으로 친다.
  - 출력의 모양. 로거가 줄마다 시각과 수준을 붙인다.
  - 저장하는 자리(이슈 #23). 아래에 적었다.

이슈 #23:

- 지금은 촬영을 다시 시작해도 같은 폴더에 `<저장 폴더>/<카메라 이름>/<시리얼 번호>-<프레임 번호>.bmp`로 저장한다(`ImageProcess.cpp:26-39`, `ImageSaverThreadPool.cpp:71`). 다시 시작한 촬영의 프레임 번호가 앞의 것과 같으면 앞서 저장한 이미지를 덮어쓴다.
- 바뀐 뒤에는 `<저장 폴더>/<촬영을 시작한 현지 시각>/<카메라 이름>/<시리얼 번호>-<프레임 번호>.bmp`에 저장한다. 시각은 `2026-12-27_13-03-26` 꼴이고, 같은 이름의 폴더가 있으면 `-2`, `-3`을 붙인다. 한 번의 촬영에서는 모든 카메라가 같은 시각 폴더를 쓴다.
- 시그니처는 바뀌지 않는다. `CGigEManager::StartAll`이 불릴 때마다 시각 폴더를 정해서 만들고, `CImageSaverThreadPool`을 그 폴더로 새로 만든다. `CImageProcess::SetSavePath`는 받은 폴더 아래에 지금처럼 `<카메라 이름>/<시리얼 번호>-<프레임 번호>`를 붙인다.
- 폴더는 이미지를 저장할 때가 아니라 `StartAll`이 만든다. 그래야 한 장도 저장하지 않고 1초 안에 다시 시작해도 이름이 겹치지 않는다.
- 이름을 짓는 규칙은 VisionInspector의 명세 5.4의 2~3과 같지만 코드는 따로 있다(`visionInspector/storage/FileNames`). `devices/`는 `visionInspector/`를 쓸 수 없고, `visionStorage`는 SDK 없이 빌드되어야 해서 `deviceCamera`를 쓸 수 없다.

CMake:

- 최상위 `CMakeLists.txt`: C++23, `CMAKE_EXPORT_COMPILE_COMMANDS`, `enable_testing()`, `cmake/GoogleTest.cmake`, `cmake/Spdlog.cmake`, 옵션 `WITHOUT_CAMERA_SDK`(기본 `OFF`), `devices`와 `visionInspector`의 `add_subdirectory`.
- `cmake/GoogleTest.cmake`: 지금 `devices/CMakeLists.txt:96-102`에 있는 GoogleTest 내려받기를 옮긴 것. 두 `CMakeLists.txt`가 include한다.
- `cmake/Spdlog.cmake`: spdlog 1.17.0을 `FetchContent`로 받는다. GoogleTest처럼 버전과 SHA256을 고정하고 `SYSTEM`으로 받는다. `SPDLOG_USE_STD_FORMAT=ON`으로 두어 fmt 없이 쓴다. 두 `CMakeLists.txt`가 include한다.

## 대안과 트레이드오프

| 정한 것 | 고른 안 | 버린 안과 그 이유 |
|---|---|---|
| 레포 배치 | 루트에 최상위 `CMakeLists.txt`를 두고 `devices`와 `visionInspector`를 나란히 둔다 | **`visionInspector/`가 최상위가 되어 `../devices`를 가져온다**: 최상위가 둘이 되어, 게이트가 레포 전체를 `compile_commands.json` 하나로 검사하지 못한다. **`devices/` 안에 만든다**: 장치를 다루는 코드와 검사 프로그램이 한 프로젝트에 섞인다 |
| SDK가 없을 때의 `devices/` | 조명과 그 테스트는 만들고, 카메라와 `captureConsole`은 건너뛴다 | **아무것도 만들지 않는다**: SDK가 필요 없는 조명의 테스트가 SDK 없는 컴퓨터에서 돌지 않는다. **지금처럼 멈춘다**: 최상위 빌드가 통째로 멈춰 VisionInspector도 빌드되지 않는다 |
| 층을 지키는 방법 | 층마다 CMake 타깃 | **타깃 하나에 디렉터리만 나눈다**: 안쪽 코드가 Qt나 SDK의 헤더를 포함해도 빌드된다. 사람이 리뷰로만 막아야 한다 |
| SDK가 없을 때 | 빌드할 때 정하고, CMake가 조립하는 파일을 고른다 | **실행할 때 카메라 어댑터를 플러그인으로 읽는다**: 한 실행 파일이 양쪽에서 돌지만, 플러그인의 진입점과 놓는 위치와 그 테스트가 더 생긴다. 명세 1.2는 빌드한 실행 파일을 SDK가 없는 컴퓨터로 옮겨 켜는 것을 보장하지 않으므로 필요하지 않다. **약한 링크**: macOS에서만 되는 방법이다. **`#ifdef`**: 분기가 여러 파일에 흩어지고, 매크로를 피하라는 규칙과 어긋난다 |
| 카메라의 차이를 메우는 곳 | `devices/camera`에 SDK 형식이 없는 새 창구(`gige::FindCameras`, `CCameraConnection`)를 두고 `CGigECamera`를 조금 고친다 | **`CGigEManager`를 고친다**: 전부 연결해 저장하는 일과 한 대를 골라 밖으로 내주는 일이 한 클래스에 섞이고, `captureConsole`의 동작을 건드린다. **`visionInspector/camera/`가 SDK와 `CGigECamera`를 직접 쓴다**: SDK를 다루는 순서(시스템이 카메라보다 오래 산다 등)를 두 프로젝트가 따로 알게 되고, 가짜 카메라를 `devices/` 밖으로 내보내야 테스트할 수 있다. **`CGigECamera` 없이 새로 쓴다**: 연결과 콜백 코드가 둘이 된다. 고른 안의 값: `visionInspector/camera/`의 어댑터(지금은 `CGigECameraNetwork`)가 값의 이름만 옮기는 얇은 어댑터가 된다. `devices/`가 `usecase/`의 포트를 알 수 없어서 치르는 값이다 |
| 찍은 이미지의 저장 | `ICaptureStore`가 작업 스레드에서 한 장씩 저장한다 | **`CImageSaverThreadPool`을 쓴다**: 따로 도는 스레드가 저장하므로 어느 장이 실패했는지 돌려받지 못하고(명세 5.3의 8), 저장이 끝난 뒤 다음 장을 찍는 순서(5.3의 3)를 지키려면 기다리는 장치가 더 필요하다. 경로 규칙도 다르다(5.4의 2~3) |
| 조명 | `usecase/`의 `ILight`와 `light/CVirtualLight` | **`ILightController`에 켜기와 끄기를 더한다**: 스트로브 컨트롤러(`CLCP24100SSAdapter`)는 켜 둘 수 없어서 "지원하지 않음"을 돌려주는 구현이 생긴다. `Open(포트, 속도)`와 채널과 밝기처럼 검사의 흐름이 알 필요 없는 것도 따라온다. **`TriggerMs`를 쓴다**: 켜고 기다리고 끄는 것이 한 번의 호출이라 그 사이에 촬영을 넣지 못한다(5.3의 2). 나중에 실제 조명은 `ILight`를 구현하는 어댑터 하나(`CLCP100DC::TurnOn`, `TurnOff`를 부른다)를 더하고 `main.cpp`에서 바꾼다. 1차 버전에서는 만들지 않는다 |
| 조명과 촬영의 기록 | `CLiveCapture`가 네 가지 일을 한 곳에서 남긴다 | **가상 조명이 스스로 남긴다**: 실제 조명으로 바꾸면 기록이 사라지고, 조명과 촬영의 기록이 다른 곳에서 나와 순서를 믿기 어렵다 |
| 유스케이스가 도는 스레드 | 작업 스레드 하나에서 차례로. 카메라 찾기만 따로 | **작업마다 스레드를 새로 만든다**: 목록과 검사 기준과 설정을 잠금으로 지켜야 하고, "한 번에 하나"가 여러 곳의 약속이 된다. **상태를 화면 스레드가 갖고 계산만 다른 스레드에 맡긴다**: 이어서 검사, 다시 검사 같은 흐름이 Qt 층으로 올라와 Qt 없이 테스트하지 못한다. **실시간 캡처를 카메라 찾기 스레드에서 돌린다**: SDK를 한 스레드에서만 부르게 되지만, 실시간 캡처의 목록을 두 스레드가 번갈아 쓰게 된다 |
| 목록의 주인 | `usecase/`의 `CInspectionSession`. 화면은 사본을 갖는다 | **`QAbstractListModel`이 주인이다**: 명세 4.2의 4~5와 4.3의 2의 규칙이 Qt 클래스 안에 들어간다. 고른 안의 값: 한 줄의 값이 두 벌이다. 픽셀이 없으므로 작다 |
| 화면에 이미지를 주는 방법 | 파일에서 그때 읽는 `CImageProvider` | **찍은 `cv::Mat`을 화면에 넘겨 목록이 갖고 있는다**: 장수만큼 메모리가 는다(명세 6.3의 5). **QML의 `Image`가 파일을 직접 읽는다**: 설치된 Qt에는 TIFF를 읽는 플러그인이 없고, 검사와 다른 방법으로 읽게 된다. 고른 안의 값: 방금 찍은 이미지도 디스크에서 다시 읽는다(12MP BMP에 약 6ms) |
| 불량 위치의 표시 | QML이 이미지 위에 그린다 | **`CImageProvider`가 이미지에 그려 넣는다**: 이미지 읽기 스레드가 판정을 알아야 해서 목록을 스레드 사이에 나눠 써야 한다 |
| 안쪽 층의 이미지 형식 | `cv::Mat` | **자체 이미지 형식을 둔다**: 12MP 이미지를 복사하거나, 하는 일 없이 감싸기만 하는 클래스가 생긴다 |
| 두 읽기 사이의 계산 | `CReferenceBuilder::FindParts`가 토큰을 받는 단계로 따로 있다 | **첫 `Add` 안에서 한다**: 300장이면 약 3초가 걸리는데 그동안 취소를 듣지 못한다(명세 3.1의 7). **`Survey`마다 조금씩 한다**: `level`은 히스토그램을 모두 더한 뒤에야 정해진다 |
| 20장보다 적은지를 정하는 곳 | `CReferenceBuilder::Finish` 한 곳 | **`FindParts`에서 미리 끝낸다**: 그때 남은 수는 6절의 6에서 더 줄 수 있어서, 창에 보여주는 "쓸 수 있는 이미지"의 수가 끝낸 자리에 따라 다른 뜻이 된다. 남은 이미지만 다시 읽으므로 아끼는 시간도 거의 없다 |
| 로그 한 줄을 만드는 곳 | `usecase/`의 `LogEvent` 하나. `LogNotice`도 이것을 쓴다 | **남기는 곳마다 글을 직접 잇는다**: 감싸고 바꿔 적는 규칙(데이터 모델 4.2)이 여러 곳에 흩어진다. **`ILogger`가 사건과 값을 따로 받아 어댑터가 잇는다**: 규칙이 spdlog를 아는 쪽에 들어가고, 테스트의 가짜 로거도 같은 규칙을 다시 만들어야 한다 |
| `captureConsole`이 촬영마다 저장할 폴더 | `CGigEManager::StartAll`이 시각 폴더를 정하고 `CImageSaverThreadPool`을 새로 만든다. 시그니처는 그대로다 | **`CImageSaverThreadPool`에 폴더를 바꾸는 함수를 더한다**: 저장하는 스레드가 도는 중에도 부를 수 있는 함수가 생겨, 폴더를 잠금으로 지켜야 한다. **프레임 번호를 이어서 센다**: 이슈 #23이 정한 방향(촬영마다 폴더)과 다르고, 어느 촬영의 이미지인지 이름으로 알 수 없다 |
| 검사 기준 만들기의 계산 | 유스케이스가 파일을 읽어 `CReferenceBuilder`에 넣어 준다 | **`inspection/`이 이미지를 읽는 인터페이스를 받아 스스로 읽는다**: 엔티티 층에 뒤에 파일이 있는 인터페이스가 생기고, 진행과 취소를 계산 안에서 알려야 한다 |
| 알림 | 유스케이스가 `Notice` 값을 정하고 화면이 문구를 붙인다 | **화면이 결과를 보고 어느 알림인지 정한다**: 어느 상황에 무엇을 알릴지가 Qt 층에 들어가 Qt 없이 테스트하지 못한다 |
| 남은 공간 | `ICaptureStore`가 답한다 | **포트를 따로 둔다**: 어느 디스크를 볼지를 유스케이스가 저장 위치에서 다시 알아내야 한다 |
| 정지를 거는 방법 | `CJobThread::Post`가 그 작업의 `std::stop_source`를 돌려주고, 넣은 쪽이 쥔다 | **`CJobThread`에 "지금 도는 작업을 멈춰라"를 둔다**: 「시작」을 누른 직후에는 앞의 짧은 작업이 돌고 있을 수 있어서, 정지가 그 작업에 걸리거나 사라지고 검사는 끝까지 돈다 |
| 끝낼 때 기다리던 작업 | 정지를 걸고 모두 돌린다 | **버린다**: 기다리던 설정 저장이 사라진다(명세 8.1의 2). 정지가 걸린 작업은 바로 돌아오므로 돌려도 늦어지지 않는다 |
| 카메라를 찾는 중에 끄기 | 찾기가 `std::stop_token`을 받아 3초 안에 돌아온다 | **찾기가 끝나기를 기다린다**: 최대 30초 동안 꺼지지 않는다(명세 8.3의 1). **찾기 스레드를 기다리지 않고 끝낸다**: 기다리지 않은 스레드를 남기지 말라는 규칙(`cpp-code-style.md`)과 어긋나고, SDK를 쓰는 도중에 프로그램이 내려간다 |
| 소스 목록 | 디렉터리마다 `CMakeLists.txt`를 두고 `file(GLOB … CONFIGURE_DEPENDS)`로 모은다 | **손으로 적는다**: 파일을 더하는 모든 스텝이 같은 `CMakeLists.txt`를 고치게 되어 동시에 돌 수 없다. 고른 안의 값: 빌드할 때마다 파일 목록을 다시 확인하고, 지운 파일이나 잘못 놓인 파일도 말없이 반영된다 |
| macOS의 실행 파일 | 앱 번들 | **그냥 실행 파일**: 로컬 네트워크 권한 목록에 이 프로그램의 이름이 나오지 않아 명세 6.2의 3의 문구와 맞지 않는다 |
| 로그 라이브러리 | spdlog | **직접 만든 `CLogger`를 고쳐 쓴다**: 수준, 파일, 파일 넘기기를 직접 만들고 테스트해야 한다. `logging-principles.md`는 로그 라이브러리를 쓰라고 한다. **glog**: 2025년에 보관 처리되어 더 고쳐지지 않는다. **quill**: 지연을 극도로 줄이는 용도다. 한 장에 수십 ms가 걸리는 이 프로그램에는 필요 없다 |
| 프로그램의 파일을 두는 곳 | 문서 폴더의 `~/Documents/VisionInspector/` 하나. macOS와 Linux가 같다 | **macOS의 `~/Library`와 Linux의 `XDG_…` 폴더**: Finder에서 숨겨져 있어 사람이 열어 보기 어렵다. 고른 안의 값: macOS가 문서 폴더에 접근해도 되는지 한 번 묻는다. iCloud의 「데스크탑 및 문서 폴더」를 켜면 이 폴더도 함께 올라간다(이 컴퓨터는 꺼져 있다) |
| 로그 파일을 나누는 방법 | 켤 때마다 하나(`<켠 날짜>-<번호>.log`). 크기로 나누지 않고 지우지 않는다 | **크기로 나눈다(`VisionInspector.log`를 10MB마다 넘기고 지난 파일은 4개까지, spdlog의 `rotating_file_sink_mt`)**: 프로그램을 둘 켜면 같은 파일을 함께 쓰고 넘기게 되고, 오래된 기록이 지워진다. 한 장에 약 230바이트라 크기를 막을 까닭도 없다(데이터 모델 4.1). **날짜로 나눈다**: 자정을 넘긴 한 번의 실행이 두 파일로 갈리고, 둘 켰을 때의 문제는 그대로다 |
| 로거를 만드는 곳 | `app/`이 `CLogFile` 하나를 만들어 `ILogger`의 구현과 카메라 어댑터에 넘긴다 | **spdlog의 전역 레지스트리에서 이름으로 찾아 쓴다**: 숨은 전역 상태가 되고, 테스트마다 로거를 바꿔 넣기 어렵다. **검사와 카메라 코드가 로거를 따로 만든다**: 한 파일을 두 로거가 쓰고 넘기게 된다. **`usecase/`가 spdlog를 직접 쓴다**: 안쪽 층이 라이브러리를 알게 된다 |
| 켤 때의 알림을 남기는 곳 | 원인을 아는 곳이 남긴다. 설정은 `CSettingsKeeper::Load`, 검사 기준은 `CReferenceShelf::Load`, 없어진 폴더는 `CStartup`. `CStartup`은 포트 둘을 `StartupPorts`로 묶어 받는다 | **`CStartup`이 넷을 모두 남긴다**: 읽지 못한 원인을 `Load`가 돌려줘야 해서 두 `Load`의 반환형이 커진다. **`CStartup`의 생성자에 로거를 더한다**: 인자가 6개가 되어 상한을 넘는다 |
| 카메라가 실패했을 때의 기록 | 카메라 코드는 원인을 결과로 돌려주고, 받은 쪽이 한 번 남긴다 | **카메라 코드도 남기고 유스케이스도 남긴다**: 로거가 하나이므로 같은 실패가 한 파일에 두 번 남는다 |
| 예상하지 못한 오류를 잡는 곳 | `CJobThread` 한 곳. `Post`가 실패를 알릴 함수를 함께 받는다 | **뷰모델이 넣는 작업마다 잡는다**: 하나라도 빠뜨리면 "검사 중"이 풀리지 않고, 로그를 남기는 코드가 여러 곳에 생긴다. **유스케이스가 잡아 결과로 돌려준다**: 무엇이든 잡는 코드가 안쪽 층에 들어가고, 예상한 실패와 구별되지 않는다 |
| 두 번 읽는 동안의 처리한 수 | 한 번의 읽기를 반으로 세어 0에서 전체 수까지 한 줄로 늘린다 | **두 번째 읽기만 센다**: 첫 번째 읽기 내내 0에 머문다. **읽기마다 0부터 센다**: 수가 줄어든다(명세 3.1의 6) |
| "계산하는 중"을 아는 방법 | 처리한 수가 전체 수와 같아지면 계산하는 중이다. `Run`이 그 값을 알린 뒤에 계산을 시작한다 | **단계를 알리는 콜백을 따로 둔다**: `Run`의 인자가 6개가 되고, 같은 사실을 두 길로 알리게 된다 |
| 정지로 멈춘 폴더 훑기 | `ListFailure`로 `FolderUnreadable`과 `ListStopped`를 가른다 | **정지도 "읽지 못함"으로 돌려준다**: 켜는 중에 끄면 이미지 폴더가 없어진 것으로 보고 저장된 폴더를 지운다 |
| 로거를 거치지 않는 출력 | 함수마다 정한다(「공개 인터페이스」의 `devices/`의 표) | **모두 로거를 받게 한다**: 부르는 곳이 없는 함수 넷과 `deviceLight`까지 spdlog에 묶인다. **모두 그대로 둔다**: 트리거 설정의 실패가 계속 사라진다 |
