# 검사 프로그램 데이터 모델

Status: approved

[동작 명세](spec.md)가 다시 켜도 남아야 한다고 한 것을 어떤 파일에 어떻게 저장하는지 정한다. 같은 프로그램의 카메라 작업 공간이 저장하는 것은 [카메라 작업 공간 데이터 모델](../camera/data-model.md)이 정한다. 데이터베이스는 쓰지 않는다. 촬영한 이미지(명세 5.4)와 결과 CSV(명세 7절)의 위치와 형식은 명세가 정하므로 여기에 다시 적지 않는다.

## 1. 파일

이 프로그램의 파일은 모두 **프로그램 폴더** `~/Documents/VisionInspector/`에 모은다. macOS와 Linux가 같다. 사람이 직접 열어 보고, 통째로 옮기거나 지울 수 있는 자리다.

```
~/Documents/VisionInspector/
├── settings.json          마지막에 쓴 작업 공간과 모드, 이미지 폴더, 카메라, 민감도 (2절)
├── camera-presets.json    저장한 카메라 설정 (카메라 작업 공간 데이터 모델 3절)
├── references/            검사 기준 (3절)
│   ├── dataset.yml.gz
│   └── live.yml.gz
├── results/               결과 CSV (명세 7절)
└── logs/                  로그 (4절)
    ├── 2026-12-27-01.log
    └── 2026-12-27-02.log
```

| 파일 | 언제 쓰는가 |
|---|---|
| `settings.json` | 값이 바뀔 때마다 |
| `camera-presets.json` | 카메라 설정에 이름을 붙여 저장할 때마다 ([카메라 작업 공간 데이터 모델](../camera/data-model.md) 3절) |
| `references/dataset.yml.gz`, `references/live.yml.gz` | 그 모드의 검사 기준을 다 만들었을 때 |
| `logs/<날짜>-<번호>.log` | 실행하는 동안 |

- 폴더가 없으면 만든다.
- 홈 폴더를 알 수 없으면(환경 변수 `HOME`이 없거나 전체 경로가 아님) 둘 곳이 없으므로 창을 띄우지 않고, 까닭을 표준 오류에 쓰고 끝낸다.
- 찍은 이미지는 여기에 두지 않는다. 위치는 `~/Pictures/SentechExperiments/`다(명세 5.4의 2).
- `settings.json`은 이 프로그램이 쓰는 파일이다. VS Code의 설정인 `.vscode/settings.json`과 관계없다.
- 파일이 없으면 그 값이 없는 것이다. 처음 켠 상태이거나 검사 기준을 만들지 않은 상태이고, 오류가 아니다.

### 1.1 쓰는 방법

`settings.json`과 검사 기준은 같은 폴더의 임시 파일에 다 쓴 다음 이름을 바꿔 바꾼다. 쓰다가 실패하거나 프로그램이 꺼져도 전의 파일이 그대로 남는다(명세 3.1의 8, 8.1의 2). 컴퓨터의 전원이 나간 경우까지는 보장하지 않는다. 검사 기준은 이름을 바꾸기 전에 다시 읽어, 쓴 값과 같은지 확인한다. OpenCV는 디스크가 가득 차서 다 쓰지 못한 것을 알려주지 않기 때문이다.

### 1.2 읽지 못하는 경우

- 형식이 깨졌거나, 있어야 할 값이 없거나, 값이 아래 표의 범위를 벗어나거나, `format`이 아는 번호가 아니면 그 파일 전체를 읽지 못한 것으로 본다. 일부만 골라 쓰지 않는다.
- 표에 없는 값이 더 있으면 무시한다.
- 읽지 못한 파일을 지우거나 고치지 않는다. 다음에 같은 파일을 쓸 때 바뀐다.
- 파일 하나를 읽지 못해도 다른 파일은 그대로 쓴다(명세 8.2의 5).

## 2. 설정

`settings.json`은 UTF-8 JSON이다.

| 이름 | 형식 | 값 |
|---|---|---|
| `format` | 정수 | 1 |
| `workspace` | 문자열 | `inspect` 또는 `camera`. 마지막에 쓴 작업 공간. 없으면 `inspect`로 읽는다 ([카메라 작업 공간 데이터 모델](../camera/data-model.md) 2절) |
| `mode` | 문자열 | `dataset` 또는 `live` |
| `dataset_folder` | 문자열 또는 null | 데이터셋 모드의 이미지 폴더의 전체 경로. 고르지 않았으면 null |
| `camera_serial` | 문자열 또는 null | 마지막에 쓴 카메라의 시리얼 번호. 쓴 적이 없으면 null |
| `sensitivity` | 정수 | 1~10 |

```json
{
  "format": 1,
  "workspace": "inspect",
  "mode": "dataset",
  "dataset_folder": "/Users/name/Datasets/mvtec_ad/metal_nut/test",
  "camera_serial": null,
  "sensitivity": 5
}
```

