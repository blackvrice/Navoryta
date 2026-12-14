# SDK 연동 · Sandbox 통합 계획

## 1. 의존성 방향

```
Sandbox · 게임 · 서버 ──► integrations/<sdk> 어댑터 ──► Navoryta ──► Axiontela
                                  └──────────────► <sdk>
```

- Navoryta 핵심(`include/` · `src/`)은 Axiontela만 씁니다(`ModuleDependencies` 시험이 강제).
- 어댑터는 `integrations/<sdk>/`에 두고 각자 별도 CMake 타깃(`Navoryta::Integration<Sdk>`)으로, 기본 OFF입니다.
  어댑터끼리 서로 포함하지 않습니다.
- 향후 Game AI SDK는 Navoryta를 쓰는 쪽입니다. Navoryta는 그것을 참조하지 않습니다.

## 2. SDK별 상태

| SDK | 목적 | 상태 (0.1.0) | 계획 |
|---|---|---|---|
| Axiontela | 타입 · 수학 · 무작위 · 시간 · JobSystem | **연동됨** (필수 의존성, 잠금 `axiontela.lock.json`) — `tests/integration/test_axiontela_jobs.cpp` | — |
| Serivexa | Navigation 데이터 직렬화 | 미구현 | 0.8.0 `serialization` 모듈의 형식을 먼저 정하고 Serivexa 어댑터는 그 위에 |
| Thesoryta | 리소스 관리 · 로딩 | 미구현 | 0.7.0 Streaming 타일 로더 콜백을 Thesoryta 자산으로 |
| Cytoryta | ECS Agent | 미구현 | 컴포넌트 ↔ `AgentHandle` 매핑, 시스템 순서 (`PathScheduler::update` → `AgentSystem::update` → 이동 쓰기) |
| Dynamoryta | 물리 장애물 · 이동 | 미구현 | 강체 AABB → `ObstacleDesc`, Agent desired velocity → 캐릭터 컨트롤러 |
| Nexoryta | 서버 상태 동기화 | 미구현 | Deterministic 스케줄러 + Revision 해시 교환 |
| GraphicsSDK · Genesyra | 디버그 렌더링 · 편집 UI | 미구현 | 0.9.0 `debug` 모듈이 선 · 삼각형 목록을 내고 렌더링은 어댑터가 |
| Kinetoryta | 이동 애니메이션 | 미구현 | Agent 속도 · 방향 → 블렌드 스페이스 입력 (Kinetoryta 쪽 어댑터) |
| Semantoryta | 스크립트 API | 미구현 | C ABI 위 바인딩 |
| Nova | 언어 FFI | 요구 사항만 ([bindings/nova](../bindings/nova/README.md)) | 언어의 `foreign` 구현 이후 |

"미구현" 항목은 0.1.0의 완료 조건에 들어 있지 않으며 완료로 표시하지 않습니다.

## 3. 바이너리 패키지 소비

소비자 저장소에 `navoryta.lock.json`(버전 · 플랫폼별 URL · SHA-256)과 패키지의 `lib/cmake/Navoryta/consumer/` 도구를 둡니다.

```cmake
include(cmake/NavorytaDependency.cmake)   # 패키지의 consumer/NavorytaDependency.cmake 사본
navoryta_dependency(LOCKFILE ${CMAKE_SOURCE_DIR}/navoryta.lock.json)  # 내려받기 · SHA-256 검증 · 캐시
target_link_libraries(game PRIVATE Navoryta::Navoryta)
```

패키지에는 Axiontela가 `deps/Axiontela`로 함께 들어 있어 따로 받을 필요가 없습니다.
검증: `cmake -DBUILD_DIR=… -P tools/test_consumer.cmake`(설치 → 독립 프로젝트 `examples/06_package_consumer` 빌드 · 실행).

## 4. Sandbox 통합 계획 (별도 작업)

Navoryta 저장소에는 Sandbox 코드를 넣지 않습니다. 아래는 Sandbox 저장소의 통합 브랜치에서 할 일입니다.

### 4.1 기존 Navigation 코드 (Sandbox `core/path` 분석 결과)

| Sandbox | 내용 | Navoryta 대응 |
|---|---|---|
| `PathGrid` · `PathGridSnapshot` | 청크 Revision을 가진 Grid, 불변 `shared_ptr` Snapshot | `NavWorld` Grid 레이어 · `WorldSnapshot` |
| `Pathfinder` | 8방향 A*, 코너 컷 금지, 정수 비용 10/14, Octile × 최소 비용, `(f, h, seq)` 순서, 부분 경로(최소 h), 최대 확장 4096, 최대 경유점 수 | `NavQuery::findPath` (`allowPartial`, `maxExpansions`) |
| `tileLineClear` | Amanatides–Woo 직선 검사 | `gridLineOfSight` · `smoothPath` |
| `PathfindingService` | 제출 → 수거(제출 순서), 틱당 예산 64, 결정적 | `PathScheduler` (`Deterministic`, `maxDispatchPerUpdate = 64`) |
| `systems/PathSystems.cpp` · `MovementSystem.cpp` | ECS에서 요청 · 경로 추종 | Cytoryta 어댑터 + `AgentSystem` 또는 기존 이동 시스템 유지 |

### 4.2 단계

1. **Adapter**: Sandbox `NavigationAdapter`가 `PathGrid` 편집을 `NavWorld::setCell`로 옮기고 Snapshot을 틱마다 공개.
2. **패키지**: `navoryta.lock.json`으로 버전 고정, SHA-256 검증, `find_package(Navoryta CONFIG)` — 소스 서브모듈 없이.
3. **서버(Headless)**: 같은 Adapter, `SchedulingMode::Deterministic`, Worker 수는 서버 JobSystem과 공유.
4. **ECS**: Cytoryta 어댑터로 Agent 컴포넌트 연결. 물리 장애물은 Dynamoryta 어댑터.
5. **Studio 디버그 렌더링**: 0.9.0 `debug` 모듈 이전에는 Sandbox 쪽에서 경로 점 · 막힌 셀만 그립니다.
6. **회귀 검증**: 같은 지도 · 같은 요청 집합으로 기존 `Pathfinder`와 비용 비교. 기존 정수 비용(10/14)과
   Navoryta float 비용(1/√2)은 단위가 달라 **경로 길이 동일 여부와 비용 비율**로 비교합니다. 동점 경로는 Tie Breaking
   차이로 모양이 다를 수 있으므로 "비용 동일"을 통과 기준으로 둡니다.
7. **성능 · 크기 비교**: 같은 요청 집합의 P50/P95/P99, RTS 대규모 이동(1 000 · 10 000 유닛) 틱 시간, 제거되는 Sandbox 소스 줄 수.

### 4.3 위험

- 기존 최대 확장 4096은 큰 지도에서 부분 경로를 자주 만듭니다. Navoryta 기본은 무제한이므로 Adapter에서 같은 값을 지정해
  동작을 먼저 맞춘 뒤 바꿉니다.
- 기존 서비스는 제출 순서로 수거합니다. `Deterministic` 모드는 "다음 update에 공개"이므로 한 틱 늦을 수 있습니다 —
  게임 로직이 같은 틱 결과를 가정하는지 확인합니다.
