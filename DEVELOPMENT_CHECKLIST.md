# 개발 체크리스트 (0.1.0)

상태: `TODO` · `IN_PROGRESS` · `IMPLEMENTED`(코드 있음) · `TESTED`(시험 통과) · `VERIFIED`(실제 빌드 · 시험 · 실행으로 확인, 근거 기록) · `BLOCKED`.
작업 상태는 이 문서에서만 관리합니다. 근거 없는 VERIFIED를 적지 않습니다.

검증 기록(이 문서가 인용하는 실행):

| ID | 환경 | 내용 | 결과 |
|---|---|---|---|
| W1 | Windows 11 x64, MSVC 19.44, Ninja, Debug, `/W4 /WX` | 빌드 + ctest 전체 (17 시험 + 예제 5) | 통과 100 % |
| W2 | 같은 기계, Release, `/WX` | 빌드 + ctest 23개(Stress · BenchmarkSmoke · ModuleDependencies 포함) | 통과 100 % |
| W3 | 같은 기계, Release | `navoryta_bench` 전체 실행 → [docs/PERFORMANCE.md](docs/PERFORMANCE.md) | 실행 완료 |
| W4 | 같은 기계, MSVC ASan Debug (`windows-msvc-asan`) | 빌드 + ctest 22개 (Stress 포함, 벤치마크 제외) | 통과 100 %, ASan 보고 없음 |
| W5 | 같은 기계, `windows-msvc` 프리셋 (최종 변경 후 다시 실행) | `tools/package.cmake`(Debug + Release) → `test_consumer.cmake`(설치본) → **압축을 푼 zip만** `CMAKE_PREFIX_PATH`로 소비자 빌드(Axiontela는 `deps/`), `sha256sum -c` | 모두 통과 (C++ · C 소비자). 이때 체크섬 파일 CRLF 결함을 찾아 고침 |
| L1 | Docker ubuntu:24.04 x64, GCC 14.2, Release · Debug, `-Werror -Wconversion` (Axiontela PACKAGE) | 빌드 + ctest(Release 23 · Debug 22, Debug는 Stress 제외), 패키지 · 설치본 소비자, `--quick` 벤치마크, 결정론 해시 | 시험 통과 100 %. 처음 실행에서 결함 3건(공유 C ABI 링크 · 벤치마크 경고 · `.tar.gz` 비압축)을 찾아 고침 — 압축본 소비자 재확인은 L4 |
| L2 | Docker, Clang 19 ASan + UBSan (+LSan), Axiontela SOURCE (PIC) | 빌드 + ctest | **미완료** — 실행에서 시험 설정 결함 2건(Clang 18의 `std::expected` 미지원, C 실행 파일의 UBSan C++ 런타임 누락)을 찾아 고쳤으나, 고친 뒤 재실행은 Docker Desktop VM 정지(I/O 정지 · 컨테이너가 kill에 응답하지 않음)로 끝나지 못함 |
| L3 | Docker, Clang 19 TSan | 빌드 + ctest | **미완료** — 빌드는 됨. 기본 seccomp가 `personality(ADDR_NO_RANDOMIZE)`를 막아 TSan 런타임이 시작 시 중단(환경). `seccomp=unconfined` 재실행은 위 Docker 정지로 끝나지 못함 |
| L4 | Docker, GCC 14 (L1 결함 수정 후) | Release 23 · Debug 22 시험, 패키지(gzip 확인) → 설치본 · **압축 파일만으로** 소비자 빌드 | 모두 통과. C ABI는 `libnavoryta_c_static.a`(경고와 함께 자동 전환) |
| C1 | GitHub Actions run 49294362176 (첫 푸시) | 행렬 전체 | 통과: lint · fuzz(120 s) · linux-gcc-shared · windows-msvc-shared · linux-gcc-arm64 · windows-msvc-arm64 · linux-clang-tsan. linux-gcc · windows-msvc · macos-clang(arm64)은 빌드 · Debug/Release 시험 · 패키지 · 설치본 소비자까지 통과하고 새로 넣은 '압축 파일만' 단계의 셸 오류(`ls` 없는 패턴)로 실패. linux-clang-asan 링크 실패 · windows-msvc-asan `detect_leaks` 미지원으로 실패(둘 다 시험 설정). macos-clang-x64는 폐지된 `macos-13` 러너라 시작 안 됨. 수정은 다음 커밋 |
| C2 | GitHub Actions run 49526208358 (커밋 3b08232, C1 수정 후) | 행렬 전체 | **모든 작업 통과**: lint · fuzz · 공유(Windows · Linux) · 새니타이저 3종(linux-clang-asan · linux-clang-tsan · windows-msvc-asan) · 빌드 6종(Windows x64 · ARM64, Linux x64 · ARM64, macOS arm64 · x64 — 패키지가 있는 3종은 패키지 · 설치본 · 압축 파일만 소비자까지). release는 태그가 아니라 건너뜀 |
| X1 | W2 · L1 비교 | `Determinism` 시험 해시 · 벤치마크 500 Agent 해시 | Windows MSVC = Linux GCC (`cf36049233bfa353`, `ef7b85af58d89343`). **C2에서 이 일치가 우연임을 확인** — X2 |
| X2 | C2의 `determinism-*.txt` 6개 비교 → 원인 수정 → W2 재실행 | 시험 해시 | C2에서 두 무리로 갈림: {Windows x64 · ARM64 MSVC, Linux x64 GCC} = `cf36049233bfa353`, {Linux ARM64 GCC, macOS arm64 · x64 Apple Clang} = `787c529f21b8c5e5`. 원인은 SDK가 아니라 **시험 입력**: 한 함수 호출의 인자 안에서 난수를 여러 번 뽑아, 인자 평가 순서(MSVC · x64 GCC 오른쪽→왼쪽, Clang · ARM64 GCC 왼쪽→오른쪽)에 따라 다른 지도가 만들어짐. 난수를 먼저 순서대로 뽑도록 고친 뒤 Windows x64 MSVC Debug · Release가 `787c529f21b8c5e5` — 이전에 왼쪽→오른쪽 무리가 낸 값과 같음. 이 값을 시험에 고정(`cross-platform pinned hash`) |
| W6 | Windows x64 MSVC 19.44, Release | `TieBreak` 추가 뒤: 같은 프로세스 A/B(옛 · 새 `searchPath`를 번갈아, 256² · 1024² 벽 20 %, 3회) · Sandbox 옛 `findPath` ↔ Navoryta 기반 `findPath` 비교 하네스(무작위 지도 15만 2천 질의) | 기본 모드 p50 비율 0.96 ‥ 1.02(잡음 범위 — 힙 항목 12 바이트 유지, 모드는 컴파일 시점 분기). 비교 하네스 불일치 0 |
| C3 | GitHub Actions run 49541899664 (커밋 fcdda04) | 행렬 전체 | 모든 작업 통과 — 고정값 `787c529f21b8c5e5`가 6개 플랫폼(Windows x64 · ARM64 MSVC, Linux x64 · ARM64 GCC 14, macOS arm64 · x64 Apple Clang) Debug · Release에서 모두 통과. macos-clang은 첫 시도에서 러너를 못 받아 취소(GitHub 용량) → 그 작업만 다시 실행해 통과 |
| C4 | GitHub Actions run 49797080438 (main 4f6f1d5) · run 49799077425 (태그 v0.1.0) | 행렬 전체 | 두 번 모두 모든 작업 통과 — 잠금 파일 소비자(`LOCKFILE_MODE`) 포함. 태그 실행의 release 작업은 초안을 **빈 채로** 만들었다(파일 경로 `artifacts/*` ↔ 실제 `artifacts/dist/*`) → 같은 실행의 패키지 3개를 내려받아 `.sha256` 확인 · 소스 없음 · `TieBreak` 헤더 확인 뒤 손으로 올려 게시. 워크플로 경로 수정(`fail_on_unmatched_files`)은 다음 태그에서 확인 |

