# Navoryta 벤치마크 — 외부 라이브러리 없음. Release 로 돌린다:
#   build.cmd --build --preset windows-msvc-release --target navoryta_bench
#   build\windows-msvc\bin\Release\navoryta_bench.exe --json bench.json
set(_needed Agent CAPI)
foreach(m IN LISTS _needed)
    if(NOT TARGET Navoryta${m})
        message(STATUS "Navoryta benchmarks: skipped (module ${m} disabled)")
        return()
    endif()
endforeach()

add_executable(navoryta_bench bench_main.cpp)
target_include_directories(navoryta_bench PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_link_libraries(navoryta_bench PRIVATE Navoryta::Agent Navoryta::CAPI navoryta_warnings)
if(WIN32)
    target_link_libraries(navoryta_bench PRIVATE psapi)
endif()
if(NAVORYTA_BUILD_TESTS)
    # 연기 시험: 아주 짧게 돌려 깨지지 않는지만 본다 (수치는 보지 않는다)
    add_test(NAME BenchmarkSmoke COMMAND navoryta_bench --quick --min-time 0.002)
    set_tests_properties(BenchmarkSmoke PROPERTIES LABELS "smoke" TIMEOUT 900)
endif()
