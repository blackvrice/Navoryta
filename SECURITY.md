# 보안 · 안정성

## 보고

보안 문제는 공개 이슈 대신 GitHub 저장소의 Private vulnerability reporting(Security → Report a vulnerability)으로
알려 주십시오. 지원 버전은 최신 0.x 마이너 하나입니다.

## 위협 모델

Navoryta는 게임 서버처럼 **신뢰할 수 없는 입력**(클라이언트가 보낸 좌표 · 목표, 모드가 만든 지도)을 받는 곳에서 쓰입니다.
0.1.0은 파일 형식이 없으므로(직렬화는 0.8.0) 외부 입력은 API 인수뿐입니다.

| 위험 | 대응 | 시험 |
|---|---|---|
| NaN · Inf · 아주 큰 좌표 | 모든 진입점이 `isFinite` 확인, 셀 변환은 float 범위를 먼저 자름 | `tests/fuzz` |
| 잘못된 · 지워진 Handle | 세대 Handle, C ABI 식별자는 조회 실패 시 `NOT_FOUND` | `tests/unit`, `tests/fuzz` |
| 정수 오버플로 (Grid 크기, 사각형 채우기) | `width × height ≤ 2³²−2` 확인, `fillRect`는 64비트로 잘라 냄 | `test_grid`, `tests/fuzz` |
| 배열 범위 초과 | 공개 함수는 경계 확인, `Unchecked` 접근은 내부 탐색 루프에만 | ASan 빌드 |
| 무한 · 과도한 탐색 | 탐색은 노드를 한 번만 닫아 종료가 보장되고, `maxExpansions` · `timeLimitMilliseconds` · 취소 플래그로 상한 | `test_pathfinding` |
| 메모리 고갈 | 경로 · Scratch 할당 실패는 `OutOfMemory`로 돌려줌, C ABI는 `std::bad_alloc`을 잡음 | 일부 (할당 실패 주입 시험은 미구현) |
| 경쟁 상태 · Use-after-free | 불변 Snapshot + `shared_ptr`, Job은 Snapshot 사본을 들고 감, 스케줄러 소멸자가 진행 중 작업을 취소 · 대기 | `tests/stress`, TSan(Linux) |
| C++ 예외 전파 | C ABI 모든 진입점에서 잡음 | `test_capi` |

## 정적 · 동적 검사

- 경고를 오류로(`NAVORYTA_WARNINGS_AS_ERRORS`) — MSVC `/W4`, GCC · Clang `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` 등.
- Sanitizer: `NAVORYTA_ENABLE_SANITIZERS=ON`(ASan + UBSan, MSVC는 ASan), TSan은 `linux-clang-tsan` 프리셋.
  실행 결과는 [DEVELOPMENT_CHECKLIST.md](DEVELOPMENT_CHECKLIST.md)에 플랫폼별로 기록합니다.
- 퍼징: `tests/fuzz/test_random_inputs.cpp`(고정 시드, 모든 CI에서) + libFuzzer 대상 `fuzz_world`(`NAVORYTA_BUILD_FUZZERS`).
