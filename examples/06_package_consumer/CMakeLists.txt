# 06. Binary Package Consumer — Navoryta 소스 없이 설치된 바이너리 패키지만으로 빌드하는 독립 프로젝트.
#
#   cmake -S examples/06_package_consumer -B build/consumer -DCMAKE_PREFIX_PATH=<navoryta-설치-경로>
#   cmake --build build/consumer && ctest --test-dir build/consumer
#
# tools/test_consumer.cmake 가 설치 → 이 프로젝트 configure · build · 실행을 자동으로 한다.
cmake_minimum_required(VERSION 3.28)
project(NavorytaConsumer LANGUAGES C CXX)

if(NAVORYTA_LOCKFILE)
    # 잠금 파일 길 (tools/test_consumer.cmake -DLOCKFILE_MODE=ON): 패키지의 consumer/NavorytaDependency.cmake 가 받고 · 확인하고 · 푼다
    include("${NAVORYTA_DEPENDENCY_CMAKE}")
    navoryta_dependency(MODE PACKAGE LOCKFILE "${NAVORYTA_LOCKFILE}" COMPONENTS Core Query Agent)
else()
    find_package(Navoryta 0.1 CONFIG REQUIRED COMPONENTS Core Query Agent)
endif()
message(STATUS "Navoryta ${Navoryta_VERSION}: modules ${Navoryta_MODULES}")

add_executable(consumer_cpp main.cpp)
target_link_libraries(consumer_cpp PRIVATE Navoryta::Navoryta)

enable_testing()
add_test(NAME consumer_cpp COMMAND consumer_cpp)

if(TARGET Navoryta::CAPI)
    add_executable(consumer_c main.c)
    target_link_libraries(consumer_c PRIVATE Navoryta::CAPI)
    # 공유 C ABI 라이브러리를 실행 파일 옆에 (Windows 는 PATH 대신 같은 폴더에서 DLL 을 찾는다)
    get_target_property(_nav_capi_type Navoryta::CAPI TYPE)
    if(WIN32 AND _nav_capi_type STREQUAL "SHARED_LIBRARY")
        add_custom_command(TARGET consumer_c POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:Navoryta::CAPI> $<TARGET_FILE_DIR:consumer_c>)
    endif()
    add_test(NAME consumer_c COMMAND consumer_c)
endif()
if(BUILD_SHARED_LIBS OR Navoryta_SHARED_CXX)
    if(WIN32)
        add_custom_command(TARGET consumer_cpp POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:consumer_cpp> $<TARGET_FILE_DIR:consumer_cpp>
            COMMAND_EXPAND_LISTS)
    endif()
endif()
