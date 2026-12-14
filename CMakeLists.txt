cmake_minimum_required(VERSION 3.28)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" _navoryta_version LIMIT_COUNT 1)
project(Navoryta VERSION ${_navoryta_version} DESCRIPTION "High-Performance Cross-Platform Navigation SDK" LANGUAGES CXX)

# Navoryta — 독립 C++23 Navigation SDK. ARCHITECTURE.md
#
# 타깃 (모듈 그래프의 단일 진실원: cmake/NavorytaModules.cmake)
#   Navoryta::Core         공통 타입 · Handle/SlotMap · CoW 청크 배열 · 휴리스틱 수식 · 기하 · 점 색인
#   Navoryta::Graph        불변 CSR 그래프 (3D 노드)                                   (Core)
#   Navoryta::Grid         2D Grid (청크 CoW)                                           (Core)
#   Navoryta::Pathfinding  A* · Weighted A* · Dijkstra · 휴리스틱 · 직선 검사          (Graph, Grid)
#   Navoryta::Obstacle     장애물 모양 · 겹침 판정                                     (Core)
#   Navoryta::World        Navigation World · Snapshot · Revision                       (Graph, Grid, Obstacle)
#   Navoryta::Query        통합 Navigation 질의                                         (World, Pathfinding)
#   Navoryta::Scheduler    비동기 Path Query (Axiontela JobSystem)                     (Query)
#   Navoryta::Agent        Navigation Agent                                             (Scheduler)
#   Navoryta::CAPI         C ABI (navoryta_*) — 공유 라이브러리 navoryta_c              (전부, PRIVATE)
#   Navoryta::Navoryta     켜진 모든 C++ 모듈
#
# Axiontela 는 필수 의존성 — cmake/AxiontelaDependency.cmake (PACKAGE 기본 · SYSTEM · SOURCE).

set(NAVORYTA_IS_TOP_LEVEL ${PROJECT_IS_TOP_LEVEL})
option(NAVORYTA_BUILD_TESTS "Build Navoryta tests" ${NAVORYTA_IS_TOP_LEVEL})
option(NAVORYTA_BUILD_EXAMPLES "Build Navoryta examples" ${NAVORYTA_IS_TOP_LEVEL})
option(NAVORYTA_BUILD_BENCHMARKS "Build Navoryta benchmarks" ${NAVORYTA_IS_TOP_LEVEL})
option(NAVORYTA_BUILD_SHARED "Build the C++ modules as shared libraries (same as BUILD_SHARED_LIBS)" OFF)
option(NAVORYTA_ENABLE_CAPI "Build the C ABI (navoryta_c)" ON)
option(NAVORYTA_ENABLE_MULTITHREADING "Let PathScheduler run queries on an Axiontela JobSystem (OFF = always inline)" ON)
option(NAVORYTA_ENABLE_DETERMINISM "Default PathScheduler to deterministic result ordering" OFF)
option(NAVORYTA_ENABLE_PROFILING "Measure per-query compute time (PathResult::computeMilliseconds)" ON)
option(NAVORYTA_ENABLE_SANITIZERS "ASan (+UBSan on GCC/Clang)" OFF)
option(NAVORYTA_ENABLE_TSAN "ThreadSanitizer (GCC/Clang)" OFF)
option(NAVORYTA_ENABLE_LTO "Interprocedural optimization for Release builds" OFF)
option(NAVORYTA_INSTALL "Generate install rules" ON)
option(NAVORYTA_WARNINGS_AS_ERRORS "Treat warnings as errors" OFF)
set(NAVORYTA_AXIONTELA_MODE "PACKAGE" CACHE STRING "Axiontela dependency mode: PACKAGE | SYSTEM | SOURCE")
set(NAVORYTA_AXIONTELA_SOURCE_DIR "${PROJECT_SOURCE_DIR}/../Axiontela" CACHE PATH "Axiontela checkout (SOURCE mode)")

# 아직 구현되지 않은 모듈의 옵션 — 켜면 조용히 무시하지 않고 구성 단계에서 멈춘다 (ROADMAP.md).
foreach(_opt_ver NAVMESH:0.3.0 NAVVOLUME:0.7.0 FLOWFIELD:0.6.0 CROWD:0.6.0 STREAMING:0.7.0 SIMD:0.8.0)
    string(REPLACE ":" ";" _pv "${_opt_ver}")
    list(GET _pv 0 _opt)
    list(GET _pv 1 _ver)
    option(NAVORYTA_ENABLE_${_opt} "Planned for Navoryta ${_ver} — not implemented in ${PROJECT_VERSION}" OFF)
    if(NAVORYTA_ENABLE_${_opt})
        message(FATAL_ERROR "NAVORYTA_ENABLE_${_opt}: not implemented in Navoryta ${PROJECT_VERSION} (planned for ${_ver}, see ROADMAP.md)")
    endif()
endforeach()

if(NAVORYTA_BUILD_SHARED)
    set(BUILD_SHARED_LIBS ON)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(cmake/NavorytaCompilerSettings.cmake)
include(cmake/AxiontelaDependency.cmake)
include(cmake/NavorytaModules.cmake)

