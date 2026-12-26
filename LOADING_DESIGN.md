<!--
Created by Claude Opus 5.6 on 2026-12-26.
-->

# 첫 로딩 단축 설계

> **[측정]** 셰이더 캐시를 비우고 잰 값(Ryzen 7 5800H 16스레드, RTX 3050 Ti Laptop) · **[추정]** 아직 재지 않은 값

상태: 구현 완료. 결과는 12절에 있다.

## 1. 목표

- 셰이더가 바뀐 뒤 첫 실행의 대기 시간을 228초에서 60초 안쪽으로 줄인다.
- 기다리는 동안 창이 멈추지 않고 진행 상황을 보여 준다.
- 화면, 그래픽 옵션, 지형은 그대로 둔다.

두 번째 실행부터는 드라이버의 캐시 덕분에 컴파일이 0.1초로 끝난다. **이 설계는 첫 실행만 줄인다.** 캐시가 있어도 남는 약 12초(재질 굽기, 식생, 시작 위치 탐색)는 다루지 않는다.

## 2. 지금 느린 이유 [측정]

파이프라인 31개를 한 스레드에서 하나씩 만든다. 시간의 약 90 %를 파이프라인 4개가 쓴다.

| 셰이더 | 컴파일 시간 | 비율 |
|---|---|---|
| `gi_update.comp` | 121.3 s | 55 % |
| `water.frag` | 36.8 s | 17 % |
| `volumetric.vert`, `.frag` | 19.5 s | 9 % |
| `terrain.frag` | 19.3 s | 9 % |
| 나머지 27개 | 23.8 s | 11 % |

**가장 큰 셰이더 하나가 절반이 넘으므로, 병렬로만 바꾸면 그 셰이더의 시간보다 빨라질 수 없다.**

드라이버는 함수 호출을 모두 그 자리에 펼쳐서 컴파일한다. `gi_update.comp`를 펼치면 명령이 40만 개이고, 그 66 %가 땅의 높이를 구하는 `rawLand` 18벌이다. 높이 함수를 부르는 곳은 3곳인데, 호수의 수위를 정할 때 이 함수를 중심과 둘레 4곳에서 따로 불러 한 곳마다 6벌씩 들어간다.

## 3. 방법

### 3.1 같은 함수를 여러 번 부르는 곳을 반복문으로 묶는다

`carveWater`에서 두 곳을 바꾼다.

| 계산 | 지금 | 변경 |
|---|---|---|
| 호수 중심과 둘레 4곳의 땅 높이 | `rawLand` 호출 5개 | 5번 도는 반복문, 호출 1개 |
| 강까지 거리의 기울기 | `riverDistance` 호출 4개 | 4번 도는 반복문, 호출 1개 |

드라이버가 다시 펼치지 못하게 `[[dont_unroll]]`을 붙인다. 계산하는 값과 횟수는 같다. C++ 쪽 `Density.hpp`도 같은 모양으로 고쳐 두 코드를 계속 나란히 비교할 수 있게 한다.

### 3.2 파이프라인을 여러 스레드에서 만든다

- 지금은 `Pipeline`의 생성자가 드라이버의 컴파일이 끝날 때까지 기다린다. 이를 작업으로 넘기고 바로 돌아오게 한다.
- 파이프라인을 처음 쓰는 순간(`cmdBindAll`)에 아직 끝나지 않았으면 그때 기다린다. 그래서 **부르는 쪽의 코드를 고치지 않아도 결과가 같다.** `vulkan-helper`를 쓰는 RFF도 그대로 동작한다.
- 디스크립터와 레이아웃은 지금처럼 메인 스레드에서 만든다. 스레드로 가는 일은 `vkCreate*Pipelines` 호출 하나다. 이 함수는 여러 스레드에서 동시에 불러도 된다고 Vulkan이 보장한다.
- 컴파일이 실패하면 예외를 보관했다가 기다리는 쪽에서 다시 던진다.

### 3.3 기다리는 동안 진행 상황을 그린다

병렬로 바꾸면 메인 스레드는 약 10초 만에 첫 프레임에 도달한다. 거기서 그냥 기다리면 수십 초 동안 창이 응답하지 않는다.

모든 파이프라인이 끝날 때까지는 검은 배경에 진행 막대와 "셰이더 준비 중 12 / 31"만 그린다. 막대는 끝난 개수로 표시한다. 큰 셰이더가 마지막에 남으므로 뒤로 갈수록 느려 보인다. 이때 창을 닫으면 이미 시작한 컴파일이 끝난 뒤에 종료한다.

