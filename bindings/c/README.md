# C 바인딩

C ABI는 바인딩 계층 없이 `include/navoryta/capi/navoryta.h` 하나로 제공합니다(`Navoryta::CAPI`, 라이브러리 `navoryta_c`).

- 규칙 · 호환 정책: [docs/ABI_POLICY.md](../../docs/ABI_POLICY.md)
- 함수 개요: [API.md §7](../../API.md#7-c-abi)
- 예제: [examples/05_c_abi.c](../../examples/05_c_abi.c), 패키지 소비: [examples/06_package_consumer/main.c](../../examples/06_package_consumer/main.c)

다른 언어(C# · Python · Rust · Nova)의 바인딩은 이 헤더를 그대로 옮기면 됩니다. 구조체는 `*_init()`으로 초기화하고
`struct_size`를 바꾸지 마십시오.
