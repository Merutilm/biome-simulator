# Texts of biome-sim in Korean (Fluent syntax: id = text, { $name } is filled in by the program).
# The ids are those of src/localization/TextKey.hpp in lower case with hyphens.

# tabs and buttons of the options menu
tab-time = 시간
tab-world = 월드
tab-graphics = 그래픽
tab-controls = 조작·소리
tab-teleport = 이동
menu-resume = 이어서 하기
menu-quit = 종료

# values: a number and its unit
value-off = 끔
value-plain = { $value }
value-times = × { $value }
value-ev = { $value } EV
value-percent = { $value } %
value-metres = { $value } m
value-kilometres = { $value } km
value-metres-per-second = { $value } m/s
value-aperture = 조리개 { $value }
value-shutter = 셔터 { $value }

# time
period-deep-night = 깊은 밤
period-dawn = 해뜰녘
period-morning = 아침
period-noon = 한낮
period-afternoon = 늦은 오후
period-dusk = 해질녘
period-night = 밤
time-running = 시간 흐름
time-speed = 배속
time-speed-hint = 배속은 현실 1초당 흐르는 시뮬레이션 시간입니다. × 3600이면 1초에 1시간이 지납니다.
sun-rise = 일출
sun-noon = 정오
sun-set = 일몰
sun-night = 밤
moon-phase = 달의 위상
moon-hint = 삭에는 달이 보이지 않고 달빛도 없습니다. 상현달은 자정 무렵에 지고 하현달은 자정 무렵에 뜹니다.
moon-new = 삭
moon-waxing-crescent = 초승달
moon-first-quarter = 상현달
moon-waxing-gibbous = 차오르는 달
moon-full = 보름달
moon-waning-gibbous = 기우는 달
moon-last-quarter = 하현달
moon-waning-crescent = 그믐달

# world
weather = 날씨
weather-cycle = 지역마다 변함
weather-natural = 소나기만
weather-storm = 폭풍
weather-fog = 계곡 안개
weather-hint = 지역마다 변함: 10분마다 흐림, 비, 폭풍 가운데 하나가 찾아왔다가 갭니다. 추운 곳에서는 눈이 옵니다.
weather-now = 지금
weather-now-value = { $weather }, 파고 { $waves } m
sky-clear = 맑음
sky-cloudy = 흐림
sky-rain = 비
sky-storm = 폭풍
seed = 시드
seed-now = 지금 { $seed }
seed-random = 무작위
seed-regenerate = 이 시드로 새 월드 만들기
seed-hint = 해안과 산이 보이는 곳에서 다시 시작합니다. 만드는 동안 로딩 화면이 나옵니다.
position = 현재 위치
position-value = x { $x } km, z { $z } km
development = 개발
tree-lineup = 나무 라인업
tree-lineup-hint = 근처 평지에 수종 6종 × 변형 4개를 한 줄씩 세우고 카메라를 앞으로 옮깁니다.

# graphics
graphics-picture = 화면
graphics-light = 빛
graphics-lens = 카메라
graphics-performance = 성능
auto-exposure = 자동 노출
auto-exposure-hint = 눈의 동공처럼 밝은 곳에는 빠르게, 어두운 곳에는 천천히 적응합니다.
exposure-compensation = 노출 보정
color-grading = 시네마틱 색 보정
bloom = 블룸 (번짐)
bloom-strength = 블룸 세기
dream-strength = 몽환적인 빛
dream-hint = 해가 낮을 때와 안개 속에서 강해지고 한낮에는 약해집니다.
glare-strength = 태양 눈부심
lens-flare = 렌즈 플레어
headlamp = 머리등 (L)
sun-shadows = 태양 그림자 (레이 트레이싱)
indirect-light = 간접광
indirect-probe-gi = 프로브 GI (레이 트레이싱)
indirect-sky = 하늘빛만
contact-shadows = 접촉 그림자 (AO)
water-reflections = 수면 반사 (레이 트레이싱)
light-shafts = 빛줄기
light-shaft-strength = 빛줄기 세기
clouds = 구름과 구름 그림자
depth-of-field = 피사계 심도
motion-blur = 모션 블러
vignette = 비네팅
film-grain = 필름 그레인
upscaler = 업스케일러
upscaler-taau = TAAU (내장)
upscaler-dlss = DLSS
dlss-mode = DLSS 모드
dlss-quality = 품질
dlss-balanced = 균형
dlss-performance = 성능
render-scale = 해상도 배율
internal-resolution = 내부 해상도
anti-aliasing = 안티앨리어싱 (TAA)
view-distance = 시야 거리 (맑으면 1.5배)
detail-distance = 정밀 지형 거리
far-trees = 먼 나무 (5.4 km까지)
particles = 떠다니는 먼지, 꽃가루, 낙엽
animals = 동물 (포유류, 새, 물고기)
lightning = 폭풍의 번개

