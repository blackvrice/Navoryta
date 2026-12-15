# Navoryta 공개 API (0.1.0)

C++ 네임스페이스 `navoryta` (실제 심볼은 인라인 ABI 네임스페이스 `navoryta::abi_v0_1`), 헤더 `include/navoryta/<모듈>/`.
C ABI는 `include/navoryta/capi/navoryta.h` 하나입니다. 설계 배경은 [ARCHITECTURE.md](ARCHITECTURE.md), 호환성 정책은
[docs/ABI_POLICY.md](docs/ABI_POLICY.md)에 있습니다. 여기 적힌 것만 공개 API이고, `src/`의 내용은 언제든 바뀝니다.

## 1. 공통 규칙

- 실패할 수 있는 C++ 함수는 `axiontela::Result<T>`(`std::expected<T, axiontela::Error>`)를 돌려줍니다. 예외를 던지지 않습니다.
- 경로 질의는 오류 대신 `PathResult::status` + `FailureReason`을 채웁니다(경로가 없는 것은 오류가 아닙니다).
- Handle(`LayerHandle` · `ObstacleHandle` · `AgentHandle` · `QueryHandle`)은 `{index, generation}`입니다. 지워진 Handle은
  세대가 달라 거부되며 슬롯을 재사용해도 옛 Handle이 새 객체를 가리키지 않습니다.
