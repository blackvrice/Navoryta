# 결정론

## 무엇을 보장하나

같은 바이너리 · 같은 입력(편집 순서, 질의, 시드, `dt`)이면 다음이 같습니다.

| 대상 | 조건 | 근거 |
|---|---|---|
| 동기 경로 질의 결과 (`points` · `nodes` · `cost`의 비트) | 항상 | 탐색 Tie Breaking `(f, h, node)` 전순서, 스레드별 Scratch |
| 무작위 점 질의 | 같은 `seed` | `axiontela::random::CounterRng` |
| 비동기 결과의 공개 시점 · 내용 | `SchedulingMode::Deterministic` | 아래 |
| Agent 위치 · 상태 | Deterministic 스케줄러 + 고정 `dt` | Agent 순회 순서 = 밀집 배열 순서(추가 · 삭제 연산 순서로만 결정) |

## Deterministic 스케줄링

- `update()`는 진행 중인 작업을 **모두 기다린 뒤** 결과를 공개합니다. 제출한 질의는 다음 `update()`에서 Completed가 됩니다.
- 디스패치 순서는 `(우선순위 내림차순, 제출 순번)`, 한 번에 `min(maxInFlight, maxDispatchPerUpdate)`개까지이며 인라인
  (Worker 0)에서도 같은 상한을 씁니다.
- 디스패치하는 질의는 모두 그 `update()` 시점의 같은 Snapshot을 봅니다.
- 따라서 Worker 0 · 1 · N의 결과가 같습니다. Throughput 모드는 지연이 더 짧지만 공개 시점이 Worker 수 · 부하에 따라 다릅니다.

## 부동소수

- GCC · Clang은 `-ffp-contract=off`(FMA 축약 금지). MSVC는 기본 `/fp:precise`(축약하지 않음).
- `-ffast-math` · `/fp:fast`는 쓰지 않습니다.
- 고정소수점 모드는 검토 대상입니다(0.9.0). 0.1.0의 Grid 비용은 정수(u8) × Area 배율(float)입니다.

## 검증 상태

| 항목 | 상태 | 시험 |
|---|---|---|
| 같은 플랫폼 · 반복 실행 동일 | VERIFIED (Windows x64 MSVC Debug · Release) | `tests/deterministic` |
| Worker 0 · 1 · 4 동일 | VERIFIED (같은 플랫폼) | `tests/deterministic`, `tests/unit/test_scheduler.cpp` |
| Windows x64 MSVC 19.44 ↔ Linux x64 GCC 14.2 (Release) | **일치 확인** — 두 시나리오 해시 `cf36049233bfa353` · `ef7b85af58d89343` | `tests/deterministic`, 벤치마크 Determinism 행 |
| 그 밖의 조합 (ARM64 · macOS · Clang · Debug ↔ Release) | **미검증** | CI가 `determinism-<platform>.txt`를 남깁니다. 비교 결과가 쌓이기 전에는 보장하지 않습니다 |

플랫폼 간 일치는 libm(`sqrt`는 IEEE 정확하지만 다른 함수는 아님) · 컴파일러 최적화 차이로 깨질 수 있습니다.
0.1.0 탐색 경로는 `sqrt`와 사칙연산만 쓰고 `-ffp-contract=off`(FMA 합치기 금지)로 빌드합니다. 위 x64 두 조합은 실제로 일치했지만, 확인하지 않은 조합은 보장으로 적지 않습니다.
