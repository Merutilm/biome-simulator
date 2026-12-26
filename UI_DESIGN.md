<!--
Created by Claude Opus 5.6 on 2026-12-27.
-->

# UI 설계

상태: 구현됨. 확인 결과는 13절에 있다.

![시안](design/ui-mockup.jpg)

시안은 실제 게임 화면 위에 그린 그림이다. 왼쪽 위부터 해질녘, 한낮, 밤의 시간 탭과 로딩 화면이다.

## 1. 지금 떠 보이는 이유

- 불투명한 남회색 상자가 화면 가운데를 덮는다. 풍경과 이어지는 곳이 없다.
- 파란 강조색이 하루 내내 같다. 노을에서도 숲에서도 화면에 없는 색이다.
- 상자, 버튼, 입력칸이 모두 면으로 채워져 있어 풍경보다 UI가 먼저 보인다.
- 메뉴가 화면을 어둡게 가려서, 시간이나 그래픽을 바꿔도 결과가 잘 안 보인다.

## 2. 원칙

1. **풍경이 배경이다.** UI를 위한 판을 새로 깔지 않고, 풍경을 흐리게 한 자리에 글자를 놓는다.
2. **색은 그 순간의 빛에서 가져온다.** 강조색은 하나만 쓰고, 시각에 따라 바뀐다.
3. **면 대신 선과 여백을 쓴다.** 테두리, 둥근 상자, 그림자는 쓰지 않는다.
4. **바꾸면 바로 보인다.** 화면의 오른쪽 3분의 2는 메뉴가 열려 있어도 선명하다.

## 3. 색

| 이름 | 쓰는 곳 | 값 |
|---|---|---|
| 글자 | 제목, 항목 | `#F4F0E8` |
| 흐린 글자 | 값, 설명 | `#BCB7AE` |
| 선 | 슬라이더 바탕, 지평선 | 글자색 25 % |
| 강조 | 선택, 채워진 선, 확인 버튼 | 아래 표 |

| 시간대 | 강조색 | 판에 섞는 어두운 색 |
|---|---|---|
| 일출 | `#FFC8AA` 살구 | `#2A1C1C` |
| 한낮 | `#FAE2AA` 연한 햇빛 | `#1A1C1E` |
| 해질녘 | `#FFBE7A` 호박 | `#281A12` |
| 밤 | `#B0C8F0` 달빛 | `#0A0E1C` |

- 태양의 높이로 이웃한 두 색을 섞어 부드럽게 바뀐다.
- 성공과 실패를 알리는 색은 시간대와 상관없이 같고, 항상 글자와 함께 쓴다.
- 흰 구름이나 눈밭 위에서도 글자와 배경의 밝기 대비가 4.5:1 이상이 되도록 판의 밝기에 상한을 둔다.

## 4. 글자

글꼴은 이미 들어 있는 Pretendard를 그대로 쓴다. 분위기는 크기 차이로 낸다.

| 용도 | 크기(1080p) | 굵기 |
|---|---|---|
| 시각, 진행률 같은 큰 숫자 | 92 / 64 | Regular |
| 탭, 항목 | 22 | 선택한 것만 SemiBold |
| 값, 설명 | 17~19 | Regular |

## 5. 메뉴 (Esc)

- 화면 왼쪽에 폭 820(1080p)으로 놓인다. 글자는 그중 512를 쓴다. 뒤의 풍경이 흐려지고 어두워지며, 오른쪽 끝은 경계선 없이 풀린다.
- 탭은 위에 가로로 놓고, 선택한 탭 아래에 강조색 선을 긋는다.
- 아래에는 "이어서 하기"와 "종료"를 글자로만 놓는다.
- 여닫을 때 0.2초 동안 서서히 나타나고 사라진다.

| 부품 | 지금 | 변경 |
|---|---|---|
| 슬라이더 | 채워진 칸 | 가는 선과 작은 점. 값은 항목 이름 오른쪽 끝에 |
| 체크박스 | 네모 칸 | 스위치 |
| 버튼 | 채워진 둥근 칸 | 글자. 마우스를 올리면 밑줄 |
| 라디오 버튼 | 동그라미 | 나란히 놓은 글자. 선택한 것에 밑줄 |

