# Nova 바인딩 — 상태: 요구 사항만 (미검증)

Nova(blackvrice/nova, Rust로 구현된 컴파일러)의 FFI 현황을 0.1.0 작업 시점에 분석한 결과입니다.

## 분석 결과

| 항목 | 상태 |
|---|---|
| FFI 설계 문서 (NOVA-105 ‥ 113, `docs/development-v0.1/FFI_TYPES.md`) | Draft (D16 · D17) |
| 코드 생성 `c_abi.rs` | 스칼라 인수 · 반환의 C 시그니처만, 대상 `WindowsX64Msvc` · `LinuxX64Gnu` |
| `foreign` 함수 호출 | 언어 단계(README P01‥P23)에 없음 — 구현 · 승인되지 않음 |
| 포인터 · 구조체 · 콜백 전달 | 없음 |

따라서 0.1.0은 Nova에서 Navoryta를 호출하는 **실제 예제 · 시험을 만들 수 없습니다**. 가짜 시험으로 대체하지 않습니다.

## Navoryta C ABI가 미리 맞춰 둔 것

- 고정 폭 정수와 `float` · `double`만 사용(`size_t` 너비를 가정하지 않음).
- 불리언은 `int32_t`(`navoryta_bool`) — Nova `bool`의 C 표현이 정해지지 않았기 때문.
- 열거형 인수는 `uint32_t`, 식별자는 `uint64_t`(0 = 없음) — 대부분의 호출이 스칼라만으로 가능합니다.
- 구조체는 `struct_size` 버전 칸으로 시작하고 `*_init()`이 기본값을 채움.

## Nova 쪽에 필요한 기능 (우선순위)

1. `foreign "C"` 함수 선언과 호출(스칼라만) — `navoryta_version_string` 제외 대부분의 질의 함수가 이것만으로 가능합니다:
   `navoryta_world_add_grid_layer`는 구조체 포인터가 필요하므로 2단계.
2. 불투명 포인터 타입(`navoryta_world*` 등)의 전달 · 보관.
3. C 호환 구조체 레이아웃(`repr(C)` 상당) — `*_desc` · `*_info` · `navoryta_query_filter`(64 float 배열).
4. 출력 포인터 인수(`uint64_t*`, `float[3]`).
5. 공유 라이브러리 링크 지정(`navoryta_c`).

1‥2가 구현되면 `bindings/nova/`에 최소 예제(컨텍스트 생성 → World → 버전 조회)와 시험을 추가하고, 이 문서의 상태를 바꿉니다.
