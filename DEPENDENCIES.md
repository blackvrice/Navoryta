# 의존성

## 런타임 (설치 패키지에 들어가는 것)

| 이름 | 버전 | 라이선스 | 쓰는 곳 | 연결 |
|---|---|---|---|---|
| Axiontela | 0.1.0 (`axiontela.lock.json`, SHA-256 고정) | Axiontela 패키지 참조 | Core(Base · Math · Utility · Random · Time), Scheduler(Task) | 정적. 패키지 `deps/Axiontela`에 동봉 |
| C++ 표준 라이브러리 · Threads | 시스템 | 시스템 | 전체 | 동적 (MSVC는 `/MD`, Axiontela와 같아야 함) |

Navoryta 핵심 라이브러리는 이 외의 외부 라이브러리를 쓰지 않습니다. 패키지의 `share/doc/Navoryta/dependencies.json`과
`sbom.spdx.json`이 같은 내용을 기계가 읽을 수 있게 담습니다.

### 알려진 Axiontela 문제

- **Axiontela 0.1.0 Linux 정적 패키지는 PIC가 아닙니다**(PIE로 빌드 — `AxiontelaTask`의 `std::thread` 재배치 `R_X86_64_PC32`).
  그래서 그 패키지로는 `libnavoryta_c.so`를 링크할 수 없습니다. Navoryta는 구성 단계에서 실제 링크로 이를 확인하고 C ABI를
  정적 라이브러리로 만듭니다(경고 출력). 해결은 Axiontela 쪽(정적 패키지를 `CMAKE_POSITION_INDEPENDENT_CODE=ON`으로 빌드)이며,
  그 전에는 `NAVORYTA_AXIONTELA_MODE=SOURCE`로 공유 C ABI를 만들 수 있습니다(Navoryta가 Axiontela를 PIC로 빌드).

### Axiontela 사용 범위 (중복 구현을 피한 것)

| 기능 | Axiontela | Navoryta가 직접 만든 것 (이유) |
|---|---|---|
| 정수 · 부동소수 타입, `Vec2` · `Vec3`, `Error` · `Result` | 사용 | — |
| `Handle<Tag>` | 사용 | `SlotMap`(Axiontela에 세대 저장소가 없음 — Axiontela로 옮길 후보) |
| `JobSystem` · `parallelFor` | 사용 (자체 스레드 풀 없음) | — |
| `CounterRng` · `Fnv1a64` · 시계 | 사용 | — |
| 공간 색인 | 없음 | `PointGrid`(정적 점 색인). 0.2.0에서 범용 자료구조가 Axiontela에 생기면 옮깁니다 |

## 시험 · 도구 전용 (설치되지 않음)

| 이름 | 라이선스 | 위치 |
|---|---|---|
| doctest 2.5.0 | MIT | `tests/third_party/doctest` (저장소에 포함) |
| CMake ≥ 3.28, Ninja | BSD-3 · Apache-2.0 | 빌드 |

## 참고 · 비교 대상 (코드를 가져오지 않음)

명세 §8 · §29에 따른 검토입니다. 0.1.0은 아무것도 포함하지 않습니다.

| 라이브러리 | 라이선스 | 검토 결과 |
|---|---|---|
| Recast / Detour | zlib | 0.3.0 NavMesh에서 채택 또는 재구현을 결정합니다. zlib은 바이너리 배포에 고지 의무가 없고 호환성이 좋습니다. 유지보수 비용(코드 규모 · C++98 스타일 · 할당자 · 스레드 모델 차이)과 우리 Snapshot/Revision 모델에 맞추는 비용을 비교해 [ROADMAP.md](ROADMAP.md) 0.3.0 항목에 기록합니다 |
| RVO2 | Apache-2.0 | 0.5.0 Local Avoidance의 정확성 · 성능 비교 기준. 채택 시 NOTICE 고지 필요 |
| OpenSteer | MIT | Steering 동작 정의 참고 |
| Boost Graph Library | BSL-1.0 | 벤치마크 비교 기준 후보(의존성으로 쓰지 않음) |

벤치마크 비교는 같은 입력 · 알고리즘 · 하드웨어 · 컴파일 옵션일 때만 합니다. 0.1.0은 외부 라이브러리와의 비교 결과가 없습니다.
