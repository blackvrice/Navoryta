# Navoryta 아키텍처

Navoryta는 엔진·렌더러·운영체제에 묶이지 않는 C++23 Navigation SDK입니다. 이 문서는 모듈 경계,
데이터 흐름, 스레드 규칙, 결정론 규칙을 정의합니다. 공개 API 목록은 [API.md](API.md), 버전별 범위는
[ROADMAP.md](ROADMAP.md)를 보세요.

## 1. 기존 SDK 규격과의 정렬

기존 SDK(Axiontela 0.1.0, Kinetoryta 0.1.0, Dynamoryta, Cytoryta 등)를 분석한 결과를 그대로 따릅니다.

| 항목 | 공통 규격 | Navoryta |
|---|---|---|
| 언어 | C++23 (`CMAKE_CXX_STANDARD 23`, 확장 끔) | 같음. 요구사항(C++20 이상)을 만족하면서 Axiontela 공개 헤더(`std::expected`)와 호환 |
| 이름공간 | `<sdk>::inline abi_vMAJOR_MINOR` | `navoryta::inline abi_v0_1` (생성 헤더 `navoryta/core/Version.hpp`) |
| 기반 SDK | Axiontela, 잠금 파일(`axiontela.lock.json`) + SHA-256, PACKAGE · SYSTEM · SOURCE 모드 | 같음 (`cmake/AxiontelaDependency.cmake` 공용 파일을 그대로 사용) |
| MSVC 런타임 | `/MD` (Axiontela 패키지와 일치) | 같음 |
| 모듈 그래프 | `cmake/<Sdk>Modules.cmake` 한 곳 + `tools/check_module_deps.cmake` 검사 | 같음 (`cmake/NavorytaModules.cmake`) |
| C ABI | `<sdk>_` 접두사, 불투명 핸들, `struct_size`, 상태 코드, 스레드별 마지막 오류 | 같음 (`navoryta.h`) |
| 패키지 이름 | `<Sdk>-<ver>-<os>-<arch>-<compiler>` | 같음 + Debug/Release 동시 포함 |
| 시험 | doctest (vendored, 시험 전용) | 같음 |

## 2. 모듈 그래프

모듈 표는 `cmake/NavorytaModules.cmake`에만 있습니다. 표의 순서가 위상 순서이며 앞쪽 모듈만 의존할 수 있으므로
순환 의존을 만들 수 없습니다. `ctest -R ModuleDependencies`가 모든 `#include`를 표와 대조합니다.

```
Core ─┬─ Graph ──┐
      ├─ Grid ───┼─ Pathfinding ─┐
      └─ Obstacle┼───────────────┼─ World ─ Query ─ Scheduler ─ Agent ─ CAPI
                 └───────────────┘
```

| 모듈 (CMake 타깃) | 디렉터리 | 의존 | 책임 |
|---|---|---|---|
| `Navoryta::Core` | `core` `math` `geometry` `spatial` | Axiontela (Base, Math, Utility, Random, Time) | 공통 타입, 상태·실패 코드, Handle·SlotMap, Copy-on-Write 청크 배열, 휴리스틱 수식, AABB·선분, 정적 점 버킷 색인 |
| `Navoryta::Graph` | `graph` | Core | 불변 CSR 그래프(2D/3D 노드 좌표), 빌더·검증 |
| `Navoryta::Grid` | `grid` | Core | 2D 정사각 Grid(청크 단위 CoW), 비용·Area·동적 차단 카운트, 좌표 변환 |
| `Navoryta::Pathfinding` | `pathfinding` | Graph, Grid | 탐색 도메인 개념, A* · Weighted A* · Dijkstra, 휴리스틱 선택·검증, 스레드별 Scratch, Grid 직선 검사 |
| `Navoryta::Obstacle` | `obstacle` | Core | 장애물 모양(Circle · Sphere · Box)과 셀·노드 겹침 판정 |
| `Navoryta::World` | `world` | Graph, Grid, Obstacle | Navigation World(레이어 · 장애물 적용 · Revision · 변경 영역 기록), 불변 Snapshot |
| `Navoryta::Query` | `query` | World, Pathfinding | 통합 질의 API(`NavQuery`): 경로 · 최근접 · 무작위 · 검증 · Raycast · 연결 영역 |
| `Navoryta::Scheduler` | `scheduler` | Query | 비동기 Path Request Queue(우선순위 · 예산 · 취소 · 시간 제한 · 결정론적 수거), Axiontela JobSystem 연동 |
| `Navoryta::Agent` | `agent` | Scheduler | Handle 기반 Agent(SoA), 상태 전이, 경로 추종, 변경 영역 기반 선택적 재탐색 |
| `Navoryta::CAPI` | `capi` | Agent (전부, PRIVATE) | C ABI (`navoryta_*`), 공유 라이브러리 `navoryta_c` |
| `Navoryta::Navoryta` | — | 켜진 C++ 모듈 전부 | 편의 타깃 |

