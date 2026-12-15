# 패키징 · 배포

## 패키지 이름

`Navoryta-<버전>-<os>-<arch>-<compiler>-<static|shared>.(zip|tar.gz)` — 예: `Navoryta-0.1.0-windows-x64-msvc-static.zip`.
플랫폼 부분은 Axiontela와 같은 규칙입니다(`windows-x64-msvc` · `windows-arm64-msvc` · `linux-x64-gnu` · `linux-arm64-gnu` ·
`macos-arm64-appleclang` · `macos-x64-appleclang`). 한 패키지에 Debug(파일 이름 접미사 `d`)와 Release가 함께 들어갑니다.
`static/shared`는 C++ 모듈 라이브러리의 형태입니다. C ABI는 기본적으로 공유 라이브러리 `navoryta_c`(`NAVORYTA_CAPI_SHARED=ON`)이지만,
Linux · macOS에서 Axiontela 정적 패키지가 공유 라이브러리에 들어갈 수 없으면(PIC 아님 — Axiontela 0.1.0 `linux-x64-gnu`가 그렇습니다)
구성 단계의 링크 시험이 이를 알아내고 경고와 함께 정적 `navoryta_c_static`으로 만듭니다. 소비자는 어느 쪽이든 `Navoryta::CAPI`를 링크합니다.

## 내용

```
include/navoryta/...                 공개 C++ 헤더 + capi/navoryta.h (C) + 생성된 core/Version.hpp
lib/Navoryta<Module>[d].lib|.a       C++ 모듈 (정적) — shared 패키지는 bin/*.dll · lib/*.so|.dylib + import library
bin|lib/navoryta_c[d].dll|.so|.dylib C ABI (+ Windows import library, Debug PDB) — 위 예외면 lib/libnavoryta_c_static[d].a
lib/cmake/Navoryta/                  NavorytaConfig · ConfigVersion · Targets(-debug|-release)
lib/cmake/Navoryta/consumer/         NavorytaDependency.cmake · AxiontelaDependency.cmake (소비자용)
deps/Axiontela/                      빌드에 쓴 Axiontela 패키지 사본
share/doc/Navoryta/                  LICENSE · VERSION · dependencies.json (의존성 · ABI 목록) · README · CHANGELOG · ROADMAP · docs/
sbom.spdx.json                       SPDX 2.3
checksums.sha256                     파일별 SHA-256
```

내부 구현 소스(`src/`)는 들어가지 않습니다. 압축 파일 옆에 `<archive>.sha256`이 함께 나옵니다.

## 만들기

```powershell
build.cmd --preset windows-msvc
cmake -DBUILD_DIR=build/windows-msvc -DPLATFORM=windows-x64-msvc -P tools/package.cmake      # dist/ 에 생성
cmake -DBUILD_DIR=build/windows-msvc -DCONFIG=Release -P tools/test_consumer.cmake            # 설치본 소비 검증
cmake -DBUILD_DIR=build/windows-msvc -DCONFIG=Release -DARCHIVE=dist/Navoryta-0.1.0-windows-x64-msvc-static.zip -P tools/test_consumer.cmake                    # 압축 파일만
cmake -DBUILD_DIR=build/windows-msvc -DCONFIG=Release -DARCHIVE=dist/Navoryta-0.1.0-windows-x64-msvc-static.zip -DLOCKFILE_MODE=ON -P tools/test_consumer.cmake # 잠금 파일 · 소비자 도구
```

`tools/package.cmake`는 Debug · Release를 빌드 · 설치하고 Axiontela 패키지를 `deps/`로 복사한 뒤 SBOM · 체크섬 · 압축을 만듭니다.
Axiontela를 SOURCE 모드로 빌드했다면 `-DBUNDLE_AXIONTELA=OFF`가 필요합니다(이 경우 소비자가 Axiontela를 따로 찾아야 함).

## 소비

- `find_package(Navoryta 0.1 CONFIG REQUIRED)` — `CMAKE_PREFIX_PATH`에 압축을 푼 경로. Axiontela는 `deps/`에서 자동으로 찾습니다.
- C ABI만 쓰는 소비자는 `-DNAVORYTA_C_ONLY=ON`으로 Axiontela 찾기를 건너뛰고 `Navoryta::CAPI`만 링크할 수 있습니다.
- 잠금 파일 기반 내려받기 · SHA-256 검증은 [INTEGRATION.md §3](INTEGRATION.md#3-바이너리-패키지-소비).

## 릴리스 (GitHub Actions)

`.github/workflows/ci.yml`: push · PR마다 플랫폼 행렬 빌드 · 시험 · 패키징 · 소비자 검증, `v*` 태그에서 모든 패키지와
`.sha256`을 모아 GitHub Release 초안을 만듭니다. 릴리스 게시(초안 → 공개)는 사람이 확인한 뒤 합니다.
