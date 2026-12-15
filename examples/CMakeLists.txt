# Navoryta 예제 — 모두 headless (콘솔 출력). 각 예제는 결과를 스스로 확인하고 실패하면 종료 코드 1 —
# NAVORYTA_BUILD_TESTS=ON 이면 ctest 라벨 "example" 로 함께 돌린다.
#
# navoryta_add_example(<이름> <파일> MODULES <모듈...>)
function(navoryta_add_example name file)
    cmake_parse_arguments(E "" "" "MODULES" ${ARGN})
    foreach(m IN LISTS E_MODULES)
        if(NOT TARGET Navoryta${m})
            message(STATUS "Navoryta example ${name}: skipped (module ${m} disabled)")
            return()
        endif()
    endforeach()
    set(t navoryta_example_${name})
    add_executable(${t} ${file})
    foreach(m IN LISTS E_MODULES)
        target_link_libraries(${t} PRIVATE Navoryta::${m})
    endforeach()
    target_link_libraries(${t} PRIVATE navoryta_warnings)
    if(NAVORYTA_BUILD_TESTS)
        add_test(NAME Example_${name} COMMAND ${t})
        set_tests_properties(Example_${name} PROPERTIES LABELS "example")
    endif()
endfunction()

navoryta_add_example(grid_path 01_grid_path.cpp MODULES Query)
navoryta_add_example(graph_3d 02_graph_3d.cpp MODULES Query)
navoryta_add_example(async_queries 03_async_queries.cpp MODULES Scheduler)
navoryta_add_example(agents 04_agents.cpp MODULES Agent)
if(TARGET NavorytaCAPI)
    enable_language(C)
    navoryta_add_example(c_abi 05_c_abi.c MODULES CAPI)
    if(TARGET navoryta_example_c_abi AND (NAVORYTA_ENABLE_SANITIZERS OR NAVORYTA_ENABLE_TSAN) AND NOT MSVC)
        # 새니타이저 런타임의 C++ 부분 (UBSan vptr · typeinfo) 이 libstdc++ 를 요구한다 — C++ 드라이버로 링크
        set_target_properties(navoryta_example_c_abi PROPERTIES LINKER_LANGUAGE CXX)
    endif()
endif()
# 06. Binary Package Consumer — 설치된 패키지만 쓰는 독립 프로젝트 (examples/06_package_consumer).
#     이 빌드에 포함하지 않는다: cmake -P tools/test_consumer.cmake 가 설치 → 별도 configure · build · 실행한다.