## 4. 시제품 결과 [측정]

파이프라인 31개를 모두 만들 때까지의 시간이다. 프로그램 시작부터 쟀다.

| 구성 | 시간 | GI 셰이더 | 최대 메모리(RAM) |
|---|---|---|---|
| 지금 | 227.9 s | 121.3 s | 4.4 GB |
| 병렬만 (15스레드) | 139.5 s | 138 s | 6.3 GB |
| **병렬 + 반복문** | **44.6 s** | 43.4 s | 2.4 GB |

노이즈의 옥타브 반복까지 `[[dont_unroll]]`로 막아 보았지만 44.1초로 차이가 없어 넣지 않는다. 메모리는 동시에 컴파일하는 셰이더가 작아져 오히려 줄었다.

## 5. 실행 속도 [측정]

반복문으로 묶은 셰이더와 지금 셰이더를 같은 장소에서 비교했다. 시드는 3806370이다.

| 장면 | 지금 | 반복문 |
|---|---|---|
| 시작 위치 | 32.5 ms | 31.8 ms |
| 동굴, 높이 −300 m | 34.7 ms | 33.8 ms |
| 늪 | 86.8 ms | 74.9 ms |
| 열대우림 | 33.5 ms | 32.4 ms |

느려진 곳이 없다. 늪의 차이는 한 번만 잰 값이라 정확한 이득으로 보지 않는다. 밀도 검증의 최대 오차는 0.0015로 같다.

## 6. 스레드 수와 메모리

- 스레드 수는 `논리 코어 수 − 1`과 8 중 작은 값으로 한다. 1초 넘게 걸리는 파이프라인이 11개라서 더 늘려도 거의 빨라지지 않는다 [추정].
- 오래 걸리는 것부터 시작하면 좋지만, 순서는 정하지 않는다. 가장 큰 GI가 스레드를 기다리지 않는지만 구현 뒤에 확인한다.

## 7. 하지 않는 것

| 방법 | 이유 |
|---|---|
| GI 없이 먼저 시작하고 나중에 켜기 | 반복문으로 묶으면 GI(43초)와 물(23초)의 차이가 20초로 줄어 이득이 작다. 켜지는 순간 화면 밝기가 바뀐다 |
| `VkPipelineCache` 파일을 직접 저장 | 드라이버가 이미 디스크 캐시를 만든다. 첫 실행은 빨라지지 않는다 |
| 높이 함수를 텍스처로 미리 계산 | 효과는 더 클 수 있지만 지형 정밀도와 메모리를 다시 설계해야 한다 |

## 8. 위험

| 위험 | 대책 |
|---|---|
| 컴파일 중에 렌더 패스나 셰이더 모듈이 먼저 해제된다 | `Pipeline`의 소멸자가 작업이 끝날 때까지 기다린다. 창 크기나 렌더 배율을 바꿀 때 렌더 패스를 다시 만드는지도 확인한다 |
| 생성 정보가 가리키는 구조체가 먼저 사라진다 | 지금은 함수의 지역 변수다. `Pipeline`이 끝까지 소유하게 바꾼다 |
| 반복문으로 바꾼 뒤 CPU와 GPU의 높이가 어긋난다 | 시작할 때의 밀도 검증과 CPU 시험으로 확인한다 |

## 9. 구현 순서

각 단계 뒤에 빌드와 검증을 한다.

```
1) carveWater를 반복문으로 바꾼다 (GLSL, C++)
2) vulkan-helper의 파이프라인 생성을 작업으로 넘긴다
3) 진행 화면을 넣는다
```

`vulkan-helper`는 원본 저장소(`general/VulkanHelper`)를 고치고, biome-sim의 서브모듈 폴더에도 같은 내용을 반영한다.

## 10. 완료 기준

| 항목 | 기준 |
|---|---|
| 캐시 없이 시작할 때 | 60초 이내 |
| 캐시가 있을 때 | 지금보다 느려지지 않는다 |
| GPU 시간 | 시작 위치, 동굴, 늪, 열대우림에서 1 ms 넘게 늘지 않는다 |
| 정확성 | 밀도 검증과 CPU 시험 통과, Vulkan 검증 계층의 오류 없음 |
| 기다리는 동안 | 창이 응답하고 진행 개수가 올라간다 |
| RFF | 다시 빌드해 정상 실행 |

