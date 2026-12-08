cmake_minimum_required(VERSION 3.25)
project(reject LANGUAGES CXX)

include(CTest)
include(FetchContent)
find_package(PostgreSQL REQUIRED)

set(BUILD_CTL OFF CACHE BOOL "")
set(BUILD_EXAMPLES OFF CACHE BOOL "")
set(BUILD_ORM ON CACHE BOOL "")
set(BUILD_POSTGRESQL ON CACHE BOOL "")
set(BUILD_MYSQL OFF CACHE BOOL "")
set(BUILD_SQLITE OFF CACHE BOOL "")
set(BUILD_REDIS OFF CACHE BOOL "")
FetchContent_Declare(drogon
    GIT_REPOSITORY https://github.com/drogonframework/drogon.git
    GIT_TAG 3aae769cc405cf5abb9d477675c6430924f02c7c # v1.9.14
)
block()
    set(BUILD_TESTING OFF)
    FetchContent_MakeAvailable(drogon)
endblock()

# OpenSSL 4 deprecates APIs used by this dependency revision.
foreach(dependency IN ITEMS drogon trantor)
    target_compile_options(${dependency} PRIVATE
        $<$<CXX_COMPILER_ID:GNU,Clang>:-Wno-error=deprecated-declarations>)
endforeach()

add_library(reject_health
    backend/src/controllers/HealthController.cpp
    backend/src/repositories/ReadinessRepository.cpp
)
target_include_directories(reject_health PUBLIC backend/src)
target_link_libraries(reject_health PUBLIC Drogon::Drogon)
target_compile_features(reject_health PUBLIC cxx_std_23)
set_target_properties(reject_health PROPERTIES CXX_EXTENSIONS OFF)

add_executable(reject_api backend/src/app/main.cpp
    backend/src/controllers/ApplicationController.cpp
    backend/src/services/ApplicationService.cpp
    backend/src/repositories/ApplicationRepository.cpp)
target_link_libraries(reject_api PRIVATE reject_health PostgreSQL::PostgreSQL)
set_target_properties(reject_api PROPERTIES CXX_EXTENSIONS OFF)

if(BUILD_TESTING)
    find_package(GTest REQUIRED)
    add_executable(reject_tests backend/tests/unit/HealthControllerTest.cpp)
    target_link_libraries(reject_tests PRIVATE reject_health GTest::gtest_main)
    include(GoogleTest)
    gtest_discover_tests(reject_tests)
endif()
