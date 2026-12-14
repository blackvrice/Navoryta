# Navoryta

High-Performance Cross-Platform Navigation SDK — 게임 엔진 · 렌더러 · OS에 종속되지 않는 C++23 경로 탐색 · 이동 SDK입니다.
서버(Headless)에서 그래픽 SDK 없이 동작하며, 안정적인 C ABI(`navoryta_`)를 함께 제공합니다.

> 상태: **0.1.0 개발 중**. 무엇이 실제로 검증되었는지는 [DEVELOPMENT_CHECKLIST.md](DEVELOPMENT_CHECKLIST.md)를 보십시오.
> 이후 버전 계획(NavMesh · Flow Field · Crowd · 3D Volume · Streaming)은 [ROADMAP.md](ROADMAP.md)에 있습니다.

## 0.1.0 기능

- **World**: Grid 레이어(64×64 청크, 셀 비용 · 지형 Area · 동적 차단)와 3D Waypoint Graph 레이어, 불변 Snapshot · Revision,
  변경 영역 기록.
- **경로 탐색**: A* · Weighted A* · Dijkstra, Manhattan · Octile · Chebyshev · Euclidean · 사용자 휴리스틱
  (지형 비용 기반 허용 배율), 4 · 8방향, 코너 컷 규칙, 부분 경로, 확장 · 시간 제한, 취소, 직선 검사 스무딩.
- **질의**: 최근접 · 무작위(도달 가능) 점, 통행 · 도달 · 시야 · Raycast, 경로 비용 · 거리 · 유효성 검사, 연결 영역, 장애물 · 노드 질의.
- **장애물**: Circle · Sphere · Box 등록 · 이동 · 크기 변경 · 제거 — 덮는 셀 · 노드만 갱신.
- **비동기**: `PathScheduler`(우선순위, 질의 · 프레임 예산, 취소, Axiontela JobSystem 공유, 결정론 모드).
- **Agent**: Handle 기반 `AgentSystem`(10개 상태, 경로 추종, 바뀐 구간만 검증하는 선택적 재탐색).
- **C ABI**: 불투명 Handle, 고정 폭 정수, `struct_size` 버전 관리, 상태 코드.

## 빠른 시작

```cpp
#include <navoryta/query/NavQuery.hpp>
#include <navoryta/world/NavWorld.hpp>

navoryta::NavWorld world;
auto grid = *world.addGridLayer({.width = 256, .height = 256, .cellSize = 0.5f});
world.fillRect(grid, 100, 0, 2, 200, /*cost*/ 0, /*area*/ 0);         // 벽

navoryta::PathRequest req;
req.layer = grid;
req.start = {1, 0, 1};
req.goal  = {120, 0, 20};
req.options.smoothing = navoryta::PathSmoothing::LineOfSight;
navoryta::PathResult path = navoryta::NavQuery(world.snapshot()).findPath(req);
if (path.found()) { /* path.points */ }
```

더 많은 예: [examples/](examples) (Grid · 3D Graph · 비동기 · Agent · C ABI). API 요약: [API.md](API.md).

## 빌드

요구: CMake ≥ 3.28, Ninja, C++23 컴파일러(MSVC 19.40+ · GCC 14+ · Clang 18+ · Apple Clang 16+).
Axiontela는 잠금 파일(`axiontela.lock.json`)의 바이너리 패키지를 내려받아 SHA-256을 확인합니다(캐시 재사용).

```powershell
build.cmd --preset windows-msvc                 # Windows: vcvars64 환경에서 cmake 실행
build.cmd --build --preset windows-msvc-release
build.cmd ctest --preset windows-msvc-release
```

```sh
cmake --preset linux-gcc && cmake --build --preset linux-gcc-release && ctest --preset linux-gcc-release
```

### 빌드 옵션

| 옵션 | 기본 | 설명 |
|---|---|---|
| `NAVORYTA_BUILD_TESTS` · `_EXAMPLES` · `_BENCHMARKS` | 최상위 프로젝트면 ON | 시험 · 예제 · 벤치마크 |
| `NAVORYTA_BUILD_SHARED` | OFF | C++ 모듈을 공유 라이브러리로 |
| `NAVORYTA_ENABLE_CAPI` | ON | C ABI (`navoryta_c`, `NAVORYTA_CAPI_SHARED=ON`이면 공유) |
| `NAVORYTA_ENABLE_MULTITHREADING` | ON | OFF면 `PathScheduler`가 JobSystem을 무시하고 인라인으로 계산 |
| `NAVORYTA_ENABLE_DETERMINISM` | OFF | `SchedulingMode::BuildDefault`를 Deterministic으로 |
| `NAVORYTA_ENABLE_PROFILING` | ON | `PathResult::computeMilliseconds` 측정 |
| `NAVORYTA_ENABLE_SANITIZERS` · `NAVORYTA_ENABLE_TSAN` | OFF | ASan+UBSan(MSVC는 ASan) · TSan |
| `NAVORYTA_ENABLE_LTO` | OFF | 링크 시간 최적화 |
| `NAVORYTA_MODULE_<Name>` | ON | 모듈 단위 선택 빌드 (의존 모듈은 자동으로 켜짐) |
| `NAVORYTA_ENABLE_NAVMESH` · `_NAVVOLUME` · `_FLOWFIELD` · `_CROWD` · `_STREAMING` · `_SIMD` | OFF | **아직 구현되지 않음** — ON이면 구성 단계에서 오류(구현 예정 버전 표시) |

## 패키지 사용

```cmake
find_package(Navoryta 0.1 CONFIG REQUIRED)
target_link_libraries(Application PRIVATE Navoryta::Navoryta)   # 또는 Navoryta::Query · Navoryta::Agent · Navoryta::CAPI …
```

바이너리 패키지 구성 · 이름 규칙 · 잠금 파일 기반 내려받기: [docs/PACKAGING.md](docs/PACKAGING.md), [docs/INTEGRATION.md](docs/INTEGRATION.md).

## 문서

| 문서 | 내용 |
|---|---|
| [ARCHITECTURE.md](ARCHITECTURE.md) | 모듈 · 데이터 모델 · 스레드 규칙 · 결정론 · 오류 처리 |
| [API.md](API.md) | 공개 API 요약 |
| [ROADMAP.md](ROADMAP.md) · [DEVELOPMENT_CHECKLIST.md](DEVELOPMENT_CHECKLIST.md) | 버전 계획 · 작업 상태 |
| [TEST_STRATEGY.md](TEST_STRATEGY.md) · [SECURITY.md](SECURITY.md) | 시험 · 보안 |
| [DEPENDENCIES.md](DEPENDENCIES.md) | 의존성 · 라이선스 · 비교 대상 |
| [docs/](docs) | ABI 정책, 알고리즘, 결정론, 성능(실측), 패키징, 통합 |
| [AGENTS.md](AGENTS.md) | AI 개발 도구용 요약 |

## 라이선스

MIT — [LICENSE](LICENSE).