요구사항의 나머지 모듈(NavMesh, NavVolume, FlowField, Hierarchy, Steering, Avoidance, Crowd, Traversal,
Streaming, Serialization, Debug, Bindings)은 0.1.0에 **없습니다**. 빈 디렉터리나 동작하지 않는 자리 표시 코드를
두지 않고, 들어갈 위치와 버전만 [ROADMAP.md](ROADMAP.md)에 정해 두었습니다. 해당 `NAVORYTA_ENABLE_*` 옵션을 켜면
구성 단계에서 "아직 구현되지 않음" 오류를 냅니다(조용히 무시하지 않음).

책임 조정 메모:
- Spatial은 0.1.0에서 Core 안의 `spatial/PointGrid`(정적 점 버킷) 하나만 있습니다. 동적 공간 분할(Dynamic AABB Tree 등)은 0.2.0에 별도 모듈로 분리합니다.
- Profiling은 별도 모듈 대신 질의 결과의 통계 필드(탐색 노드 수, 계산 시간, Revision)와 Scheduler·World 통계로 제공합니다.
- Math는 Axiontela Math(`Vec2` · `Vec3`)를 재사용하고 Navigation 전용 수식(휴리스틱 등)만 둡니다. 중복 벡터 타입을 만들지 않습니다.

## 3. 데이터 모델

### 3.1 레이어
`NavWorld`는 여러 **레이어**를 가집니다. 각 레이어는 Grid 하나 또는 Graph 하나입니다.
질의는 항상 레이어 하나를 대상으로 합니다(레이어 간 연결은 Traversal 0.7.0).

- **Grid 레이어**: `GridMap` — 너비×높이 셀, 셀 크기, 원점(`Vec3`), 위쪽 축(`UpAxis::Y` → XZ 평면, `UpAxis::Z` → XY 평면).
  셀마다 정적 비용(`u8`, 0 = 통행 불가), Area(`u8`, 0~63), 동적 차단 카운트(`u16`, 장애물이 더한다),
  그리고 탐색 내부 루프가 한 번에 읽는 유효 비용(차단이면 0) 배열을 둡니다.
- **Graph 레이어**: 불변 `Graph`(CSR: 노드 좌표·Area, 간선 대상·비용·Area) + 노드별 동적 차단 카운트.
  노드 좌표는 3D라서 공중·다층 Waypoint Graph에 그대로 쓸 수 있습니다(3D Graph 탐색).

### 3.2 메모리 배치
- Grid 셀 데이터는 64×64 청크(SoA: 유효 비용 · 정적 비용 · Area · 차단 카운트, 청크당 20 KiB)이고 청크는
  `shared_ptr`로 공유됩니다. `GridMap` 복사는 청크 포인터 배열만 복사합니다(Snapshot 비용 O(청크 수)).
  쓰기는 그 청크를 다른 Snapshot이 공유하고 있을 때만 복제합니다(Copy-on-Write).
- Graph는 CSR(오프셋 · 대상 · 비용 · Area를 각각 연속 배열)이라 이웃 순회가 연속 메모리 읽기입니다.
- 노드별 동적 상태(차단 카운트)는 `CowChunkedArray<u16>`(4096개 단위 청크 CoW)입니다.
- 탐색 Scratch(g · 부모 · 방문 세대 · 힙)는 스레드마다 하나(`thread_local`)이고 **세대 스탬프**로 초기화를
  생략합니다. 같은 스레드의 두 번째 질의부터는 동적 할당이 없습니다(결과 버퍼 재사용 시).