- 좌표는 `Vec3`(월드 단위는 사용자가 정함). `NavWorld`의 `UpAxis`(`Y` 기본 · `Z`)가 Grid 평면을 정합니다.
- 스레드 규칙은 [ARCHITECTURE.md §5](ARCHITECTURE.md#5-스레드-안전-규칙).

## 2. 모듈별 공개 타입

| 모듈 / 헤더 | 주요 타입 · 함수 |
|---|---|
| Core `core/Types.hpp` | `NodeId`, `kInvalidNode`, `AreaId`(0‥63), `AreaMask`, `areaBit()`, `Revision`, `UpAxis`, `QueryFilter{includeAreas, areaCost[64]}` |
| Core `core/Status.hpp` | `PathStatus`(Success · Partial · Failed · Cancelled), `FailureReason`(None ‥ Unsupported), 이름 함수 |
| Core `core/SlotMap.hpp` · `core/CowChunkedArray.hpp` | 세대 Handle 저장소, 청크 단위 Copy-on-Write 배열 |
| Core `math/Heuristics.hpp` | `HeuristicKind`(Auto · Zero · Manhattan · Euclidean · Chebyshev · Octile · SquaredEuclidean · Custom), 거리 함수, `heuristicIsAdmissible()` |
| Core `geometry/Aabb.hpp` | `Aabb`, `isFinite`, `distance`, 선분 거리 |
| Core `spatial/PointGrid.hpp` | 정적 점 균일 격자 색인: `nearest`(술어 포함) · `forEachInRadius` · `forEachInAabb` |
| Graph `graph/Graph.hpp` | `GraphBuilder`(addNode · addEdge(비용 < 0 → 거리, 양/단방향, Area) · build), 불변 CSR `Graph` |
| Grid `grid/GridMap.hpp` | `GridDesc`, `CellCoord`, `GridMap`(64×64 청크, 셀 비용 u8(0 = 막힘) · Area · 장애물 차단 수) |
| Pathfinding `pathfinding/*.hpp` | `Algorithm`(AStar · WeightedAStar · Dijkstra), `searchPath<Domain>()`(`TieBreak` — 노드 번호 · 넣은 순서), `GridSearchDomain`, `GraphSearchDomain`, `gridLineOfSight`, `gridRaycast`, `CustomHeuristic` |
| Obstacle `obstacle/Obstacle.hpp` | `ObstacleShape`(Circle · Sphere · Box), `ObstacleDesc`, 겹침 함수 |
| World `world/NavWorld.hpp` | `NavWorld`, `WorldSnapshot`, `LayerSnapshot`, `WorldDesc`, `WorldStats` |
| Query `query/NavQuery.hpp` | `NavQuery`, `PathRequest`, `PathQueryOptions`, `PathResult`, `NearestPoint`, `PathValidation`, `RaycastResult` |
| Scheduler `scheduler/PathScheduler.hpp` | `PathScheduler`, `SchedulerDesc`, `SchedulingMode`, `QueryState`, `SchedulerStats` |
| Agent `agent/AgentSystem.hpp` | `AgentSystem`, `AgentParams`, `RepathPolicy`, `AgentState`(10개), `AgentInfo`, `AgentStats` |
| CAPI `capi/navoryta.h` | `navoryta_*` C 함수 (§6) |

## 3. World

```cpp
NavWorld world({.up = UpAxis::Y, .changeHistory = 64});
LayerHandle grid  = *world.addGridLayer({.width = 512, .height = 512, .cellSize = 0.5f});
LayerHandle graph = *world.addGraphLayer(*builder.build());   // 3D Waypoint Graph
world.setCell(grid, x, y, /*cost*/ 3, /*area*/ 2);            // cost 0 = 막힘
world.fillRect(grid, x, y, w, h, cost, area);                 // 범위 밖은 잘라 낸다
world.setNodeEnabled(graph, node, false);
ObstacleHandle o = *world.addObstacle({.shape = ObstacleShape::Circle, .center = p, .radius = 1.f});
world.moveObstacle(o, p2);  world.updateObstacle(o, desc);  world.removeObstacle(o);
std::shared_ptr<const WorldSnapshot> snap = world.snapshot(); // 바뀐 것이 있으면 Revision + 1
world.changesSince(rev, aabbs);   // rev 이후 바뀐 영역 (기록을 넘었으면 false → 전체를 다시 볼 것)
```

- 편집은 즉시 `NavWorld`의 현재 데이터에 반영되고, `snapshot()`이 불변 Snapshot으로 공개합니다(편집 묶음당 Revision 1).
- 장애물은 `layerMask`(레이어 Handle `index % 64`번째 비트)가 가리키는 레이어에만 적용됩니다. Grid는 덮는 셀을,
  Graph는 덮는 노드를 막고, 지우면 정확히 그만큼 되돌립니다(여러 장애물이 겹쳐도 셀별 계수).

## 4. Query

`NavQuery`는 Snapshot 하나를 붙잡고 질의합니다. 상수 메서드는 여러 스레드에서 동시에 불러도 됩니다.

| 요구 기능 (명세 §17) | 0.1.0 API | 비고 |
|---|---|---|
| `FindPath()` | `findPath(PathRequest[, out][, cancel])` | Grid · Graph |
| `FindPathAsync()` | `PathScheduler::submit` → `update` → `take` | §5 |
| `FindPartialPath()` | `findPartialPath()` = `allowPartial = true` | |
| `FindNearestPoint()` | `findNearestPoint(layer, p, maxDistance, filter)` | |
| `FindRandomPoint()` | `findRandomPoint(layer, seed, filter)` | 시드 결정론 |
| `FindRandomReachablePoint()` | `findRandomReachablePoint(layer, origin, radius, seed, filter, maxNodes)` | |
| `CalculatePathCost()` | `calculatePathCost(layer, nodes, filter, connectivity, cornerCutting)` | 끊긴 경로는 오류 |
| `CalculatePathDistance()` | `NavQuery::calculatePathDistance(points)` | |
| `ValidatePath()` | `validatePath(path, filter, fromPoint, cornerCutting)` | 최신 Snapshot 기준 |
| `SmoothPath()` | `smoothPath(layer, points, filter)` · 옵션 `PathSmoothing::LineOfSight` | Grid |
| `Raycast()` | `raycast(layer, from, to, filter)` | Grid (Graph는 `Unsupported`) |
| `HasLineOfSight()` | `hasLineOfSight(layer, from, to, filter)` | Grid (Graph 레이어는 항상 false — Raycast 미지원) |
| `IsReachable()` | `isReachable(layer, a, b, filter, connectivity)` | |
| `IsWalkable()` | `isWalkable(layer, p, filter)` | |
| `ProjectPoint()` | `projectPoint(layer, p, maxDistance, filter)` | |
| `QueryPolygons()` | `queryNodes(layer, aabb, filter)` | NavMesh 폴리곤은 0.3.0 |
| `QueryNeighbors()` | `AgentSystem::queryNeighbors(p, radius, out, exclude)` | 0.1.0은 선형 탐색 (공간 색인은 0.2.0) |
| `QueryObstacles()` | `queryObstacles(aabb)` | |
| `GetConnectedRegion()` | `getConnectedRegion(layer, p, filter, maxNodes, connectivity)` | |
| `CreateFlowField()` · `SampleFlowField()` | — | 0.6.0 (FlowField 모듈) |
| `CancelQuery()` · `GetQueryStatus()` | `PathScheduler::cancel` · `state` | 동기 질의는 `cancel` 원자 플래그 |

### PathRequest · PathQueryOptions

| 필드 | 기본 | 의미 |
|---|---|---|
| `layer` · `start` · `goal` · `filter` | — | `filter.areaCost[a]`는 ≥ 0, `includeAreas`로 Area 제외 |
| `algorithm` | `AStar` | `WeightedAStar`(heuristicWeight ≥ 1, 비용 ≤ w × 최적) · `Dijkstra` |
| `heuristic` | `Auto` | Auto = 4방향 Manhattan · 8방향 Octile · Graph Euclidean. `Custom`은 `customHeuristic.fn` 필요 |
| `connectivity` · `cornerCutting` | `Eight` · `false` | Grid만 |
| `allowPartial` | `false` | 목표에 못 닿으면 휴리스틱이 가장 작은 노드까지 (`Partial`) |
| `smoothing` | `None` | `LineOfSight`: Grid 직선 검사 String Pulling (`nodes`는 그대로) |
| `snapDistance` | `0` | Grid: 막힌 시작·목표를 이 거리 안의 통행 칸으로 (0 = 안 함). Graph: 가장 가까운 노드 탐색 반경 (0 = 무제한) |
| `maxExpansions` · `timeLimitMilliseconds` | `0` | 0 = 제한 없음. 제한에 걸리면 `ExpansionLimit` · `TimeLimit` |

### PathResult

`status`, `reason`, `points`(경유점), `nodes`(지나는 셀 · 노드), `nodePointOffset`(Graph: 시작 끝점이 앞에 붙음),
`smoothed`, `cost`(노드를 따라간 이동 비용), `distance`(points 길이), `nodesExpanded`, `computeMilliseconds`
(`NAVORYTA_ENABLE_PROFILING=ON`일 때만), `revision`(질의한 Snapshot), `layer`.

## 5. 비동기 질의 (Scheduler)

```cpp
axiontela::JobSystem jobs(4);                       // 엔진이 가진 것을 넘긴다
PathScheduler sched(world, {.jobs = &jobs, .maxInFlight = 64, .maxDispatchPerUpdate = 128,
                            .mode = SchedulingMode::Throughput});
QueryHandle q = sched.submit(request, /*priority*/ 10);
sched.update();                                     // 프레임마다: 결과 수거 + 디스패치
if (auto r = sched.take(q)) { ... }                 // Completed · Cancelled 면 결과를 옮기고 Handle 을 버린다
sched.cancel(q);  sched.release(q);  sched.waitAll();
```

- `jobs == nullptr`(또는 `NAVORYTA_ENABLE_MULTITHREADING=OFF`)면 `update()` 안에서 계산합니다
  (`inlineBudgetMilliseconds` = 프레임 예산, Throughput 모드만).
- `Deterministic` 모드는 결과 공개 시점·순서가 Worker 수와 무관합니다([docs/DETERMINISM.md](docs/DETERMINISM.md)).
- 디스패치된 질의는 그 시점의 Snapshot을 봅니다. 이후 편집은 그 질의에 영향을 주지 않습니다.

## 6. Agent

```cpp
AgentSystem agents(world, sched);
AgentParams p;  p.layer = grid;  p.maxSpeed = 4.f;  p.radius = 0.4f;
AgentHandle a = *agents.addAgent(p, position);
agents.setDestination(a, goal);
agents.update(dt);                                  // sched.update() 다음에
AgentInfo i = *agents.info(a);                       // state, position, velocity, desiredVelocity, path ...
```

- 상태: Idle · RequestingPath · Moving · Waiting · Blocked · Replanning · Arrived · Unreachable · Suspended · Failed.
- 재탐색: World 변경 영역(`changesSince`)이 남은 경로의 경계와 겹치는 Agent만 경로를 검증하고, 막혔을 때만
  재탐색합니다(`RepathPolicy::onWorldChange`). 선택적으로 주기 재탐색(`interval`)과 부분 경로 재시도
  (`retryDelay` · `maxPartialRetries`)가 있습니다.
- 이동은 Arrive 조향 + 가감속·회전 속도 제한까지입니다. 충돌 회피(0.5.0)·물리는 하지 않습니다.
  외부 물리가 위치를 정하면 `integratePosition = false`로 두고 `setPosition`으로 알려 줍니다.

## 7. C ABI

- 불투명 Handle: `navoryta_context` · `navoryta_world` · `navoryta_path`(포인터), 레이어 · 장애물 · Agent · 질의는
  `uint64_t` 식별자(0 = 없음).
- 모든 함수가 `navoryta_result`를 돌려주고 C++ 예외는 경계를 넘지 않습니다. 메시지는 `navoryta_last_error()`(스레드별).
- 구조체는 첫 칸 `struct_size`로 버전을 구분합니다(`*_init()`이 채움). 작은(옛) 구조체는 아는 앞부분만 읽고
  나머지는 기본값, 출력 구조체는 호출자가 준 크기까지만 씁니다.
- 불리언은 `navoryta_bool`(int32), 크기는 고정 폭 정수만 씁니다(`size_t` 없음 — Nova FFI 요구 사항).
- 버전: `navoryta_abi_version()`, `navoryta_check_abi(NAVORYTA_C_ABI_VERSION)`, `navoryta_version_string()`.
- 함수 목록과 의미는 헤더 주석이 기준입니다. 예제: [examples/05_c_abi.c](examples/05_c_abi.c).

## 8. CMake

```cmake
find_package(Navoryta 0.1 CONFIG REQUIRED)            # 선택: COMPONENTS Query Agent CAPI
target_link_libraries(app PRIVATE Navoryta::Navoryta) # 또는 Navoryta::Grid · Navoryta::Query · Navoryta::CAPI ...
```

모듈 타깃: `Navoryta::Core` `Graph` `Grid` `Pathfinding` `Obstacle` `World` `Query` `Scheduler` `Agent` `CAPI`.
빌드 옵션은 [README.md](README.md#빌드-옵션), 패키지 구성은 [docs/PACKAGING.md](docs/PACKAGING.md).