- 카메라는 이름이 아니라 시리얼 번호로 저장한다. 이름은 카메라 표를 고치면 바뀐다.
- `camera_serial`은 사람이 카메라를 고르거나 「시작」을 눌렀을 때만 바뀐다. 프로그램이 골라 둔 카메라는 저장하지 않는다(명세 8.1의 4).
- `dataset_folder`가 가리키는 폴더가 없어진 것은 설정을 읽지 못한 것이 아니다(명세 8.2의 3).

## 3. 검사 기준

파일 하나에 검사 기준 하나를 담는다. OpenCV의 `cv::FileStorage`로 쓴 gzip 압축 YAML이고, 행렬은 base64로 저장해 값이 정확히 그대로 돌아온다. 크기는 약 3MB다. 어느 모드의 것인지는 파일 이름이 정한다.

| 이름 | 형식 | 값 |
|---|---|---|
| `format` | 정수 | 1 |
| `name` | 문자열 | 사람이 적은 이름. 비어 있지 않다. 탭과 줄바꿈이 아닌 제어 문자가 있거나 약 4,000바이트보다 길면 저장하지 못한다 |
| `created_at` | 문자열 | 만든 때. 현지 시각과 시차를 적은 ISO 8601(`2026-12-27T12:40:05+09:00`) |
| `image_count` | 정수 | 만들 때 쓴 정상 이미지 수. 뺀 이미지는 세지 않고, 모양이 다른 정상품으로 따로 둔 이미지는 센다. 20 이상 |
| `image_width`, `image_height` | 정수 | 정상 이미지의 가로와 세로 픽셀 수. 1 이상 |
| `level` | 정수 | 부품과 배경을 나누는 밝기. 0~255 |
| `scale` | 실수 | 원본에서 작업용 그림으로 가는 배율. 0보다 크다 |
| `symmetry` | 정수 | 회전 대칭 수. 1~12 |
| `solid` | 350×350, 8비트 1채널 | 정상 이미지에서 그 자리가 채운 모양에 든 비율. 255가 전부 |
| `open` | 350×350, 8비트 1채널 | 같은 값을 구멍을 채우지 않고 센 것 |
| `mean` | 350×350, 32비트 실수 3채널 | 비교할 값의 평균. 채널은 밝기, 초록/빨강, 초록/파랑 |
| `spread` | 350×350, 32비트 실수 3채널 | 비교할 값의 표준편차. 채널은 `mean`과 같다. 0 이상 |
| `limits` | 실수 3개 | 규칙마다의 한계. 순서는 모양과 밝기, 초록/빨강, 초록/파랑. 0보다 크다 |
| `other_shapes` | 350×350, 32비트 실수 1채널의 목록 | 모양이 다른 정상품의 밝기 지도. 없으면 빈 목록 |

- 값의 뜻과 계산은 [검사 방법](inspection-method.md)에 있다.
- 압축하지 않은 파일은 읽지 못한 것으로 본다. gzip의 검사 합이 없으면 깨진 것을 알 수 없다. `limits`는 `other_shapes` 뒤에 쓴다. 목록이 마지막이면 잘린 파일이 짧은 목록으로 보인다.
- 여기서 계산할 수 있는 것(기준 윤곽의 점, 안쪽, 펼친 모양, hi와 lo, 다른 모양마다의 안쪽과 hi와 lo)은 저장하지 않고 읽을 때 계산한다.
- 원본 정상 이미지나 그 경로를 저장하지 않는다. 폴더를 지워도 검사 기준을 쓸 수 있다(명세 3.2의 3).
- 검사 방법의 고정값이 바뀌어 전에 만든 기준과 맞지 않게 되면 `format`을 올린다. 전의 파일은 읽지 못한 것이 되고, 사람이 다시 만든다.

## 4. 로그

### 4.1 파일

- 프로그램을 켤 때마다 파일 하나를 새로 만든다. 자정을 넘겨도 같은 파일에 쓴다.
- 이름은 `<켠 날짜>-<번호>.log`다. 예: `2026-12-27-01.log`. 날짜는 컴퓨터의 현지 날짜이고, 번호는 날마다 01부터 두 자리로 매긴다(99 다음은 100). 번호가 클수록 새것이다.
- 번호는 그 날짜의 파일 가운데 가장 큰 번호보다 1 큰 수다. 앞의 파일을 지워도 번호가 되돌아가지 않는다.
- 다른 프로그램이 먼저 만든 파일에는 쓰지 않고 다음 번호를 쓴다. 프로그램을 동시에 둘 켜도 파일을 나눠 쓰지 않는다.
- 크기를 제한하지 않는다. 한 장을 찍을 때 남는 네 줄이 약 230바이트라서, 로그가 커지기 전에 찍은 이미지로 디스크가 먼저 찬다(명세 5.4의 6).
- 지난 로그를 프로그램이 지우지 않는다.
- 파일을 만들 수 없어도 프로그램은 켜진다. 이때는 터미널에만 나온다. 디스크가 가득 차서 쓰지 못한 줄은 사라지고, 원인이 터미널에 나온다.