### 3.3 Snapshot과 Revision
- `NavWorld`는 단일 작성자 객체입니다. 편집(셀 변경, 장애물 추가·이동·제거, 노드 활성화)은 즉시 내부 상태에 반영되고
  "변경 있음" 표시와 변경 영역(AABB)을 남깁니다.
- `NavWorld::snapshot()`은 변경이 있으면 Revision을 1 올리고 불변 `WorldSnapshot`을 새로 만들어 돌려줍니다.
  변경이 없으면 같은 Snapshot을 돌려줍니다. 따라서 한 프레임에 장애물 수백 개를 바꿔도 Revision은 한 번만 바뀝니다(일괄 처리).
- `WorldSnapshot`은 `shared_ptr<const ...>`로 여러 스레드가 동시에 읽습니다. 진행 중인 비동기 질의는 자기가 받은
  Snapshot을 끝까지 봅니다. 모든 `PathResult`에는 계산에 쓴 Revision이 들어 있습니다.
- `NavWorld::changesSince(revision)`은 그 이후 바뀐 영역 목록을 돌려줍니다(최근 64개 Revision 보관,
  그보다 오래되면 "전체 변경"으로 답합니다). Agent는 이것으로 자기 남은 경로와 겹치는 경우에만 재검증·재탐색합니다.

### 3.4 장애물
- 모양: Circle(위쪽 축 방향 무한 원기둥), Sphere, Box(AABB). Capsule · Polygon · Convex는 0.4.0.
- 등록 시 각 레이어에서 겹치는 셀(셀 정사각형과 모양의 보수적 겹침) 또는 포함된 노드의 차단 카운트를 1 올리고,
  그 목록을 장애물에 기록합니다. 제거는 기록한 목록만 1 내립니다 — 레이어 전체를 다시 만들지 않습니다.
- 이동·크기 변경 = 이전 적용 해제 + 새 적용. 영향 영역(이전 ∪ 새 AABB)을 변경 영역으로 남깁니다.

## 4. 경로 탐색

- 공통 탐색기 `searchPath<Domain>()`(헤더 템플릿)가 Grid · Graph 도메인을 모두 처리합니다.
- 알고리즘: `AStar`, `WeightedAStar`(w ≥ 1, 비용 ≤ w × 최적), `Dijkstra`(휴리스틱 0).
- 열린 집합 순서: `(f, h, node)` 전순서 — 동점 처리가 힙 구현·스레드와 무관합니다(결정적 Tie Breaking).
- 휴리스틱: Manhattan · Euclidean · Chebyshev · Octile · Zero, `Auto`는 연결성에 맞는 가장 촘촘한 허용(admissible) 휴리스틱
  (4방향 → Manhattan, 8방향 → Octile, Graph → Euclidean 3D). 휴리스틱 배율은 **도달 가능한 최소 단위 비용**
  (Grid: 최소 셀 비용 × 필터가 허용한 Area의 최소 Area 비용, Graph: 간선의 `비용 / 직선 거리` 최솟값)으로 정해
  허용성·일관성을 유지합니다. 사용자가 허용적이지 않은 휴리스틱을 고르면 최적성은 보장되지 않으며 문서에 그렇게 적습니다.
- Grid 이동: 4 · 8방향, 기본은 코너 컷 금지(대각 이동 시 양옆 직교 셀이 모두 통행 가능해야 함).
  간선 비용 = (1 또는 √2) × 셀 크기 × 도착 셀 비용 × Area 비용.
- 제한: 최대 확장 노드 수, 시간 제한(256 확장마다 확인), 취소 플래그(256 확장마다 확인).
  제한에 걸리거나 목표에 닿지 못하면 `allowPartial`일 때 휴리스틱이 가장 작은 노드까지의 부분 경로를 돌려줍니다.
