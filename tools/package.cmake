# 바이너리 패키지 (GitHub Releases) — Debug + Release 를 한 접두에 설치하고 Axiontela 를 deps/ 에 함께 넣어 압축 · 체크섬.
#   cmake -DBUILD_DIR=build/windows-msvc -DPLATFORM=windows-x64-msvc [-DOUT_DIR=dist] [-DCONFIGS="Debug;Release"]
#         [-DBUNDLE_AXIONTELA=ON] -P tools/package.cmake
# 결과: <OUT_DIR>/Navoryta-<ver>-<platform>-<static|shared>.(zip|tar.gz) + .sha256,
#       패키지 안 checksums.sha256 (파일별) · sbom.spdx.json (SPDX 2.3).
# 한 패키지에 Debug (접미사 d) 와 Release 가 함께 들어간다. static/shared 는 C++ 모듈의 링크 방식이다
# (C ABI navoryta_c 는 NAVORYTA_CAPI_SHARED 에 따라 공유 라이브러리).
# 플랫폼 이름 규칙은 Axiontela 와 같다: <os>-<arch>-<compiler> (windows-x64-msvc · linux-x64-gnu · macos-arm64-appleclang).
cmake_minimum_required(VERSION 3.28)
if(NOT BUILD_DIR OR NOT PLATFORM)
    message(FATAL_ERROR "BUILD_DIR and PLATFORM are required")
