<p align="center">
  <img src="docs/images/banner.webp" alt="VisionInspector. 정상 부품만 보고 배워서 불량의 위치까지 짚어 주는, 딥러닝 없는 규칙 기반 외관 검사 프로그램" width="100%">
</p>

<p align="center">
  <a href="#결과"><b>결과</b></a> &nbsp;·&nbsp;
  <a href="#기능"><b>기능</b></a> &nbsp;·&nbsp;
  <a href="#검사-방법"><b>검사 방법</b></a> &nbsp;·&nbsp;
  <a href="#구조"><b>구조</b></a> &nbsp;·&nbsp;
  <a href="#풀어낸-문제"><b>풀어낸 문제</b></a> &nbsp;·&nbsp;
  <a href="#시작하기"><b>시작하기</b></a>
</p>

<br>

정상 부품의 사진 20장이면 검사 기준이 만들어집니다. 그다음부터는 폴더에 있는 이미지든 카메라로 찍은 이미지든 기준과 비교해 **OK**와 **NG**를 가르고, 다른 곳을 테두리와 번호로 짚어 줍니다.

<p align="center">
  <img src="docs/images/demo.webp" alt="실시간 캡처 모드에서 부품을 한 장씩 찍어 판정하고, 불량이 있는 이미지를 골라 위치와 넓이를 보는 화면" width="100%">
</p>
<p align="center"><sub>프로그램의 실제 화면에 창틀을 입혔습니다. 카메라는 가짜이고 부품은 코드로 그린 그림이지만, 판정은 검사 코드가 직접 한 것입니다.</sub></p>

## 결과

<p align="center">
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/stats-dark.svg">
  <img src="docs/images/stats-light.svg" alt="불량 93장 중 92장을 잡음, 정상 22장 중 잘못 본 것 0장, 한 장을 판정하는 데 0.03초, 자동 테스트 1,187개" width="100%">
</picture>
</p>