# 모든 코드는 PIC — 정적 C++ 모듈을 공유 C ABI 라이브러리 (navoryta_c) 에 넣는다 (SOURCE 모드의 Axiontela 포함).
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
find_package(Threads REQUIRED)
axiontela_dependency(
    MODE ${NAVORYTA_AXIONTELA_MODE}
    LOCKFILE "${PROJECT_SOURCE_DIR}/axiontela.lock.json"
    SOURCE_DIR "${NAVORYTA_AXIONTELA_SOURCE_DIR}"
    COMPONENTS Base Math Utility Random Time Task)

# --- 공유 C ABI 와 Axiontela 정적 패키지 ---------------------------------------------------------------------
# POSIX 에서 libnavoryta_c.so 는 Axiontela 정적 라이브러리를 품는다. 그 패키지가 PIC 가 아니면 (Axiontela 0.1.0
# linux-x64-gnu 는 PIE — AxiontelaTask 의 std::thread 재배치) 링크가 실패하므로, 구성 단계에서 실제로 공유 라이브러리를
# 링크해 보고 안 되면 C ABI 를 정적 라이브러리 (navoryta_c_static) 로 만든다. 조용히 바꾸지 않고 경고한다.
if(((NAVORYTA_ENABLE_CAPI AND NAVORYTA_CAPI_SHARED) OR NAVORYTA_BUILD_SHARED) AND NOT WIN32
    AND NOT NAVORYTA_AXIONTELA_MODE STREQUAL "SOURCE")
    if(NOT DEFINED NAVORYTA_AXIONTELA_PIC_OK)
        set(_probe "${PROJECT_BINARY_DIR}/_probe/axiontela-pic")
        file(WRITE "${_probe}/src/CMakeLists.txt" "cmake_minimum_required(VERSION 3.28)\nproject(p CXX)\n"
            "set(CMAKE_CXX_STANDARD 23)\nfind_package(Threads REQUIRED)\n"
            "find_package(Axiontela CONFIG REQUIRED COMPONENTS Base Task)\n"
            "add_library(p SHARED p.cpp)\ntarget_link_libraries(p PRIVATE Axiontela::Task)\n"
            "target_link_options(p PRIVATE -Wl,--no-undefined)\n")
        file(WRITE "${_probe}/src/p.cpp" "#include <axiontela/task/JobSystem.hpp>\n"
            "extern \"C\" int probe() { axiontela::JobSystem js(1u); return 0; }\n")
        try_compile(NAVORYTA_AXIONTELA_PIC_OK PROJECT p SOURCE_DIR "${_probe}/src" BINARY_DIR "${_probe}/build"
            CMAKE_FLAGS "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}" "-DAxiontela_DIR=${Axiontela_DIR}"
                        "-DCMAKE_BUILD_TYPE=Release" "-DCMAKE_PREFIX_PATH=${CMAKE_PREFIX_PATH}"
            OUTPUT_VARIABLE _probe_out)
        set(NAVORYTA_AXIONTELA_PIC_OK ${NAVORYTA_AXIONTELA_PIC_OK} CACHE INTERNAL "")
        if(NOT NAVORYTA_AXIONTELA_PIC_OK)
            file(WRITE "${_probe}/output.log" "${_probe_out}")
        endif()
    endif()
    if(NOT NAVORYTA_AXIONTELA_PIC_OK AND NAVORYTA_BUILD_SHARED)
        message(FATAL_ERROR "Navoryta: NAVORYTA_BUILD_SHARED=ON needs a PIC Axiontela, but the package (${Axiontela_DIR}) "
            "cannot be linked into a shared library. Use -DNAVORYTA_AXIONTELA_MODE=SOURCE (see DEPENDENCIES.md).")
    endif()
    if(NOT NAVORYTA_AXIONTELA_PIC_OK)
        message(WARNING "Navoryta: the Axiontela package (${Axiontela_DIR}) cannot be linked into a shared library "
            "(not built as PIC — see ${PROJECT_BINARY_DIR}/_probe/axiontela-pic/output.log). "
            "Building the C ABI as a static library (navoryta_c_static) instead. "
            "Use NAVORYTA_AXIONTELA_MODE=SOURCE or a PIC Axiontela package for libnavoryta_c.so.")
        set(NAVORYTA_CAPI_SHARED OFF)
    endif()
endif()

# --- 버전 헤더 ---------------------------------------------------------------
set(NAVORYTA_GENERATED_INCLUDE_DIR "${PROJECT_BINARY_DIR}/generated/include")
if(NOT DEFINED NAVORYTA_GIT_COMMIT)
    find_package(Git QUIET)
    set(NAVORYTA_GIT_COMMIT "unknown")
    if(GIT_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE NAVORYTA_GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(NOT NAVORYTA_GIT_COMMIT)
            set(NAVORYTA_GIT_COMMIT "unknown")
        endif()
    endif()
endif()
configure_file(cmake/Version.hpp.in "${NAVORYTA_GENERATED_INCLUDE_DIR}/navoryta/core/Version.hpp" @ONLY)

# --- 모듈 ------------------------------------------------------------------------
navoryta_resolve_modules()
navoryta_add_modules()

message(STATUS "Navoryta ${PROJECT_VERSION}: modules = ${NAVORYTA_ENABLED_MODULES}; multithreading = ${NAVORYTA_ENABLE_MULTITHREADING}")

if(NAVORYTA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(NAVORYTA_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
if(NAVORYTA_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()
if(NAVORYTA_INSTALL)
    include(cmake/NavorytaInstall.cmake)
endif()