## 11. 클래스와 메서드 구조

### 11.1 관계

```
Core ── 소유 ── PipelineCompiler          작업 스레드와 대기열
                     ▲ submit()
Pipeline ── 보관 ── 작업의 결과 (shared_future)
  ├─ GraphicsPipeline ── 소유 ── GraphicsPipelineConfiguration
  └─ ComputePipeline  ── 소유 ── VkSpecializationInfo 목록
BiomeSimApp ── 읽음 ── PipelineCompiler::getProgress()
```

`PipelineCompiler`는 `Core`의 마지막 멤버로 둔다. 멤버는 선언의 반대 순서로 사라지므로 스레드가 `LogicalDevice`보다 먼저 끝난다.

### 11.2 새 클래스: `vkh::PipelineCompiler` (vulkan-helper, `core/PipelineCompiler.hpp`)

파이프라인 생성 작업을 여러 스레드에서 돌린다. Vulkan을 모르는 일반 작업 대기열이다.

| 멤버 변수 (private) | 역할 |
|---|---|
| `std::vector<std::thread> workers` | 작업 스레드. 첫 작업이 들어올 때 만든다 |
| `std::deque<std::packaged_task<void()>> tasks` | 아직 시작하지 않은 작업 |
| `std::mutex mutex` | 아래 값과 대기열을 보호 |
| `std::condition_variable changed` | 작업이 들어오거나 끝났음을 알림 |
| `uint32_t submitted, finished` | 맡긴 개수와 끝난 개수 |
| `bool stopping` | 소멸 중인지 |

| 메서드 | 매개변수 → 반환값 | 하는 일 |
|---|---|---|
| 소멸자 | | `cancelPending()` 뒤 스레드가 끝나기를 기다린다 |
| `submit` | `std::function<void()>` → `std::shared_future<void>` | 작업을 대기열에 넣고 바로 돌아온다. 작업이 던진 예외는 future에 담긴다 |
| `getProgress` | → `Progress{finished, submitted}` | 진행 화면에 쓸 개수 |
| `waitIdle` | | 맡긴 작업이 모두 끝날 때까지 기다린다 |
| `cancelPending` | | 시작하지 않은 작업을 버린다. 프로그램을 닫을 때 쓴다 |
| `workerLoop` (private) | | 대기열에서 하나씩 꺼내 실행한다 |

### 11.3 바꾸는 클래스: vulkan-helper

| 클래스 | 멤버 변수 | 메서드 변경 |
|---|---|---|
| `Core` | `PipelineCompiler pipelineCompiler` 추가 | `getPipelineCompiler()` 추가 |
| `Pipeline` | `std::shared_future<void> creation` 추가 | 아래 표 |
| `GraphicsPipeline` | `std::unique_ptr<GraphicsPipelineConfiguration> configuration` 추가 | 생성자가 `configuration`도 받는다. `init()`은 `vkCreateGraphicsPipelines`를 작업으로 맡기고 바로 돌아온다 |
| `ComputePipeline` | `std::vector<VkSpecializationInfo> specializationInfos` 추가 | 생성자가 `specializationInfos`도 받는다. `init()`은 위와 같다 |
| `GraphicsPipelineConfigurator` | | `createPipeline`이 `configuration`을 지역 변수가 아니라 `unique_ptr`로 만들어 넘긴다 |
| `ComputePipelineConfigurator` | | `configure`가 `specializationInfos`를 넘긴다 |
| `RenderPass` | | `cleanup()`이 먼저 `waitIdle()`을 부른다. 컴파일 중인 파이프라인이 이 렌더 패스를 쓰고 있을 수 있다 |
| `Engine` | | `cleanup()`이 셰이더 모듈과 레이아웃을 지우기 전에 `cancelPending()`과 `waitIdle()`을 부른다 |

`Pipeline`의 메서드:

| 메서드 | 매개변수 → 반환값 | 하는 일 |
|---|---|---|
| `waitCreated` (public, 새로 만듦) | | 생성이 끝나기를 기다린다. 실패했으면 그 예외를 다시 던진다 |
| `getPipelineHandle` (변경) | `specializationID` → `VkPipeline` | 먼저 `waitCreated()`를 부른다 |
| `cmdBindAll` (변경) | 그대로 | `pipelines[...]` 대신 `getPipelineHandle(...)`을 쓴다 |
| `cleanup` (변경) | | 작업이 끝나기를 기다린 뒤 핸들을 지운다. 예외는 던지지 않는다 |