endif()
get_filename_component(_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
get_filename_component(BUILD_DIR "${BUILD_DIR}" ABSOLUTE BASE_DIR "${_root}")
if(NOT OUT_DIR)
    set(OUT_DIR "${_root}/dist")
endif()
get_filename_component(OUT_DIR "${OUT_DIR}" ABSOLUTE BASE_DIR "${_root}")
if(NOT CONFIGS)
    set(CONFIGS Debug Release)
endif()
if(NOT DEFINED BUNDLE_AXIONTELA)
    set(BUNDLE_AXIONTELA ON)
endif()
file(STRINGS "${_root}/VERSION" _ver LIMIT_COUNT 1)
if(NOT LINKAGE)
    file(STRINGS "${BUILD_DIR}/CMakeCache.txt" _shared REGEX "^NAVORYTA_BUILD_SHARED:")
    if(_shared MATCHES "=(ON|TRUE|1)$")
        set(LINKAGE shared)
    else()
        set(LINKAGE static)
    endif()
endif()
set(_name "Navoryta-${_ver}-${PLATFORM}-${LINKAGE}")
set(_stage "${OUT_DIR}/${_name}")
file(REMOVE_RECURSE "${_stage}")
file(MAKE_DIRECTORY "${OUT_DIR}")

foreach(c IN LISTS CONFIGS)
    execute_process(COMMAND ${CMAKE_COMMAND} --build "${BUILD_DIR}" --config ${c} RESULT_VARIABLE r)
    if(r)
        message(FATAL_ERROR "build ${c} failed")
    endif()
    execute_process(COMMAND ${CMAKE_COMMAND} --install "${BUILD_DIR}" --config ${c} --prefix "${_stage}" RESULT_VARIABLE r)
    if(r)
        message(FATAL_ERROR "install ${c} failed — configure with -DNAVORYTA_INSTALL=ON")
    endif()
endforeach()

if(BUNDLE_AXIONTELA)
    file(STRINGS "${BUILD_DIR}/CMakeCache.txt" _ax REGEX "^Axiontela_DIR:")
    string(REGEX REPLACE "^Axiontela_DIR:[A-Z]+=" "" _ax "${_ax}")
    get_filename_component(_axroot "${_ax}/../../.." ABSOLUTE)
    if(NOT EXISTS "${_axroot}/lib/cmake/Axiontela/AxiontelaConfig.cmake")
        message(FATAL_ERROR "Axiontela package not found at ${_axroot} (SOURCE mode builds cannot bundle — use -DBUNDLE_AXIONTELA=OFF)")
    endif()
    file(COPY "${_axroot}/" DESTINATION "${_stage}/deps/Axiontela")
endif()

# SBOM (SPDX 2.3, 최소 구성 — 패키지와 번들된 의존성)
string(TIMESTAMP _now "%Y-%m-%dT%H:%M:%SZ" UTC)
file(READ "${_root}/axiontela.lock.json" _lock)
string(JSON _axver GET "${_lock}" sdks Axiontela version)
string(UUID _uuid NAMESPACE 6ba7b811-9dad-11d1-80b4-00c04fd430c8 NAME "${_name}-${_now}" TYPE SHA1)
file(WRITE "${_stage}/sbom.spdx.json" "{
  \"spdxVersion\": \"SPDX-2.3\",
  \"dataLicense\": \"CC0-1.0\",
  \"SPDXID\": \"SPDXRef-DOCUMENT\",
  \"name\": \"${_name}\",
  \"documentNamespace\": \"https://github.com/blackvrice/Navoryta/spdx/${_uuid}\",
  \"creationInfo\": { \"created\": \"${_now}\", \"creators\": [\"Tool: navoryta-tools/package.cmake\"] },
  \"packages\": [
    { \"name\": \"Navoryta\", \"SPDXID\": \"SPDXRef-Navoryta\", \"versionInfo\": \"${_ver}\",
      \"downloadLocation\": \"https://github.com/blackvrice/Navoryta\", \"licenseConcluded\": \"MIT\",
      \"licenseDeclared\": \"MIT\", \"copyrightText\": \"NOASSERTION\", \"filesAnalyzed\": false },
    { \"name\": \"Axiontela\", \"SPDXID\": \"SPDXRef-Axiontela\", \"versionInfo\": \"${_axver}\",
      \"downloadLocation\": \"https://github.com/blackvrice/Axiontela\", \"licenseConcluded\": \"NOASSERTION\",
      \"licenseDeclared\": \"NOASSERTION\", \"copyrightText\": \"NOASSERTION\", \"filesAnalyzed\": false }
  ],
  \"relationships\": [
    { \"spdxElementId\": \"SPDXRef-DOCUMENT\", \"relationshipType\": \"DESCRIBES\", \"relatedSpdxElement\": \"SPDXRef-Navoryta\" },
    { \"spdxElementId\": \"SPDXRef-Navoryta\", \"relationshipType\": \"DEPENDS_ON\", \"relatedSpdxElement\": \"SPDXRef-Axiontela\" }
  ]
}
")

# 파일별 체크섬
file(GLOB_RECURSE _files RELATIVE "${_stage}" "${_stage}/*")
list(SORT _files)
set(_sums "")
foreach(f IN LISTS _files)
    if(NOT f STREQUAL "checksums.sha256")
        file(SHA256 "${_stage}/${f}" h)
        string(APPEND _sums "${h}  ${f}\n")
    endif()
endforeach()
# sha256sum -c 가 읽도록 LF 로 쓴다 (Windows 의 file(WRITE) 는 CRLF)
file(CONFIGURE OUTPUT "${_stage}/checksums.sha256" CONTENT "${_sums}" @ONLY NEWLINE_STYLE UNIX)

if(PLATFORM MATCHES "^windows")
    set(_archive "${OUT_DIR}/${_name}.zip")
    set(_fmt zip)
    set(_mode cf)
else()
    set(_archive "${OUT_DIR}/${_name}.tar.gz")
    set(_fmt gnutar)
    set(_mode cfz) # z 가 없으면 이름만 .tar.gz 인 비압축 tar 가 된다
endif()
file(REMOVE "${_archive}")
execute_process(COMMAND ${CMAKE_COMMAND} -E tar ${_mode} "${_archive}" --format=${_fmt} "${_name}" WORKING_DIRECTORY "${OUT_DIR}"
    RESULT_VARIABLE r)
if(r)
    message(FATAL_ERROR "archive failed")
endif()
file(SHA256 "${_archive}" h)
get_filename_component(_an "${_archive}" NAME)
file(CONFIGURE OUTPUT "${_archive}.sha256" CONTENT "${h}  ${_an}\n" @ONLY NEWLINE_STYLE UNIX)
file(SIZE "${_archive}" _size)
message(STATUS "package: ${_archive} (${_size} bytes)\nsha256: ${h}")
