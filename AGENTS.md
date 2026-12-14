# AGENTS.md — AI 개발 도구용 안내

저장소 전체를 다시 읽지 않도록 필요한 것만 모았습니다. 세부는 링크를 따라가십시오.

## 무엇인가

Navoryta: 엔진 · 렌더러 비종속 C++23 Navigation SDK(네임스페이스 `navoryta`, C ABI `navoryta_`). 유일한 필수 의존성은
Axiontela 0.1.0(`axiontela.lock.json`). Sandbox 전용 코드를 넣지 않습니다.

## 지도

| 경로 | 내용 |
|---|---|
| `include/navoryta/<dir>/` | 공개 헤더. 디렉터리 → 모듈은 `cmake/NavorytaModules.cmake`의 표 |
| `src/<dir>/` | 구현 (공개 API 아님) |
| `tests/` | `unit` · `integration` · `regression` · `deterministic` · `fuzz` · `stress`, 도우미 `TestUtil.hpp` (ASCII 지도 · 기준 Dijkstra · 경로 해시) |
| `examples/` | 스스로 확인하는 예제 01‥05, 06은 설치 패키지 소비자(빌드에 포함 안 됨) |
| `benchmarks/bench_main.cpp` | 벤치마크 (Release로만 의미 있음) |
| `cmake/` | 컴파일 설정, 모듈 표, 설치 · Config, Axiontela 의존성 |
| `tools/` | `check_module_deps.cmake`(정적 의존 검사), `package.cmake`, `test_consumer.cmake` |
| `docs/` | ABI 정책, 알고리즘, 결정론, 통합, 패키징, 성능(실측) |

모듈 순서(의존은 앞쪽만): Core(core math geometry spatial) → Graph, Grid → Pathfinding → Obstacle → World → Query →
Scheduler → Agent → CAPI. 새 의존을 만들면 `NavorytaModules.cmake` 표를 고치고 `ModuleDependencies` 시험을 통과해야 합니다.

## 명령 (Windows — `build.cmd`가 vcvars64를 불러 줌)

```powershell
build.cmd --preset windows-msvc                                   # configure (Ninja Multi-Config)
build.cmd --build --preset windows-msvc-debug                     # 또는 -release
build.cmd ctest --preset windows-msvc-debug                       # 전체 시험 (-L unit 등 라벨)
build.cmd --preset windows-msvc-asan; build.cmd --build --preset windows-msvc-asan-debug; build.cmd ctest --preset windows-msvc-asan-debug
build\windows-msvc\bin\Release\navoryta_bench.exe --quick
cmake -DBUILD_DIR=build/windows-msvc -DPLATFORM=windows-x64-msvc -P tools/package.cmake
cmake -DBUILD_DIR=build/windows-msvc -DCONFIG=Release -P tools/test_consumer.cmake
```

Linux · macOS는 `linux-gcc` · `linux-clang-asan` · `linux-clang-tsan` · `macos-clang` 프리셋(`cmake --preset …`).

## 규칙

- 공개 API 변경 → `API.md`, C ABI 변경 → `docs/ABI_POLICY.md` 규칙(끝에만 추가), 동작 변경 → `CHANGELOG.md`.
- 작업 상태는 `DEVELOPMENT_CHECKLIST.md`만 갱신합니다. 실제 빌드 · 시험 결과가 있을 때만 VERIFIED.
- 성능 주장은 `docs/PERFORMANCE.md`에 측정값과 함께만. 측정하지 않은 개선을 적지 않습니다.
- 실패하는 시험을 끄거나 지우지 않습니다. 고친 결함은 `tests/regression`에 시험을 남깁니다.
- 예외를 던지지 않습니다(`axiontela::Result`). C ABI 진입점은 예외를 잡습니다.
- 경고는 오류입니다(`NAVORYTA_WARNINGS_AS_ERRORS=ON`): MSVC `/W4`, GCC · Clang `-Wconversion -Wsign-conversion` 포함.
- 주석 · 문서는 한국어(기존 SDK 규격과 같음), 식별자는 영어.

## 현재 작업 · 남은 작업

[DEVELOPMENT_CHECKLIST.md](DEVELOPMENT_CHECKLIST.md)의 "남은 작업"과 [ROADMAP.md](ROADMAP.md)의 "다음 작업".