선은 가늘지만 누를 수 있는 높이는 32 이상으로 둔다.

### 탭별 내용

- **시간:** 큰 시각 아래에 하루 동안의 태양 높이 곡선을 그린다. 곡선 위의 해(밤에는 달)를 끌어 시각을 바꾼다. "일출", "정오", "일몰", "밤"을 누르면 그 시각으로 간다. 달의 위상은 여덟 개의 달 모양에서 고르고, 줄을 따라 끌면 그 사이 값도 된다.
- **월드:** 날씨, 시드, 새 월드 만들기. 삼각형 수와 검증 결과는 F3 화면에 이미 있으므로 뺀다. 개발용인 나무 라인업은 F3가 켜져 있을 때만 보인다.
- **이동:** 장소 이름을 두 줄로 나열한다. 이름 앞에 그 바이옴의 땅색 점을 찍는다.
- **그래픽:** 항목이 25개쯤 되어 한 번에 보기 어렵다. "화면", "빛", "카메라", "성능" 네 묶음으로 나누고 묶음마다 소제목을 둔다. 스크롤된다.
- **조작:** 감도, 이동 속도, 키 안내.

지금 있는 설정은 모두 남긴다.

## 6. 로딩 화면

- 어두운 새벽 하늘과 지평선을 그린다. 지평선 위의 해가 진행률만큼 오른쪽으로 움직이고, 하늘이 점점 밝아진다.
- 아래 왼쪽에 진행률(%), 오른쪽에 지금 하는 단계와 개수를 보여 준다.
- 끝나면 0.6초 동안 풍경으로 넘어간다.
- 네 단계가 모두 보이던 목록은 뺀다. 동시에 진행되는 단계가 있으면 덜 끝난 첫 단계를 보여 준다.

## 7. 지도 (M)

- 글자 뒤의 어두운 상자를 없애고, 화면 아래쪽을 서서히 어둡게 해서 글자를 읽히게 한다.
- 커서가 가리키는 바이옴 이름을 크게, 높이와 좌표를 그 아래에 작게 쓴다.
- 현재 위치 화살표와 축척 막대를 강조색으로 바꾼다.

## 8. F3 화면

개발용이므로 내용은 그대로 두고 글자색과 배경색만 맞춘다. 메뉴가 왼쪽에 놓이므로, 겹치지 않게 왼쪽 위에서 오른쪽 위로 옮긴다.

## 9. 흐린 배경을 만드는 방법

블룸을 만들 때 이미 화면을 여러 단계로 흐리게 줄여 둔다. 그중 1/8 크기 그림을 `present.frag`가 읽어, 메뉴가 놓인 쪽에서만 원래 화면과 섞는다.

- 새로 그리는 단계가 없어 비용은 거의 없다[추정].
- ImGui는 그 위에 글자와 선만 그린다.
- 지도와 로딩 화면은 자체 배경이 있으므로 이 방법을 쓰지 않는다.

## 10. 바뀌는 파일

| 파일 | 변경 |
|---|---|
| `src/ui/UiTheme` | 고정 색을 시간대에 따라 계산하는 색으로 바꾼다 |
| `src/ui/UiWidgets` (새 파일) | 가는 슬라이더, 스위치, 글자 버튼, 밑줄 선택, 태양 곡선, 달 모양 |
| `src/ui/OptionsMenu`, `LoadingScreen`, `MapScreen` | 새 부품으로 다시 배치한다 |
| `shaders/src/present.frag`와 그 파이프라인 | 메뉴 쪽 배경을 흐리게 한다 |
| `src/terrain/Climate.hpp` | 바이옴별 표시 색 표를 더한다 |
| `src/app/BiomeRenderer`, `src/vulkan/ScenePipelines` | 판의 색과 폭을 셰이더에 넘긴다 |
| `src/app/BiomeSimApp` | 시간대 색과 여닫는 정도를 정한다 |

