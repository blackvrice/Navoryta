# API · ABI 정책

## 버전

- SDK 버전은 Semantic Versioning(`VERSION` 파일). 0.x 동안은 **마이너 버전이 호환 경계**입니다.
- C++ ABI: 모든 심볼이 인라인 네임스페이스 `navoryta::abi_v<MAJOR>_<MINOR>`(생성 헤더 `navoryta/core/Version.hpp`의
  `NAVORYTA_ABI_NAMESPACE`)에 있습니다. 서로 다른 마이너의 라이브러리를 섞으면 링크 단계에서 실패합니다(조용한 ODR 위반 대신).
- C ABI: `NAVORYTA_C_ABI_VERSION = (MAJOR << 16) | MINOR`(헤더)와 `navoryta_abi_version()`(라이브러리).
  `navoryta_check_abi(NAVORYTA_C_ABI_VERSION)`은 MAJOR가 같을 때 참이며, 0.x 동안은 MINOR까지 같아야 합니다
  (0.x의 마이너는 호환 경계). 1.0 이후에는 MAJOR만 비교합니다.
- CMake 패키지: `NavorytaConfigVersion.cmake`는 `SameMinorVersion`(1.0 이후 `SameMajorVersion`).

## C ABI 규칙 (바꾸지 않는 것)

1. 함수는 지우거나 시그니처를 바꾸지 않습니다. 새 동작은 새 함수로 추가합니다.
2. 열거값은 바꾸거나 재사용하지 않고 끝에 추가만 합니다(`PathStatus` · `FailureReason` · `AgentState`의 C++ 값과 같음).
3. 구조체는 첫 칸이 `uint32_t struct_size`이고 **끝에만** 칸을 추가합니다.
   - 입력: 라이브러리는 `min(struct_size, 자기 sizeof)`만 읽고 나머지는 기본값을 씁니다. `struct_size == 0`은 거부.
     (0.1.0이 첫 C ABI라 0.1.0보다 작은 구조체도 "아는 앞부분 + 기본값"으로 처리합니다.)
   - 출력: 호출자가 준 `struct_size`까지만 씁니다(옛 호출자의 버퍼를 넘지 않음).
   - `navoryta_query_filter`는 크기가 고정(64 Area)이라 `struct_size`가 없습니다. Area 수를 늘리면 새 구조체를 만듭니다.
4. 고정 폭 정수(`uint32_t` · `uint64_t` · `int32_t`) · `float` · `double`만 씁니다. `size_t` · `bool` · `enum` 타입 인수는
   쓰지 않습니다(열거값은 `uint32_t`로 주고받음).
5. 호출 규약은 플랫폼 기본(C 선언)입니다. Windows x64 · ARM64, System V x86-64 · AArch64는 각각 하나의 규약만 있습니다.
6. C++ 예외는 경계를 넘지 않습니다(모든 진입점이 잡아 `NAVORYTA_ERROR_INTERNAL` · `OUT_OF_MEMORY`로 변환).
7. 소유권: `*_create`가 만든 것은 같은 라이브러리의 `*_destroy`로만 해제합니다. 라이브러리가 돌려준 문자열은 정적이거나
   (버전 · 결과 이름) 다음 실패까지 유효합니다(`navoryta_last_error`, 스레드별).

## 시험

- `tests/unit/test_capi.c`: 순수 C(C11)로 헤더를 컴파일하고 기본 흐름을 실행합니다.
- `tests/unit/test_capi.cpp`: `struct_size` 앞뒤 호환(작은 입력 · 작은 출력), 잘못된 Handle · NULL · 잘못된 열거값.
- `tests/fuzz/test_random_inputs.cpp`: 무작위 식별자 · NaN · 큰 정수로 C 함수를 호출해 크래시가 없는지 확인.
- 0.1.0에는 이전 C ABI가 없으므로 "옛 바이너리와 새 라이브러리" 조합 시험은 0.2.0부터 추가합니다(미검증).

## C++ API

- 0.x 동안 마이너마다 바뀔 수 있습니다. 바뀐 내용은 [CHANGELOG.md](../CHANGELOG.md)에 적습니다.
- 공개 헤더는 `include/navoryta/`뿐입니다. `src/` 내부 헤더에 의존하지 마십시오.
- 0.9.0에서 API 동결 후보를 만들고, 1.0.0부터 메이저 버전 안에서 소스 호환을 지킵니다.