# state of DLSS
dlss-not-built = DLSS SDK 없이 빌드됨 (BIOME_SIM_DLSS=OFF)
dlss-not-started = 초기화 전
dlss-no-extension = 장치 확장 없음: { $extension }
dlss-start-failed = NGX 초기화 실패 (드라이버 또는 GPU 미지원)
dlss-parameters-failed = NGX 파라미터 조회 실패
dlss-unsupported = 이 GPU / 드라이버는 DLSS를 지원하지 않음
dlss-ready = 사용 가능
dlss-feature-failed = DLSS 기능 생성 실패

# controls and sound
sound-volume = 소리 크기
mouse-sensitivity = 마우스 감도
move-speed = 이동 속도 (디버그)
walk = 지면 걷기
camera-sway = 걸을 때 카메라 흔들림
bindings = 키 안내
action-move = 이동
action-look = 시점 회전
action-jump = 점프, 상승 (비행)
action-fly = 비행 전환 (디버그)
action-sneak = 천천히 걷기, 하강 (비행)
action-run = 달리기 (1.5배)
action-headlamp = 머리등
action-map = 지도 (동굴 안에서는 동굴 지도)
action-settings = 설정
action-debug = 디버그 정보, 비행, 순간이동
action-type-number = 슬라이더에 숫자 입력
keys-move = W  A  S  D
keys-look = 마우스, 방향키
keys-jump = Space
keys-fly = Space 두 번, F
keys-sneak = Ctrl
keys-run = Shift
keys-headlamp = L
keys-map = M
keys-settings = Esc
keys-debug = F3
keys-type-number = Ctrl + 클릭

# moving to a place
teleport-biomes = 바이옴
teleport-ground = 바다, 물가, 산
teleport-caves = 동굴
teleport-places = 장소
teleport-hint = 현재 위치에서 가장 가까운 곳으로 이동합니다. 극한 고도(8 km 이상)와 최고봉은 1,000 km 넘게 떨어져 있을 수 있습니다.
teleport-failed = 이 시드에서는 가까운 곳에 없습니다.
place-river = 강
place-lake = 호수
place-valley = 계곡
place-waterfall = 폭포
place-volcano = 활화산
place-crater-lake = 분화구 호수
place-ruin = 유적
place-cave-entrance = 동굴 입구
place-mine-entrance = 폐갱도 입구
place-rock-wall = 암벽
place-peak = 최고봉