## 11. 하지 않는 것

- 새 글꼴은 넣지 않는다.
- 체력, 나침반처럼 평소에 떠 있는 표시는 만들지 않는다. 메뉴를 닫으면 풍경만 남는다.

## 12. 클래스와 메서드 구조

### 12.1 관계

```
BiomeSimApp ── UiContext { UiFonts, Theme, scale }
   │              ├─> OptionsMenu ──┐
   │              ├─> LoadingScreen ├─> UiWidgets ─> ImGui
   │              ├─> MapScreen ────┘
   │              └─> drawDebugOverlay
   └── PostSettings::panel ─> BiomeRenderer ─> FrameData ─> present.frag (흐린 배경)
```

흐린 배경은 셰이더가, 글자와 선은 ImGui가 그린다. 둘은 같은 `Theme`, 같은 폭, 같은 `menuOpacity`를 쓰므로 어긋나지 않는다.

### 12.2 `ui/UiTheme`

`Palette`의 고정 색을 없애고 아래 구조체로 바꾼다.

| 구조체 | 멤버 | 역할 |
|---|---|---|
| `Theme` | `ImVec4 accent`, `ImVec4 shade` | 시각에 따라 바뀌는 두 색 |
| `UiContext` | `UiFonts fonts`, `Theme theme`, `float scale` | 모든 UI 함수가 받는 공통 값. 지금의 `fonts`, `uiScale` 매개변수 둘을 대신한다 |

바뀌지 않는 색(`TEXT`, `TEXT_DIM`, `LINE`, `OK`, `BAD`)은 `Palette`에 남긴다. `FontSize`에는 `CLOCK` 92, `NUMBER` 64, `ITEM` 22를 더한다.

| 함수 | 매개변수 → 반환값 | 하는 일 |
|---|---|---|
| `loadFonts` | 없음 → `UiFonts` | 지금의 `setupUi`에서 글꼴 읽기만 남긴 것. 시작할 때 한 번 부른다 |
| `applyStyle` | `const UiContext &` → 없음 | `setupUi`의 나머지. 간격과 ImGui 색을 정한다. 매 프레임 불러 색과 크기가 바로 따라온다 |
| `themeAt` | `float sunHeight, bool morning` → `Theme` | 태양 높이로 밤, 낮은 해(일출 또는 해질녘), 한낮의 색 가운데 이웃한 둘을 섞는다 |

지금은 `uiScale`을 시작할 때 한 번만 정해서, 창 크기를 바꿔도 UI 크기가 그대로다. `applyStyle`이 매 프레임 적용되므로 이 문제도 함께 풀린다.

### 12.3 `ui/UiWidgets` (새 파일)

상태가 없는 함수들이다. 모두 첫 매개변수로 `const UiContext &`를 받으므로 표에서는 뺐다.

| 함수 | 매개변수 → 반환값 | 하는 일 |
|---|---|---|
| `slider` | `label, float &value, min, max, format, SliderOptions` → `bool` 바뀜 | 이름과 값, 그 아래 가는 선과 점. `ImGui::SliderFloat`를 투명하게 쓰고 그 위에 그리므로, 로그 눈금과 Ctrl+클릭 입력이 그대로 된다 |
| `toggle` | `label, bool &value` → `bool` 바뀜 | 이름과 스위치 |
| `textButton` | `label, bool accent` → `bool` 눌림 | 글자 버튼. 마우스를 올리면 밑줄 |
| `choice` | `label, std::span<const char *const> names, int &index` → `bool` 바뀜 | 나란히 놓은 글자에서 하나를 고른다. 탭도 이것으로 그린다 |
| `valueRow` | `label, const char *value` → 없음 | 이름과 읽기 전용 값 |
| `heading` | `text` → 없음 | 소제목. `OptionsMenu.cpp`의 `sectionTitle`을 옮긴 것 |
| `hint` | `text` → 없음 | 작은 설명. `OptionsMenu.cpp`에서 옮긴 것 |
| `sunCurve` | `float &hour` → `bool` 바뀜 | 태양 높이 곡선. 해나 달을 끌거나 시각 이름을 누른다 |
| `moonPicker` | `float &moonAge` → `bool` 바뀜 | 여덟 개의 달 모양. 누르면 그 위상, 끌면 사이 값 |
| `glow` | `ImDrawList &, ImVec2 centre, ImVec2 radius, ImVec4 color` → 없음 | 가장자리로 갈수록 투명해지는 타원. 해의 빛 번짐과 로딩 화면의 하늘에 쓴다 |