`createInfos`는 지금 생성이 끝나면 비운다. 앞으로는 작업이 끝난 스레드에서 `createInfos`와 `configuration`을 함께 비운다. 특수화 데이터는 `Pipeline::specialization`이 이미 소유하고, 정점 형식은 정점 버퍼가 소유한다.

RFF의 `GPC3DFractal`은 `generatePipelineInfo`에서 `pipelineConfiguration`만 채우므로 고치지 않는다.

### 11.4 바꾸는 클래스: biome-sim

| 클래스 | 멤버 변수 | 메서드 | 하는 일 |
|---|---|---|---|
| `BiomeSimApp` | `bool pipelinesReady` | `updateLoading()` → `bool` (새로 만듦) | 진행 개수를 읽는다. 다 끝났으면 `true`를 주고, 아니면 진행 화면만 그린다 |
| | `bool resizePending` | `update()` (변경) | 맨 앞에서 `updateLoading()`을 부르고, 끝나지 않았으면 나머지를 건너뛴다 |
| | | 크기 변경 처리 (변경) | 준비 중이면 바로 다시 만들지 않고 `resizePending`에 적어 두었다가, 준비가 끝나면 한 번 처리한다 |
| | | 소멸자 (변경) | `cancelPending()`을 먼저 부른다 |
| `BiomeRenderer` | `bool loading` | `setLoading(bool)` (새로 만듦) | 진행 화면만 그릴지 정한다 |
| | | `cmdRender` (변경) | `loading`이면 스왑체인 이미지의 레이아웃만 바꾸고 ImGui만 그린다. 3D 패스와 시간 측정은 건너뛴다 |

새 함수 `ui::drawLoadingScreen(finished, total, uiScale)`을 `src/ui/LoadingScreen.hpp/.cpp`에 만든다. 화면을 검게 채우고 진행 막대와 "셰이더 준비 중 12 / 31"을 그린다.

### 11.5 바꾸는 함수: 지형 높이

| 함수 | 파일 | 달라지는 점 |
|---|---|---|
| `carveWater`, `carve_water` | `density.glsl`, `Density.hpp` | 호수 둘레의 땅 높이와 강까지 거리의 기울기를 반복문으로 구한다. 매개변수와 결과는 같다 |

`[[dont_unroll]]`에는 `GL_EXT_control_flow_attributes`가 필요하다. `density.glsl`을 포함하는 셰이더의 맨 위에 이 확장을 추가한다.

### 11.6 시작 순서

```
창과 렌더러 생성      파이프라인 31개를 맡긴다
재질 굽기, 지형 준비   필요한 compute 파이프라인만 기다린다
진행 화면             나머지가 끝날 때까지 반복
첫 프레임
```

## 12. 구현 결과 [측정]

셰이더 캐시를 비우고 2560×1440에서 쟀다.

| 항목 | 이전 | 지금 |
|---|---|---|
| 캐시 없이, 파이프라인이 모두 준비될 때까지 | 228 s | **47 s** (그중 파이프라인만 38 s) |
| 캐시가 있을 때 | 0.1 s | 0.0 s |
| 기다리는 동안 프레임 간격 | 창이 멈춤 | 0.02 s, 진행 개수가 올라감 |

| GPU 시간 | 이전 | 지금 |
|---|---|---|
| 시작 위치 | 33.5 ms | 32.5 ms |
| 동굴 | 35.4 ms | 33.3 ms |
| 늪 | 89.0 ms | 76.1 ms |
| 열대우림 | 34.5 ms | 32.4 ms |

- 밀도 검증 통과(최대 차이 0.0015), CPU 시험 실패 0개.
- RFF는 복사본을 이 `vulkan-helper`로 빌드해 30초 동안 실행했고 오류가 없었다.
- Vulkan 검증 계층을 켠 빌드에서 이 프로젝트 코드의 오류는 0개다.
- 준비 중에 창 크기를 바꾸면 준비가 끝날 때까지 화면이 갱신되지 않는다. 창은 계속 응답하고, 준비가 끝나면 새 크기로 그린다.
- 준비 중에 창을 닫으면 창은 바로 사라진다. 프로세스는 컴파일 중이던 파이프라인이 끝날 때까지 남는다(최대 약 40초). 드라이버에 컴파일을 취소하는 기능이 없다.
- 38초의 대부분은 파이프라인 하나가 쓴다. 더 줄이려면 그 셰이더를 나눠야 한다.