공개 데이터셋 [MVTec AD](https://www.mvtec.com/research-teaching/datasets/mvtec-ad)의 금속 너트로 쟀습니다. 정상 이미지 220장으로 기준을 만들고, 기준에 쓰지 않은 시험 이미지 115장을 기본 민감도로 판정했습니다. 시간은 Apple M5 Pro에서 쟀습니다.

| 불량의 종류 | 휘어짐 | 변색 | 뒤집힘 | 긁힘 |
|:--|:-:|:-:|:-:|:-:|
| 잡은 수 | 25 / 25 | 22 / 22 | 23 / 23 | 22 / 23 |

<p align="center">
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/sensitivity-dark.svg">
  <img src="docs/images/sensitivity-light.svg" alt="민감도 1에서 10까지의 불량 검출률과 정상 오검출률. 민감도 5에서 92/93과 0/22, 민감도 10에서 93/93과 13/22" width="100%">
</picture>
</p>

> [!NOTE]
> 규칙은 시험 이미지를 보면서 다듬었으니, 처음 보는 이미지에서는 이보다 나쁠 수 있습니다. 정상 이미지만 나눠 교차로 쟀을 때 정상을 불량으로 잘못 본 비율은 약 9%였습니다.

## 기능

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="docs/images/feature-defect.webp" alt="녹이 슨 곳에 빨간 테두리와 번호가 있고, 옆에 NG와 불량마다의 넓이가 적힌 화면" width="100%">
      <br><b>어디가 불량인지 보여줍니다</b><br>
      불량마다 테두리와 번호와 넓이를 보여주고, 정답을 아는 이미지면 맞게 판정했는지도 알려 줍니다.
    </td>
    <td width="50%" valign="top">
      <img src="docs/images/feature-sensitivity.webp" alt="민감도 슬라이더와 다시 검사 단추, 정상 이미지로 만든 검사 기준의 정보" width="100%">
      <br><b>기준은 정상 사진으로, 엄격함은 슬라이더로</b><br>
      정상 사진이 든 폴더를 고르면 기준이 만들어집니다. 민감도를 바꾸면 이미 검사한 이미지를 한 번에 다시 판정합니다.
    </td>
  </tr>
  <tr>
    <td width="50%" valign="top">
      <img src="docs/images/feature-live.webp" alt="카메라를 고르는 도구 모음, 켜진 조명 표시, 찍은 차례로 쌓인 이미지와 판정" width="100%">
      <br><b>카메라로 찍으면서 검사합니다</b><br>
      네트워크의 GigE 카메라를 찾아 한 장씩 찍고, 저장하고, 판정합니다. 고르지 않은 카메라는 건드리지 않습니다.
    </td>
    <td width="50%" valign="top">
      <img src="docs/images/feature-notice.webp" alt="카메라에서 이미지가 오지 않았다는 알림과 다시 시작 단추, 그때까지 찍은 이미지" width="100%">
      <br><b>문제가 생기면 다음 할 일까지 알립니다</b><br>
      케이블이 빠지거나 디스크가 모자라면 멈추고 알립니다. 그때까지 찍은 이미지와 판정은 남습니다.
    </td>
  </tr>
</table>

## 검사 방법

<p align="center">
  <img src="docs/images/steps.webp" alt="검사의 네 단계. 1 부품 찾기, 2 똑바로 놓기, 3 정상과 비교, 4 판정과 위치" width="100%">
</p>

딥러닝 모델 대신, 정상 부품의 자리마다 밝기와 색의 **평균과 퍼짐**을 기억해 두고 비교합니다. 적은 사진으로 시작할 수 있고, 판정한 까닭을 위 그림처럼 보여줄 수 있습니다.

<details>
<summary><b>무엇을 비교하나요?</b></summary>
<br>

| 비교하는 것 | 주로 잡는 것 |
|:--|:--|
| 모양과 밝기 | 휘어짐, 뒤집힘 |
| 초록과 빨강의 비율 | 긁힘, 변색 |
| 초록과 파랑의 비율 | 푸른 변색 |

셋 가운데 하나라도 한계를 넘는 자리가 있으면 NG입니다. 한계는 사람이 정하지 않습니다. 정상 이미지를 다섯 묶음으로 나누고, 한 묶음씩 빼고 만든 기준으로 그 묶음을 재서 정합니다. 계산은 [검사 방법](docs/inspection/inspection-method.md)에 모두 적었습니다.

</details>

## 실제 카메라로 확인한 것

| 확인한 것 | 결과 |
|:--|:--|
| 카메라 두 대(2MP 흑백, 12MP 컬러)로 628장 촬영 | 저장된 파일과 목록의 수가 모두 같음 |
| 한 장을 찍고 저장하는 시간 | 2MP 0.035초, 12MP 0.28초 |
| 찍는 중에 케이블을 뽑음 | 7.4초 만에 멈추고 알림. 다시 꽂으면 이어서 찍음 |
| 고르지 않은 카메라 | 설정과 주소가 그대로 |

부품과 조명 장비가 아직 없어서, 카메라로 찍은 **실제 부품을 판정해 본 것은 아닙니다.** 조명은 켜고 끄는 순서만 기록하는 가상 조명입니다.

## 구조

<p align="center">
  <img src="docs/images/architecture.webp" alt="안쪽의 usecase와 inspection은 Qt도 카메라도 모른다. 바깥의 screen은 usecase를 부르고, storage, light, camera는 usecase가 정한 인터페이스를 구현한다" width="100%">
</p>

판정하는 코드가 화면이나 장비에 기대지 않아서, 카메라 SDK가 없는 컴퓨터에서도 빌드하고 쓸 수 있습니다.

- **테스트 1,187개.** SDK의 인터페이스를 흉내 낸 가짜 카메라로 케이블 빠짐, 응답 없음, 도중의 정지까지 시험합니다.
- **경고 0개.** 컴파일러와 clang-tidy, qmllint를 커밋마다 통과시키고, 메모리와 스레드도 AddressSanitizer와 ThreadSanitizer로 확인합니다.

## 풀어낸 문제

### 18초 → 7.4초

**케이블이 빠진 것을 알리기까지.** 실제 카메라의 케이블을 뽑아 보니, 이미지를 기다리는 5초가 지난 뒤에도 연결을 끊는 데만 13초가 더 걸렸습니다. SDK가 답이 없는 명령을 1초씩 네 번 보내고, 끊을 때 그런 명령이 셋이었기 때문입니다. 연결을 끊을 때만 0.2초씩 두 번으로 줄였습니다.

### 12장 중 3장 → 23장 중 22장

**긁힘을 잡은 수.** 시험 이미지의 절반으로 먼저 재 보니 긁힘을 거의 놓쳤습니다. 색을 그대로 비교해서, 정상 부품끼리의 밝기 차이에 긁힘이 묻혔기 때문입니다. 색 대신 **색의 비율**을 비교하도록 바꾸자 밝기가 달라도 긁힘이 드러났습니다.

### 13초 → 0.1초

**읽지 못하는 파일 2만 장이 쏟아질 때 창이 멈추는 시간.** 이미지마다 화면에 따로 알려서, 단추를 누른 것이 그 뒤에 줄을 섰습니다. 기다리는 결과를 한 번에 모아 보여주게 해서 언제든 누를 수 있습니다.

## 시작하기

macOS와 Homebrew가 필요합니다.

```bash
brew install cmake opencv qtdeclarative
git clone https://github.com/mykirk98/omronCpp.git
cd omronCpp
cmake -S . -B build && cmake --build build
open build/visionInspector/app/VisionInspector.app
```

1. 「검사 기준 만들기」를 누르고, 정상 이미지가 20장 이상 든 폴더를 고릅니다.
2. 「폴더 선택」으로 검사할 이미지 폴더를 고르고 「시작」을 누릅니다.
3. 「결과 저장」을 누르면 이미지마다의 판정이 CSV로 남습니다.

> [!TIP]
> MVTec AD의 [`metal_nut`](https://www.mvtec.com/research-teaching/datasets/mvtec-ad)을 내려받아 `train/good`으로 기준을 만들고 `test`를 검사하면, 위의 결과를 그대로 볼 수 있습니다.

<details>
<summary><b>카메라로 찍으려면</b></summary>
<br>

- Omron Sentech SDK 2.0.1을 설치한 뒤 다시 빌드하면 「실시간 캡처」를 누를 수 있습니다. SDK가 없으면 데이터셋 모드만 있는 프로그램이 됩니다.
- 처음 켤 때 macOS가 로컬 네트워크를 써도 되는지 묻습니다. 허용한 뒤 「다시 찾기」를 누릅니다.
- 찍은 이미지는 `~/Pictures/SentechExperiments/`에 저장됩니다. 디스크에 100GB 이상 남아 있어야 찍습니다.

</details>

<details>
<summary><b>테스트를 돌리려면</b></summary>
<br>

```bash
ctest --test-dir build --output-on-failure
```

데이터셋이 필요한 테스트는 환경 변수 `MVTEC_AD_DIR`에 데이터셋 폴더를 적었을 때만 돕니다.

</details>

## 문서

기획부터 설계까지 결정과 그 까닭을 문서로 남겼습니다.

| 문서 | 담은 것 |
|:--|:--|
| [기획서](docs/inspection/brief.md) | 무엇을 왜 만드는가, 화면과 흐름 |
| [동작 명세](docs/inspection/spec.md) | 정상일 때와 문제가 생겼을 때 프로그램이 하는 일 |
| [검사 방법](docs/inspection/inspection-method.md) | 판정하는 계산과 잰 결과 |
| [데이터 모델](docs/inspection/data-model.md) | 검사 기준, 설정, 결과, 로그 파일의 형식 |
| [아키텍처 설계](docs/inspection/architecture-design.md) | 모듈, 인터페이스, 스레드, 그리고 다른 방법을 고르지 않은 까닭 |

`devices/`에는 카메라 여러 대를 콘솔에서 제어하는 `captureConsole`도 있습니다.

## 출처

검사 성능은 MVTec AD로 쟀습니다. 이 데이터셋은 [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/)이라 비상업 용도로만 쓸 수 있고, 이 레포에는 그 이미지가 없습니다.

> Paul Bergmann, Michael Fauser, David Sattlegger, Carsten Steger. *MVTec AD: A Comprehensive Real-World Dataset for Unsupervised Anomaly Detection.* CVPR 2019.