`SliderOptions`의 멤버는 `bool logarithmic`과 `const char *zeroText`(값이 0일 때 보일 글자, 예: "끔")다.

`OptionsMenu.cpp`의 `rowLabel`, `sectionTitle`, `hint`, `accentButton`, `navItem`은 위 함수로 대체되어 사라진다.

`choice`의 글자는 항상 굵은 글자의 폭을 차지하므로, 선택이 바뀌어도 자리가 움직이지 않는다.

### 12.4 `ui/OptionsMenu`

| 이름 | 달라지는 점 |
|---|---|
| `PANEL_WIDTH`, `PANEL_FADE` (새 상수) | 판의 폭 820, 끝이 풀리는 폭 260. `BiomeSimApp`이 셰이더에 넘길 때도 쓴다 |
| `MenuStatus` | `triangles`, `validationPassed`를 빼고 `bool debug`를 더한다. 나무 라인업을 보일지 정한다 |
| `MenuActions` | 그대로 |
| `renderScalePercent` (멤버) | 그대로. 배율은 마우스를 놓을 때만 적용된다 |
| `draw` | `(settings, const UiContext &, status, float opacity)`. 화면을 어둡게 덮던 사각형을 없애고 왼쪽에 배치한다. 닫히는 동안에는 입력을 받지 않는다 |
| `selectTab` | 그대로 |
| `drawTime` | 큰 시각, `sunCurve`, `moonPicker`로 바꾼다 |
| `drawWorld` | 삼각형 수와 검증 결과를 뺀다 |
| `drawTeleport` | 버튼 격자를 두 줄 목록으로 바꾸고 색 점을 찍는다 |
| `drawGraphics` | 아래 네 함수를 차례로 부른다 |
| `drawControls` | 새 부품으로 바꾼다 |

`drawGraphics`가 나뉘는 함수(모두 private). `drawPerformance`를 빼면 `Graphics &`만 바꾼다.

| 함수 | 항목 |
|---|---|
| `drawPicture` | 자동 노출, 노출 보정, 색 보정, 블룸, 몽환적인 빛, 태양 눈부심, 렌즈 플레어 |
| `drawLight` | 머리등, 그림자, 간접광, 접촉 그림자, 수면 반사, 빛줄기, 구름 |
| `drawLens` | 피사계 심도, 모션 블러, 비네팅, 필름 그레인 |
| `drawPerformance` | 업스케일러, DLSS 모드 또는 해상도 배율, 내부 해상도, 안티앨리어싱, 시야 거리, 원거리 나무, 떠다니는 입자. `MenuActions`도 바꾼다 |

`drawDebugOverlay`는 `const UiContext &`를 받고 오른쪽 위에 그린다.

### 12.5 `ui/LoadingScreen`

| 함수 | 달라지는 점 |
|---|---|
| `loadingFraction` | 그대로 |
| `currentStage` (새 함수) | `std::span<const LoadingStage>` → `const LoadingStage &`. 덜 끝난 첫 단계. 모두 끝났으면 마지막 단계 |
| `drawLoadingScreen` | `(fraction, stages, const UiContext &, float opacity)`. 새벽 하늘, 지평선, 해, 진행률을 그린다. `opacity`가 1보다 작으면 뒤의 풍경이 비친다 |

### 12.6 `ui/MapScreen`

`MapStatus`, `MapActions`는 그대로다. `drawMapScreen`은 `const UiContext &`를 받는다. 내부 함수 `label`은 어두운 상자 없이 글자만 그리고, 아래쪽을 어둡게 하는 일은 `drawMapScreen`이 한 번에 한다. `scaleBar`와 `cameraArrow`는 강조색을 쓴다.

