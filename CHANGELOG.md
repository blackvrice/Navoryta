# 변경 기록

형식: [Keep a Changelog](https://keepachangelog.com/ko/1.1.0/), 버전: [Semantic Versioning](https://semver.org/lang/ko/).

## [0.1.0] — 2026-12-16

첫 버전. 검증 범위는 [DEVELOPMENT_CHECKLIST.md](DEVELOPMENT_CHECKLIST.md)에 있습니다.

### 추가

- Core: 공통 타입, `QueryFilter`(Area 64개 · 비용 배율), 상태 · 실패 원인, `SlotMap`, `CowChunkedArray`, 휴리스틱, `Aabb`, `PointGrid`.
- Graph: `GraphBuilder` → 불변 CSR `Graph`(3D 위치, 노드 · 간선 Area, 단 · 양방향, 최근접 노드 색인).
- Grid: 64×64 청크 Copy-on-Write `GridMap`(셀 비용 · Area · 장애물 차단 계수), Y-up · Z-up.
- Pathfinding: A* · Weighted A* · Dijkstra 공통 탐색기, 허용 휴리스틱 배율, 코너 컷 규칙, 부분 경로, 확장 · 시간 제한, 취소,
  Grid 직선 검사 · Raycast.
- Obstacle: Circle · Sphere · Box, 레이어 마스크.
- World: Grid · Graph 레이어, 불변 Snapshot · Revision, 변경 영역 기록(`changesSince`), 장애물의 정확한 적용 · 해제.
- Query: `NavQuery` — 경로 · 부분 경로 · 도달 · 최근접 · 무작위(도달 가능) 점 · 통행 · 투영 · 경로 비용 · 거리 · 검증(구간 범위) ·
  스무딩 · Raycast · 시야 · 연결 영역 · 노드 · 장애물 질의.
- Scheduler: `PathScheduler` — 우선순위 큐, Axiontela `JobSystem` 연동, 동시 실행 · 디스패치 · 프레임 예산, 취소,
  Throughput · Deterministic 모드.
- Agent: `AgentSystem` — 10개 상태, 경로 요청 · 추종(Arrive · 가감속 · 회전 제한), 변경 구간 검증 기반 선택적 재탐색,
  주기 재탐색, 부분 경로 재시도.
- `searchPath`의 `TieBreak` 선택(기본 `NodeIndex`, `InsertionOrder` = 열린 집합에 넣은 순서 · 부분 경로 후보는 먼저 확장한 쪽) —
  기존 엔진 A*의 결과를 그대로 재현하는 사용자 정의 도메인용. 기본 모드의 힙 항목 · 속도는 그대로(같은 프로세스 A/B 측정).
- C ABI `navoryta_c`(`navoryta_*`) 와 순수 C 시험.
- CMake 모듈별 타깃 · 설치 · `find_package(Navoryta)` · 패키지 스크립트(SBOM · 체크섬) · 소비자 검증 프로젝트.
- 시험(unit · integration · regression · deterministic · fuzz · stress · static), 예제 5개, 벤치마크.

### 개발 중 고친 결함 (회귀 시험 있음)

- 결정론 모드에서 인라인(Worker 0) 스케줄러가 `maxInFlight`를 적용하지 않아 Worker 수에 따라 Agent 결과가 달라짐.
- 부분 경로 끝에서 재탐색을 기다리던 Agent가 자기 재탐색 질의를 버려 `Waiting`에 계속 머묾.
- `addAgent` · `setParams`가 없는 레이어를 받아들임.
- Linux · macOS 패키지 `.tar.gz`가 실제로는 압축되지 않은 tar여서 `tar xzf`가 실패함(`tools/package.cmake`).
- Linux에서 Axiontela 정적 패키지(PIC 아님) 때문에 `libnavoryta_c.so` 링크 실패 → 구성 단계 링크 시험으로 감지해 C ABI를 정적으로 만들고 경고.
- GCC 14 `-Werror=mismatched-new-delete` 오탐으로 벤치마크 빌드 실패(할당 계수용 전역 new/delete 교체).
- Windows에서 만든 패키지의 `checksums.sha256` · `.sha256`이 CRLF여서 `sha256sum -c`가 실패함(`tools/package.cmake`).
- Clang 새니타이저 빌드에서 순수 C 예제가 새니타이저 C++ 런타임(UBSan vptr · typeinfo → libstdc++)을 링크하지 못함 → 새니타이저 빌드에서 C++ 드라이버로 링크.
- 결정론 시험 · 벤치마크 · fuzz 시험이 함수 인자 안에서 난수를 여러 번 뽑아, 인자 평가 순서에 따라 플랫폼마다 다른 입력을 만듦
  (CI에서 해시가 두 무리로 갈려 발견) → 난수를 먼저 순서대로 뽑고, 플랫폼 간 해시를 시험에 고정.
- 패키지에 든 소비자 도구 `consumer/NavorytaDependency.cmake`가 압축을 푼 폴더를 `Navoryta-<판>-<플랫폼>`으로 찾아, 링크 방식이 붙은 실제 패키지
  (`…-static`)에서 PACKAGE 모드가 실패함(Sandbox 통합에서 발견) → 폴더 이름을 압축 파일 이름에서 얻음. 회귀 시험:
  `tools/test_consumer.cmake -DLOCKFILE_MODE=ON`(CI 패키지 작업마다).
- `GraphBuilder::build` 실패 시 빌더가 비워짐, `PointGrid` 최근접 탐색이 먼 점을 놓침, 실행 중 질의 `release` 후 통계가 틀어짐.

### 성능

- Agent 재탐색 검증을 변경 영역과 겹치는 구간으로 한정: 장애물이 매 틱 움직일 때 10 000 Agent 62 → 18 ms,
  100 000 Agent 706 → 181 ms (측정: [docs/PERFORMANCE.md](docs/PERFORMANCE.md)).
