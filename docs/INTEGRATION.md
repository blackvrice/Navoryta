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

## 4. Sandbox 통합 (1단계 — 격자 A* 탐색)

Navoryta 저장소에는 Sandbox 코드를 넣지 않습니다. 통합은 Sandbox 저장소의 `feature/navoryta-integration` 브랜치
(Sandbox ADR-0300) 에서 합니다.

### 4.1 기존 Navigation 코드 (Sandbox `core/path`)

| Sandbox | 내용 | 1단계 처리 |
|---|---|---|
| `Pathfinder` (A* 루프) | 8방향, 코너 컷 금지, 정수 비용 10/14, Octile × 최소 비용, `(f, h, 넣은 순번)` 순서, 부분 경로(최소 h → 최소 g → 먼저 확장), 최대 확장 수 | **Navoryta `searchPath`로 교체 · 옛 루프 삭제** — Sandbox가 `PathGridSnapshot` 위의 탐색 도메인을 주고 `TieBreak::InsertionOrder` |
| `PathGridSnapshot` | 청크 Revision을 가진 불변 `shared_ptr` 스냅샷 | Sandbox에 남음 (월드 · 세이브 · Job 계약) |
| `tileLineClear` · 경유점 줄이기 | Amanatides–Woo 직선 검사, 최대 경유점 16 | Sandbox에 남음 (`gridLineOfSight`는 `GridMap` 전용이고 모서리 규칙이 다름) |
| `PathfindingService` · `PathSystems` | 제출 → 다음 틱 수거(제출 순서), 틱당 예산 | Sandbox에 남음 (결과 적용 틱이 결정론 계약 — `PathScheduler`의 공개 시점과 다름) |

### 4.2 결과를 바꾸지 않는 이유

- 비용 · 휴리스틱은 정수 그대로 `f32`로 넘깁니다. `g` · `f`가 2^24 미만이면 정수 계산과 같습니다(Sandbox 지도에서 충분).
- `searchPath`의 확장 규칙(목표 확인 → 부분 후보 갱신 → 확장 수 → 한도 확인, 닫힌 노드 재개방 없음, `gNew < g`일 때만 갱신)이
  옛 루프와 같고, 남은 차이 두 가지 — 열린 집합 동점 순서와 부분 후보 동점 — 를 `TieBreak::InsertionOrder`로 맞췄습니다.
- 확인: 옛 `findPath`와 새 `findPath`를 같은 프로세스에서 무작위 지도 15만 2천 질의(크기 1‥200, 비용 1‥255, 벽 0‥45 %,
  확장 한도 0 · 1 · 7 · 20 · 100 · 4096 · 10^6)로 비교 — found · partial · 확장 수 · 경유점 비트가 모두 같음. Sandbox 골든 WorldHash ·
  리플레이 시험은 Sandbox 쪽 기록(ADR-0300).

### 4.3 다음 단계 (측정 뒤, 별도 ADR)

- `PathGridSnapshot` → `NavWorld` Grid 레이어 · `WorldSnapshot` (청크 Copy-on-Write — 큰 월드의 전체 배열 복사 제거).
- 경로 Job → `PathScheduler` (결과 적용 틱 계약을 맞춘 뒤). Agent · 이동은 ECS(Cytoryta) 어댑터 설계가 먼저.
- 서버(Headless)는 Core를 통해 같은 경로를 씁니다 — 그래픽 의존 없음.

