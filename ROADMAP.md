# Navoryta 로드맵

각 버전은 독립적으로 빌드·시험되어야 하고, 가능한 범위에서 바이너리 패키지를 배포합니다. 버전 번호를 맞추려고
불완전한 기능을 완료로 표시하지 않습니다. 0.1.0의 작업별 상태는 [DEVELOPMENT_CHECKLIST.md](DEVELOPMENT_CHECKLIST.md)에 있습니다.

API·ABI 정책: 0.x 동안 마이너 버전마다 C++ ABI(`abi_v0_N`)와 C ABI 마이너가 바뀔 수 있습니다([docs/ABI_POLICY.md](docs/ABI_POLICY.md)).

| 버전 | 목표 | 새 모듈 / 디렉터리 | 핵심 완료 조건 |
|---|---|---|---|
| **0.1.0** | 기반: Core, Graph, 2D Grid, A*·Dijkstra, World·Query, 기본 장애물, Agent 기반, 비동기 Query, C ABI | core math geometry spatial graph grid pathfinding obstacle world query scheduler agent capi | Windows/Linux/macOS 빌드·시험, 패키지 소비 검증, 벤치마크 실측 |
| 0.2.0 | 고급 탐색·공간 질의 | `spatial` 모듈 분리(Uniform Grid, Spatial Hash, Dynamic AABB Tree, BVH, KD-Tree, Quadtree/Octree), `pathfinding` 확장 | BFS, Bidirectional A*, Greedy Best-First, IDA*, JPS, Theta*/Lazy Theta*; 지형 비용 휴리스틱; Hexagonal/Triangular/Isometric 좌표; Grid 높이 차이·방향 제한; kNN/Radius/Ray 질의 벤치마크 |
| 0.3.0 | NavMesh 생성·런타임 | `navmesh` (Runtime), `navmesh_build` (생성, 분리 빌드 가능) | Recast 계열 알고리즘 재구현 또는 Recast(zlib) 채택 결정 기록(라이선스·유지보수 비교 — [DEPENDENCIES.md](DEPENDENCIES.md)), Polygon Corridor, Funnel, 부분 경로, 사전 생성 데이터만 로드하는 서버 경로 |
| 0.4.0 | 동적 장애물 확장 | `obstacle` 확장, `navmesh` Tile Cache | Capsule·Polygon·Convex Volume, Tile 부분 재생성, 임시 장애물, 경로 무효화 비용 측정 |
| 0.5.0 | Agent 이동 | `steering`, `avoidance` | Seek~Formation Following, VO/RVO/ORCA, Deadlock 완화; RVO2(Apache-2.0)와 동일 입력 비교 |
| 0.6.0 | 대규모 그룹 | `flowfield`, `crowd`, `hierarchy` | Cost/Integration/Vector Field, Multi-goal, Flow Field Cache·부분 갱신, Crowd LOD·갱신 빈도, HPA*; 100 / 1 000 / 10 000 / 100 000 Agent 벤치마크 |
| 0.7.0 | 3D·특수 이동·대규모 월드 | `navvolume`, `traversal`, `streaming` | Sparse Voxel / Octree 탐색, Navigation Link(점프·사다리·엘리베이터·문·포털), Tile Streaming·LRU·메모리 한도, Origin Rebasing |
| 0.8.0 | 성능·연동 | `serialization`, `integrations/*` | 바이너리 형식(버전·엔디언·무결성·부분 로드), Serivexa/Thesoryta/Cytoryta/Dynamoryta 어댑터, SIMD 경로(벤치마크 근거가 있을 때만), D* Lite·LPA*·ARA*·Time-expanded |
| 0.9.0 | 안정화 | `debug`, `bindings/nova` | API·ABI 동결 후보, 결정론 크로스 플랫폼 검증 확대, Nova FFI(언어 쪽 `foreign` 구현 이후), 퍼징 확대 |
| 1.0.0 | 정식 | — | SameMajorVersion 호환 정책, 장기 지원 패키지 |

## 0.1.0 이후 바로 다음 작업 (우선순위 순)

1. GitHub 저장소 생성 후 CI 실행 결과로 Linux · macOS · ARM64 상태 확정 (현재 상태는 체크리스트 참고).
2. Sandbox 통합 계획([docs/INTEGRATION.md](docs/INTEGRATION.md) "Sandbox")에 따른 별도 통합 브랜치 — 기존 `core/path` 구현과 회귀·성능 비교.
3. 0.2.0: `spatial` 모듈 분리와 JPS(균일 비용 Grid에서 A* 대비 이득을 벤치마크로 확인한 뒤 기본값 결정).