### 4.2 한 줄

- UTF-8 텍스트이고 한 줄이 기록 하나다. `[시각] [수준] 사건 키=값 키=값`의 순서로 적는다. 시각은 1/1000초까지의 현지 시각이고, 수준은 `error`, `warning`, `info` 가운데 하나다.
- 값에 공백, 큰따옴표, `=`, 줄바꿈이 있거나 값이 비어 있으면 큰따옴표로 감싼다. 감싼 값 안의 `\`, `"`, 줄바꿈은 `\\`, `\"`, `\n`으로 적는다. 그래서 기록 하나가 언제나 한 줄이다.
- 원인(`cause`)은 영어로 적는다. 운영체제, OpenCV, 카메라 SDK가 주는 원인이 모두 영어다.
- 수준이 Error, Warn, Info인 것만 남긴다. Debug와 Trace는 남기지 않는다.
- 한 줄마다 바로 파일에 쓴다. 알림이 로그 파일을 보라고 할 때 내용이 이미 있어야 한다(명세 6.2의 3).
- 카메라 코드(`devices/camera/`)가 남기는 것도 같은 파일에 들어간다. 그 내용은 `사건 키=값`이 아니라 문장이다.

```
[2026-12-27 21:17:17.823] [info] app_started camera_sdk=true
[2026-12-27 21:17:31.402] [info] capture_started camera=12MP_2 sensitivity=5 reference=너트
[2026-12-27 21:17:31.655] [info] light_on number=1
[2026-12-27 21:17:31.656] [info] image_requested number=1
[2026-12-27 21:17:36.656] [error] image_not_arrived captured_count=0 cause="No image came within 5000ms."
[2026-12-27 21:17:36.657] [info] light_off number=1
[2026-12-27 21:17:36.702] [info] capture_finished count=0
```

### 4.3 남기는 것

| 때 | 수준 | 사건 |
|---|---|---|
| 켜고 끌 때 | info | `app_started`, `app_stopped` |
| 카메라 찾기가 끝났을 때 | info | `cameras_found` |
| 데이터셋 검사의 시작과 끝 | info | `inspection_started`, `inspection_finished` |
| 다시 검사의 시작과 끝 | info | `reinspection_started`, `reinspection_finished` |
| 촬영 한 번의 시작과 끝 | info | `capture_started`, `capture_finished` |
| 한 장마다 (명세 5.5의 3) | info | `light_on`, `image_requested`, `image_received`, `light_off` |
| 검사 기준을 다 만들었을 때 | info | `reference_created` |
| 결과를 저장했을 때 | info | `results_saved` |
| 알린 문제 (명세 6.2의 3) | 종류가 오류면 error, 알림이면 warning | 알림의 이름을 따른다. 예: `camera_not_connected`, `image_not_arrived` |
| 「검사 기준 만들기」 창의 문제 (명세 6.2의 4) | 다른 폴더를 고르면 되는 것은 warning, 저장하지 못한 것은 error | `too_few_images`와 `image_size_differs`는 warning, `reference_not_saved`는 error |
| 예상하지 못한 오류 (명세 6.2의 6) | error | `unexpected_error` |
| 설정을 저장하지 못했을 때 (명세 8.1의 5) | warning | `settings_not_saved` |
| 읽지 못한 아래 폴더를 건너뛰었을 때 (명세 4.1의 1) | warning | `folders_skipped`. 건너뛴 수, 첫 폴더, 그 까닭 |
| 로그 파일을 만들지 못했을 때 (4.1) | warning | `log_file_not_created`. 파일이 없으므로 표준 오류에 남는다 |
| 카메라 작업 공간의 일 | | [카메라 작업 공간 데이터 모델](../camera/data-model.md) 5절의 표 |

- 시작한 것에는 끝이 있다. 정지하거나 문제가 생겨 멈춰도 끝을 남긴다.
- 문제에는 원인(`cause`)을 함께 남기고, 같은 문제를 두 번 남기지 않는다.
- 데이터셋 검사와 다시 검사는 이미지마다 남기지 않는다. 판정은 결과 CSV에 있다.

## 5. 명세와의 대응

| 명세가 남기라고 한 것 (8.1의 1) | 저장하는 곳 |
|---|---|
| 작업 공간 | `settings.json`의 `workspace` |
| 모드 | `settings.json`의 `mode` |
| 데이터셋 모드의 이미지 폴더 | `settings.json`의 `dataset_folder` |
| 카메라 | `settings.json`의 `camera_serial` |
| 민감도 | `settings.json`의 `sensitivity` |
| 모드마다의 검사 기준 | `references/dataset.yml.gz`, `references/live.yml.gz` |

목록, 판정, 알림은 저장하지 않는다(명세 8.1의 3).