## 1. 0.1.0 필수 범위

| 작업 | 상태 | 근거 · 비고 |
|---|---|---|
| 기존 SDK 규격 분석 (Axiontela · Kinetoryta · 기타) | VERIFIED | C++23, ABI 인라인 네임스페이스, 잠금 파일 패키지 의존, 패키지 이름 규칙을 그대로 따름 ([DEPENDENCIES.md](DEPENDENCIES.md)) |
| 아키텍처 · 의존 설계, 전체 로드맵 | VERIFIED | [ARCHITECTURE.md](ARCHITECTURE.md), [ROADMAP.md](ROADMAP.md). 순환 의존 없음 = `ModuleDependencies` 시험 (W1 · W2) |
| 독립 프로젝트 구조 · CMake 옵션 · 모듈별 타깃 | VERIFIED | W1 · W2. 미구현 기능 옵션(NavMesh 등)은 ON 시 구성 오류 |
| 공통 타입 · Handle · 오류 처리 (Core) | VERIFIED | `test_core` (W1 · W2) |
| Graph (CSR, 3D 위치, Area) | VERIFIED | `test_graph`, Stress 100만 노드 (W2) |
| 2D Grid (청크 CoW, 비용 · Area · 차단) | VERIFIED | `test_grid` (W1 · W2) |
| 3D Graph 탐색 | VERIFIED | `test_pathfinding` 다층 Graph, 예제 02 |
| A* · Weighted A* · Dijkstra, 기본 휴리스틱 · 허용성 | VERIFIED | 무작위 Grid · Graph에서 기준 Dijkstra와 비용 일치 (W1 · W2) |
| 이동 비용 · Area 필터 | VERIFIED | `test_pathfinding` · `test_query` · `Scenario` |
| Navigation World · Snapshot · Revision | VERIFIED | `test_world`, 동시 질의 통합 시험 |
| Navigation Query API | VERIFIED | `test_query` (스펙 §17 이름 대응표: [API.md](API.md)) |
| 기본 장애물 등록 · 이동 · 제거 | VERIFIED | `test_obstacle` · `test_world` · Stress 반복 |
| 경로 유효성 검사 (구간 범위 포함) · 결과 관리 | VERIFIED | `test_query` |
| 비동기 Path Query (우선순위 · 취소 · 예산 · JobSystem) | VERIFIED | `test_scheduler` · `AxiontelaJobs` |
| Navigation Agent 기반 API | VERIFIED | `test_agent` · `Scenario` · Stress 10 000 Agent |
| 결정론 모드 (같은 기계, Worker 수 무관) | VERIFIED | `Determinism` 시험 (W1 · W2), 벤치마크 해시 일치 (W3) |
| 결정론 — 플랫폼 간 결과 일치 | VERIFIED | C3 — 고정 해시가 CI 6개 플랫폼 Debug · Release에서 같음. 그 밖의 컴파일러 · 플랫폼은 미확인 |
| C ABI + 순수 C 시험 | VERIFIED | `test_capi.c` · `test_capi.cpp` · 예제 05 |
| Axiontela 연동 (패키지 · JobSystem · Random · Hash) | VERIFIED | W1 · W2 (PACKAGE 모드, SHA-256 확인) |
| Unit · Integration · Regression · Fuzz(고정 시드) · Stress 시험 | VERIFIED | W1 · W2 |
| libFuzzer 대상 | VERIFIED | C1 — Clang 19 ASan + libFuzzer 120초, 충돌 · 새니타이저 오류 없음 |
| Benchmark 실제 실행 | VERIFIED | W3 (Windows x64만) |
| 측정 기반 최적화 1건 (Agent 변경 구간 검증) | VERIFIED | 전후 측정 [docs/PERFORMANCE.md §4](docs/PERFORMANCE.md) |
| `searchPath` `TieBreak` (NodeIndex · InsertionOrder) | TESTED | W6 — 단위 시험(두 모드가 다른 경로 · 부분 후보), Debug · Release 22/22. Sandbox 옛 A*와 같은 결과(W6). CI 미실행 |
| GitHub Actions 워크플로 | VERIFIED | C2 — 모든 작업 통과 (release 작업은 태그 때만 실행 — 미실행) |
| 바이너리 패키지 생성 | VERIFIED | Windows x64 (W5 · zip) · Linux x64 GNU (L4 · tar.gz). 내부 소스 없음, 파일별 · 압축 체크섬 `sha256sum -c` 통과 |
| `find_package` 외부 소비 프로젝트 | VERIFIED | 압축 파일만으로: W5 (Windows) · L4 (Linux) |
| README · API 문서 · 전체 문서 | VERIFIED | 문서 목록: [README.md](README.md#문서) |
| Nova FFI | BLOCKED | Nova `foreign` 미구현 — 요구 사항 문서만 ([bindings/nova/README.md](bindings/nova/README.md)) |
| GitHub Release 배포 | VERIFIED | C4 — [v0.1.0](https://github.com/blackvrice/Navoryta/releases/tag/v0.1.0) 게시: windows-x64-msvc · linux-x64-gnu · macos-arm64-appleclang (정적) + `.sha256`. ARM64 · macOS x64 는 빌드 · 시험만, 패키지 없음. 자동 업로드는 다음 태그에서 확인 |

## 2. 플랫폼

| 플랫폼 | 상태 | 근거 |
|---|---|---|
| Windows x64 MSVC Debug · Release | VERIFIED | W1 · W2 |
| Windows x64 MSVC ASan | VERIFIED | W4 |
| Windows x64 MSVC 공유 라이브러리(`NAVORYTA_BUILD_SHARED`) | VERIFIED | C1 |
| Windows x64 Clang | TODO | 프리셋 없음 — CI에 추가 필요 |
| Windows ARM64 MSVC | VERIFIED | C1 (빌드 · Debug/Release 시험, Axiontela SOURCE) |
| Linux x64 GCC 14 | VERIFIED | L1 (C ABI는 정적 — DEPENDENCIES.md "알려진 Axiontela 문제") |
| Linux x64 Clang TSan | VERIFIED | C1 |
| Linux x64 Clang ASan/UBSan | VERIFIED | C2 (Clang 19, `halt_on_error=1`, LeakSanitizer). 로컬 Docker 실행(L2)은 미완료 |
| Linux ARM64 GCC | VERIFIED | C1 (빌드 · Debug/Release 시험, Axiontela SOURCE) |
| macOS arm64 Apple Clang | VERIFIED | C1 (빌드 · Debug/Release 시험 · 패키지 · 설치본 소비자) |
| macOS x64 Apple Clang | VERIFIED | C2 (`macos-15-intel`, 빌드 · Debug/Release 시험, Axiontela SOURCE) |

## 3. 남은 작업 (0.1.0 출시 뒤)

1. Windows x64 Clang 프리셋 · CI 작업 추가.
2. Axiontela 정적 패키지를 PIC로 다시 내도록 Axiontela 쪽에 요청 → Linux 패키지의 공유 C ABI 복구.
3. 다음 태그에서 release 작업이 패키지를 스스로 올리는지 확인 (C4 — v0.1.0 은 손으로 올림).
4. ARM64 · macOS x64 패키지를 행렬에 추가 (지금은 빌드 · 시험만).

이후 계획: [ROADMAP.md](ROADMAP.md).