### 12.7 `terrain/Climate.hpp`

`BIOME_COLORS`: 바이옴마다 색 하나(`std::array<glm::vec3, COUNT>`). 이동 탭의 점에 쓴다. 땅색 계산은 셰이더에만 있고 습도와 무늬에 따라 변하므로, 지도에서 보이는 대표색을 표로 적는다.

### 12.8 흐린 배경: `PostSettings`, `FrameData`, `GPCPresent`, `present.frag`

| 이름 | 달라지는 점 |
|---|---|
| `PanelSettings` (새 구조체, `PostSettings::panel`) | `glm::vec3 shade`, `float opacity`, `float width`, `float fade`. 폭은 화면 폭에 대한 비율이다 |
| `FrameData` | `reserved[3]` 가운데 둘을 `panelShade`(rgb 색, a 진하기)와 `panelShape`(x 폭, y 풀리는 폭)로 쓴다. 크기 256바이트는 그대로다 |
| `GPCPresent` | 샘플러 하나를 더한다(binding 3, `MF_BLOOM_UP_1 + 2`, 1/8 크기). 노출과 프레임 버퍼는 4, 5로 옮긴다. 입력 목록이 두 함수에 따로 적혀 있는 것을 상수 하나로 합친다 |
| `present.frag`의 `frosted` (새 함수) | `vec3 ldr, vec2 uv` → `vec3`. 판 안에서 흐린 화면에 같은 노출과 톤 곡선을 적용하고, 어두운 색을 섞고, 밝기를 상한(0.28)으로 눌러 원래 화면과 섞는다. 판 밖에서는 그대로 돌려준다 |

블룸을 꺼도 흐린 그림은 계속 만들어지므로(세기만 0이 된다) 판은 항상 나온다.

### 12.9 `app/BiomeSimApp`

| 이름 | 달라지는 점 |
|---|---|
| `fonts`, `uiScale` → `ui::UiContext uiContext` | 멤버 둘을 하나로 합친다 |
| `float menuOpacity` (새 멤버) | 0 닫힘, 1 열림. 0.2초에 걸쳐 바뀐다 |
| `float loadingOpacity` (새 멤버) | 로딩 중에는 1, 끝나면 0.6초에 걸쳐 0이 된다 |
| `updateUi(float dt)` (새 메서드, private) | 창 높이로 `scale`을, 태양으로 `theme`을, 두 진하기를 정하고 `applyStyle`을 부른다. `update()`의 처음에 불리므로 로딩 중에도 동작한다 |
| `renderImGui` | 로딩 화면을 `loadingOpacity > 0`인 동안, 메뉴를 `menuOpacity > 0`인 동안 그린다 |
| `update` | `post.panel`을 채운다 |

조작은 지금처럼 `menuOpen`과 `loading`을 따르므로, 사라지는 동안에도 바로 움직일 수 있다.

## 13. 확인 결과 (2026-12-27)

| 확인한 것 | 결과 |
|---|---|
| 다섯 탭, 일출·한낮·해질녘·밤 | 시안과 같다. 강조색이 시간대를 따라간다 |
| 한낮의 설원에서 흐린 글자의 대비 | 가장 밝은 자리에서 5.0:1 |
| 1280×720, 1920×1080, 2560×1440 | 창 크기를 바꾸면 UI도 같은 비율로 바뀌고, 잘리는 글자가 없다 |
| 부품에 마우스 입력을 넣은 시험 | 슬라이더, 로그 눈금, 비활성, 스위치, 선택, 글자 버튼, 태양과 달 끌기 모두 통과 |
| 메뉴를 열었을 때의 GPU 시간 | 합성 단계가 0.1 ms쯤 늘고 UI 단계는 0.1 ms 미만이다(다른 프로그램이 GPU를 쓰는 상태에서 잰 값) |
| Vulkan 검증 | 측정용 코드에서 나는 것 외에 없다 |
