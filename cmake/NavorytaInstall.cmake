# 설치 규칙 · CMake 패키지 (find_package(Navoryta CONFIG)).
#
#   <prefix>/include/navoryta/...                공개 헤더 (+ 생성된 core/Version.hpp)
#   <prefix>/lib/Navoryta<Module>[d].lib|.a      C++ 모듈 (정적 기본 · BUILD_SHARED_LIBS 면 공유)
#   <prefix>/bin|lib/navoryta_c[d].dll|.so|.dylib  C ABI
#   <prefix>/lib/cmake/Navoryta/                 NavorytaConfig · ConfigVersion · Targets(-<config>)
#   <prefix>/share/doc/Navoryta/                 LICENSE · 문서 · 의존성 목록 (dependencies.json)
#
# Debug · Release 를 같은 접두에 차례로 설치하면 한 패키지에 두 구성이 함께 들어간다 (Debug 는 접미사 d).

set(NAVORYTA_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/Navoryta" CACHE STRING "Install dir for CMake package files")

set(_nav_targets ${NAVORYTA_ALL_TARGETS} NavorytaAll)
if(TARGET NavorytaCAPI)
    list(APPEND _nav_targets NavorytaCAPI)
endif()

install(TARGETS ${_nav_targets}
    EXPORT NavorytaTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Development
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Runtime
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Runtime
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

# 헤더: 켜진 모듈의 헤더만이 아니라 전부 (헤더 간 포함 관계가 모듈 경계를 넘지 않게 모듈 그래프로 검사한다 — tools/check_module_deps.cmake)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/navoryta" DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} COMPONENT Development
    FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h")
install(FILES "${NAVORYTA_GENERATED_INCLUDE_DIR}/navoryta/core/Version.hpp"
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/navoryta/core COMPONENT Development)

# MSVC: 디버그 정보 (정적 라이브러리는 컴파일 PDB, 공유 라이브러리는 링크 PDB)
if(MSVC)
    install(DIRECTORY "${PROJECT_BINARY_DIR}/pdb/Debug/" DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Development
        CONFIGURATIONS Debug OPTIONAL FILES_MATCHING PATTERN "*.pdb")
    foreach(t IN LISTS _nav_targets)
        get_target_property(_type ${t} TYPE)
        if(_type STREQUAL "SHARED_LIBRARY")
            install(FILES "$<TARGET_PDB_FILE:${t}>" DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Development
                CONFIGURATIONS Debug RelWithDebInfo OPTIONAL)
        endif()
    endforeach()
endif()

install(EXPORT NavorytaTargets NAMESPACE Navoryta:: DESTINATION ${NAVORYTA_INSTALL_CMAKEDIR} COMPONENT Development)

# 소비자가 같은 Axiontela 를 찾도록 잠금 버전 · 플랫폼을 Config 에 적는다
file(READ "${PROJECT_SOURCE_DIR}/axiontela.lock.json" _lock)
string(JSON NAVORYTA_AXIONTELA_VERSION GET "${_lock}" sdks Axiontela version)
get_target_property(NAVORYTA_BUILD_SHARED_CXX NavorytaCore TYPE)
if(NAVORYTA_BUILD_SHARED_CXX STREQUAL "SHARED_LIBRARY")
    set(NAVORYTA_BUILD_SHARED_CXX ON)
else()
    set(NAVORYTA_BUILD_SHARED_CXX OFF)
endif()
set(NAVORYTA_PACKAGE_MODULES "${NAVORYTA_ENABLED_MODULES}")

configure_package_config_file("${PROJECT_SOURCE_DIR}/cmake/NavorytaConfig.cmake.in"
    "${PROJECT_BINARY_DIR}/NavorytaConfig.cmake"
    INSTALL_DESTINATION ${NAVORYTA_INSTALL_CMAKEDIR})
# 0.x: 마이너가 같아야 호환 (0.1 ↔ 0.2 는 ABI · API 가 바뀔 수 있다). 1.0 이후 SameMajorVersion 로 바꾼다
write_basic_package_version_file("${PROJECT_BINARY_DIR}/NavorytaConfigVersion.cmake"
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMinorVersion)
install(FILES "${PROJECT_BINARY_DIR}/NavorytaConfig.cmake" "${PROJECT_BINARY_DIR}/NavorytaConfigVersion.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/AxiontelaDependency.cmake" "${PROJECT_SOURCE_DIR}/axiontela.lock.json"
    DESTINATION ${NAVORYTA_INSTALL_CMAKEDIR} COMPONENT Development)
# 소비자 도구 — 소비자 저장소의 cmake/ 에 복사해 잠금 파일 (navoryta.lock.json) 로 패키지를 받는다
install(FILES "${PROJECT_SOURCE_DIR}/packaging/consumer/NavorytaDependency.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/AxiontelaDependency.cmake"
    DESTINATION ${NAVORYTA_INSTALL_CMAKEDIR}/consumer COMPONENT Development)

# 의존성 목록 (Dependency Manifest)
string(TIMESTAMP _nav_date "%Y-%m-%d" UTC)
set(NAVORYTA_DEPENDENCY_MANIFEST "{
  \"name\": \"Navoryta\",
  \"version\": \"${PROJECT_VERSION}\",
  \"abi\": { \"cxxNamespace\": \"abi_v${PROJECT_VERSION_MAJOR}_${PROJECT_VERSION_MINOR}\", \"cAbi\": \"0.1\" },
  \"modules\": \"${NAVORYTA_ENABLED_MODULES}\",
  \"compiler\": \"${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}\",
  \"system\": \"${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}\",
  \"sharedCxx\": ${NAVORYTA_BUILD_SHARED_CXX},
  \"msvcStaticRuntime\": \"${NAVORYTA_MSVC_STATIC_RUNTIME}\",
  \"gitCommit\": \"${NAVORYTA_GIT_COMMIT}\",
  \"generated\": \"${_nav_date}\",
  \"dependencies\": [
    { \"name\": \"Axiontela\", \"version\": \"${NAVORYTA_AXIONTELA_VERSION}\", \"license\": \"see Axiontela package\", \"components\": [\"Base\", \"Math\", \"Utility\", \"Random\", \"Time\", \"Task\"], \"linkage\": \"static\" },
    { \"name\": \"Threads\", \"version\": \"system\", \"license\": \"system\" }
  ],
  \"testOnly\": [ { \"name\": \"doctest\", \"license\": \"MIT\", \"note\": \"vendored in tests/third_party, not installed\" } ]
}
")
file(GENERATE OUTPUT "${PROJECT_BINARY_DIR}/dependencies.json" CONTENT "${NAVORYTA_DEPENDENCY_MANIFEST}")
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_BINARY_DIR}/dependencies.json" "${PROJECT_SOURCE_DIR}/VERSION"
    DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/Navoryta COMPONENT Development)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/docs/" DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/Navoryta/docs
    COMPONENT Development OPTIONAL)
foreach(f README.md CHANGELOG.md ROADMAP.md)
    if(EXISTS "${PROJECT_SOURCE_DIR}/${f}")
        install(FILES "${PROJECT_SOURCE_DIR}/${f}" DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/Navoryta COMPONENT Development)
    endif()
endforeach()
