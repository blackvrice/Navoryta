# 시험 전략

시험은 `NAVORYTA_BUILD_TESTS=ON`으로 만들고 ctest 라벨로 나눠 돌립니다. 실패한 시험을 끄거나 지워서 CI를 통과시키지 않습니다.

```powershell
build.cmd ctest --preset windows-msvc-debug              # 전체
build.cmd ctest --preset windows-msvc-debug -L unit      # unit · integration · regression · deterministic · fuzz · stress · static · example · smoke
build.cmd ctest --preset windows-msvc-debug -R Query     # 이름
```

| 라벨 | 파일 | 무엇을 | 기준 |
|---|---|---|---|
| unit | `tests/unit/test_core.cpp` | SlotMap 세대, CoW 청크 공유, 휴리스틱 정의 · 허용성 표, 필터, Aabb, PointGrid(무작위 2 000점 nearest · radius를 전수 비교) | 정확히 일치 |
| unit | `test_graph.cpp` · `test_grid.cpp` · `test_obstacle.cpp` | CSR 구성 · 검증 실패 · 최소 비용 비율, Grid 생성 검증 · 차단 계수 · 히스토그램 · CoW · 좌표 변환(Y · Z up), 장애물 모양별 겹침 | |
| unit | `test_pathfinding.cpp` | A* · Dijkstra가 무작위 Grid(25 시드 × 4방향/8방향 × 코너 컷)와 무작위 Graph(Area 비용 0.5 · 2 포함)에서 **기준 Dijkstra와 같은 비용**, Weighted A* ≤ w × 최적, 코너 컷 규칙, 부분 경로 · 확장 제한 · 취소, Area 필터, 3D 다층 Graph, 직선 검사 · Raycast | 비용 상대오차 1e-4 |
| unit | `test_world.cpp` | Revision 증가 규칙, Snapshot 불변 · 청크 공유, `changesSince`(기록 초과 시 false), 장애물 적용 · 정확한 해제 · 겹침, layerMask, 레이어 삭제 · 옛 Handle | |
| unit | `test_query.cpp` | 미로, 실패 원인 전부, 스냅, 시작 = 목표, 스무딩 후 모든 구간 직선 검사 통과, `validatePath`(새 벽 위치), Graph 질의 전부, 무작위 점 결정론, Raycast | |
| unit | `test_scheduler.cpp` | 동기 결과와 해시 동일, 우선순위 · 디스패치 예산, 취소 · release, Worker 4개 + 디스패치 뒤 편집(Snapshot 격리), Deterministic 모드 Worker 0 · 1 · 4 공개 시점 · 해시 동일, 진행 중 소멸 | |
| unit | `test_agent.cpp` | 도착, 속도 · 가속 상한, 벽이 생기면 재탐색 후 도착, 도달 불가 → Unreachable, 일시 정지 · 재개 · 정지 · 옛 Handle, 요청 중 삭제해도 질의가 남지 않음, 이웃 질의 | |
| unit | `test_capi.c` · `test_capi.cpp` | 순수 C 컴파일 · 흐름, 버전 · `struct_size` 앞뒤 호환, Grid · 장애물 · 점 질의, Graph, 비동기(Worker 2), Agent, NULL · 잘못된 식별자 | |
| integration | `tests/integration/test_axiontela_jobs.cpp` | Axiontela `parallelFor`로 한 Snapshot에 400개 동시 질의 = 순차 결과, 쓰기 스레드가 매 틱 장애물을 바꾸는 동안 Worker 질의 + Agent 200 | |
| integration | `test_scenario.cpp` | 문이 열리면 분대가 통과(장애물 해제 → 재시도), 다층 건물 엘리베이터 Area 금지 · 노드 끄기 | |
| integration | `tools/test_consumer.cmake` | 설치 → 독립 프로젝트(`examples/06_package_consumer`)가 `find_package`로 C++ · C 모두 빌드 · 실행. `-DARCHIVE` = 압축 파일만, `-DLOCKFILE_MODE=ON` = 패키지에 든 `consumer/NavorytaDependency.cmake`로 잠금 파일(file:// · SHA-256)에서 받기 | CI · 수동 |
| regression | `tests/regression` | 개발 중 고친 결함: 빌더 실패 후 상태, 희소 PointGrid, 실행 중 release 통계, 재탐색 중 도착 시 질의 해제, Area 비용 < 1 허용성 | |
| deterministic | `tests/deterministic` | 150 Agent × 150 틱 + 장애물 + 동기 질의의 해시가 반복 · Worker 0/1/4에서 동일. 해시를 출력(플랫폼 간 비교용) | |
| fuzz | `tests/fuzz/test_random_inputs.cpp` | 고정 시드 무작위 편집 · NaN · Inf · 비트 패턴 float · 큰 정수, 불변식(유한 좌표 · 경로 상태 일관 · 차단 계수 0 복귀), C ABI 무작위 인수 | 크래시 · Sanitizer 오류 없음 |
| fuzz | `tests/fuzz/fuzz_world.cpp` | libFuzzer (`NAVORYTA_BUILD_FUZZERS=ON`, Clang) | |
| stress | `tests/stress` | 100만 노드 3D Graph(전체 탐색 포함), 4096² Grid 긴 경로 + 200회 편집 · 공개, Agent 10 000 × 100틱(장애물 · Agent 추가 삭제 반복), 취소 · 소멸 경쟁 20회 | 시간 제한 900 s |
| static | `tools/check_module_deps.cmake` | 모듈 의존 표 위상 순서, include가 의존 모듈만 가리킴, 핵심이 다른 SDK · Sandbox · 그래픽 헤더를 포함하지 않음 | |
| example | `examples/0*.cpp` · `05_c_abi.c` | 예제가 스스로 결과를 확인 | 종료 코드 0 |
| smoke | `BenchmarkSmoke` | `navoryta_bench --quick` | 깨지지 않음 (수치는 보지 않음) |

추가로 모든 공개 헤더가 단독으로 컴파일되는지(헤더 자기 완결성) `navoryta_header_check` 오브젝트 라이브러리가 확인합니다.

## Sanitizer · 플랫폼

| 구성 | 방법 |
|---|---|
| Windows MSVC Debug · Release | `windows-msvc` 프리셋 |
| Windows MSVC ASan | `windows-msvc-asan` |
| Linux GCC · Clang + ASan/UBSan · TSan | `linux-gcc`, `linux-clang-asan`, `linux-clang-tsan` |
| macOS Apple Clang (arm64 · x64) | `macos-clang`, `macos-clang-x64` |

실제 실행 결과(통과 · 미검증)는 [DEVELOPMENT_CHECKLIST.md](DEVELOPMENT_CHECKLIST.md)에만 기록합니다.

## 아직 없는 시험 (0.1.0 범위 밖이거나 미구현)

- 메모리 할당 실패 주입(사용자 할당자 훅이 없음 — 0.8.0 메모리 모듈과 함께).
- 장시간 서버 실행(수 시간) — CI 시간 제한 때문에 수동 작업으로 남김.
- 이전 C ABI 바이너리와의 호환 시험(0.2.0부터).