# surface biomes
biome-ocean = 바다
biome-coast = 해안
biome-rainforest = 열대우림
biome-savanna = 사바나
biome-desert = 사막
biome-temperate-forest = 온대 활엽수림
biome-grassland = 초원
biome-swamp = 습지
biome-coniferous = 침엽수림
biome-tundra = 툰드라
biome-alpine = 고산 암석
biome-snow = 설원
biome-extreme = 극한 고도
biome-autumn = 단풍숲
biome-cherry = 벚꽃숲
biome-badlands = 황무지
biome-bamboo = 대나무숲
biome-lavender = 라벤더 들판
biome-glacier = 빙하
biome-polar-desert = 극지 사막
biome-moss-tundra = 이끼 툰드라
biome-snowy-taiga = 눈 덮인 침엽수림
biome-birch = 자작나무 숲
biome-redwood = 거대 삼나무 숲
biome-temperate-rainforest = 온대 우림
biome-moss-forest = 이끼 숲
biome-flower-meadow = 꽃 초원
biome-heath = 히스 황야
biome-ginkgo = 은행나무 숲
biome-terrace-steppe = 단구 초원
biome-dunes = 모래 언덕 사막
biome-gravel-desert = 자갈 사막
biome-salt-flat = 소금 평원
biome-cactus-desert = 선인장 사막
biome-mediterranean = 지중해 관목지
biome-baobab = 바오밥 평원
biome-red-savanna = 붉은 흙 사바나
biome-dry-forest = 건조 열대림
biome-cloud-forest = 운무림
biome-peat-bog = 이탄 늪
biome-volcanic = 화산 지대
biome-karst = 카르스트 돌기둥
biome-canyon = 협곡
biome-ice-shelf = 빙붕과 유빙
biome-mangrove = 맹그로브
biome-coral-coast = 산호초 해안
biome-black-beach = 검은 모래 해변
biome-reeds = 갈대 습지
biome-oasis = 오아시스
biome-hot-springs = 온천 지대

# cave biomes
cave-dripstone = 종유석 동굴
cave-granite = 화강암 동굴
cave-crystal = 수정 동굴
cave-basalt = 현무암 동굴
cave-lava = 용암 동굴
cave-hall = 거대 공동
cave-mushroom = 거대 버섯 동굴
cave-ice = 얼음 동굴
cave-mine = 폐갱도

# the map
map-travelling = 이동하는 중...
map-help = 끌기: 이동   휠: 확대·축소   C: 구름   V: 동굴 종류   B: 동굴 지도   M: 닫기
map-help-debug = 끌기: 이동   휠: 확대·축소   C: 구름   V: 동굴 종류   B: 동굴 지도   클릭: 순간이동   M: 닫기
map-caves-at-depth = 지하 { $depth } m의 동굴
map-cave-here = 지하 { $depth } m: { $cave }
map-place-on-land = { $weather }     높이 { $height } m     x { $x }, z { $z }
map-place-in-water = { $weather }     수심 { $height } m     x { $x }, z { $z }

# the map of the caves
passages-help = 끌기: 이동   휠: 확대·축소   ↑ ↓ (길게): 높이   B: 지상 지도   M: 닫기
passages-help-debug = 끌기: 이동   휠: 확대·축소   ↑ ↓ (길게): 높이   클릭: 순간이동   B: 지상 지도   M: 닫기
passages-title = 동굴 지도   높이 { $height } m
passages-above = { $height } m 위
passages-same = 같은 높이
passages-below = { $height } m 아래
passages-daylight = 햇빛이 드는 곳
passages-outside = 바깥
passages-rock = 암벽
passages-place = 바닥 높이 { $height } m (지도 기준 { $above } m)     x { $x }, z { $z }

# loading screen
loading-shaders = 셰이더 준비
loading-spawn = 시작 지점 찾기
loading-terrain = 지형 만들기
loading-plants = 나무와 풀 심기

# debug overlay
debug-gpu = GPU  합계 { $time } ms ({ $rate } fps 한도)
debug-stage = { $name } { $time } ms
debug-cpu = CPU  frame { $time } ms
debug-chunks = 청크  LOD { $levels }단계 · 상주 { $resident } (메시 { $meshed }) · 표시 { $visible } · 대기 { $queued }
debug-terrain = 지형  삼각형 { $triangles } · 풀 { $pool }% · 마지막 배치 { $chunks }개 { $time } ms
debug-validation = 검증
debug-validation-passed = 통과
debug-validation-failed = 실패
debug-validation-difference = ·  max |Δd| { $difference }
debug-vram = VRAM  { $used } / { $budget } MiB
debug-position = 위치  { $x }, { $y }, { $z }  ·  { $speed } m/s  ·  { $clock }
stage-culling = TLAS·풀 컬링
stage-gi = GI 프로브
stage-scene = 씬 (래스터·셰이딩)
stage-shafts = 빛줄기·구름
stage-taa = TAA
stage-bloom = 블룸·노출
stage-composite = 합성 (DOF·톤맵)
stage-ui = UI