- 후처리: Grid는 선택적으로 직선 검사(Amanatides–Woo, 코너 컷 금지 포함) 기반 String Pulling.

## 5. 스레드 안전 규칙

| 객체 | 규칙 |
|---|---|
| `Graph`, `WorldSnapshot`, `GridMap`(Snapshot 안의 것) | 불변. 여러 스레드가 동시에 읽어도 됨 |
| `NavWorld` | 한 번에 한 스레드만 (편집·`snapshot()`) |
| `NavQuery` | 상수 메서드는 동시에 호출해도 됨 (Snapshot만 읽고 Scratch는 `thread_local`) |
| `PathScheduler` | `submit` · `update` · `cancel` · `take` · `state`는 소유 스레드 한 곳에서. 작업은 Worker에서 Snapshot만 읽음 |
| `AgentSystem` | 한 번에 한 스레드만 |
| C ABI | 위 규칙을 그대로 따름. 마지막 오류 메시지는 스레드별 |

작업 실행기는 Axiontela `JobSystem`을 받아 씁니다. Navoryta는 자체 스레드 풀을 만들지 않습니다
(C ABI 컨텍스트만 사용자가 Worker 수를 지정했을 때 JobSystem을 하나 소유합니다).

## 6. 결정론

- 일반 모드: 비동기 결과는 끝나는 대로 `update()`에서 수거됩니다(완료 순서는 Worker 수에 따라 다를 수 있음).
- 결정론 모드(`SchedulerDesc::mode = SchedulingMode::Deterministic`, 또는 `NAVORYTA_ENABLE_DETERMINISM=ON` 빌드의 기본값):
  `update()`가 진행 중인 작업을 모두 기다린 뒤 결과를 공개하고(제출한 다음 `update()`), 디스패치는
  `(우선순위 내림차순, 제출 순번)` 순서이며 한 번의 `update()`에 `maxInFlight`(와 `maxDispatchPerUpdate`)개까지입니다.
  이 상한은 인라인(Worker 0)에서도 똑같이 적용합니다 → 공개 시점과 결과가 Worker 수(0, 1, N)와 무관합니다.
- 탐색 Tie Breaking `(f, h, node)`, Agent 반복 순서(밀집 배열, 연산 순서로만 결정), 무작위 점 질의는 시드 기반
  (`axiontela::random::CounterRng`).
- 부동소수: GCC/Clang에 `-ffp-contract=off`를 주어 FMA 축약 차이를 막습니다. 플랫폼 간 결과 일치는
  `tests/deterministic`의 고정 해시 시험이 실제로 통과한 플랫폼만 "검증됨"으로 기록합니다
  ([docs/DETERMINISM.md](docs/DETERMINISM.md)).

## 7. 오류 처리

- C++: 외부 입력·사용 오류는 `axiontela::Result<T>`(`std::expected<T, Error>`)로 돌려줍니다. 예외를 던지지 않습니다.
- 경로 질의는 `PathResult::status`(`Success` · `Partial` · `Failed` · `Cancelled`)와 `FailureReason`을 채웁니다.
- C ABI: 모든 진입점이 예외를 잡아 상태 코드로 바꿉니다. 실패 시 출력 인수는 바뀌지 않습니다.

## 8. 외부 SDK 연동 원칙

- 핵심 라이브러리(`include/` · `src/`)는 Axiontela만 포함합니다. 다른 SDK · Sandbox · 그래픽 API 헤더를 포함하면
  `ModuleDependencies` 시험이 실패합니다.
- 다른 SDK 연동은 `integrations/<sdk>/` 어댑터로만 하고 방향은 항상 어댑터 → Navoryta입니다. 0.1.0에는 Axiontela
  (핵심 의존성)만 실제 연동되어 있고, 나머지 연동 계획은 [docs/INTEGRATION.md](docs/INTEGRATION.md)에 있습니다.
- Navoryta는 물리·애니메이션을 하지 않습니다. Agent는 원하는 속도(desired velocity)와 상태를 내고, 위치 적분은
  선택 사항입니다(외부 물리가 위치를 쓰면 `setPosition`으로 알려 줍니다).
