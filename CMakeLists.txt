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
# Bind readiness to the same numbered SQL files shipped with this revision.
file(GLOB migrations CONFIGURE_DEPENDS "db/migrations/[0-9][0-9][0-9]_*.sql")
set(expected_migrations "")
set(version 0)
foreach(migration IN LISTS migrations)
    math(EXPR version "${version} + 1")
    get_filename_component(filename "${migration}" NAME)
    if(NOT filename MATCHES "^0*${version}_")
        message(FATAL_ERROR "Expected migration ${version}, found ${filename}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${migration}")
    file(SHA256 "${migration}" checksum)
    list(APPEND expected_migrations "${version}:${checksum}")
endforeach()
if(NOT expected_migrations)
    message(FATAL_ERROR "Missing database migrations")
endif()
list(JOIN expected_migrations "," ledger)
target_compile_definitions(reject_health PRIVATE EXPECTED_MIGRATIONS="${ledger}")
target_include_directories(reject_health PUBLIC backend/src)
target_link_libraries(reject_health PUBLIC Drogon::Drogon)
target_compile_features(reject_health PUBLIC cxx_std_23)
set_target_properties(reject_health PROPERTIES CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
pkg_check_modules(CURLCLIENT REQUIRED IMPORTED_TARGET libcurl)
add_library(reject_gmail
    backend/src/services/JobWorkers.cpp
    backend/src/repositories/JobRepository.cpp
    backend/src/services/ClassificationService.cpp
    backend/src/services/ClassificationActivity.cpp
    backend/src/services/EmailFilter.cpp
    backend/src/services/LlmClient.cpp
    backend/src/services/AiSettings.cpp
    backend/src/repositories/AiSettingsRepository.cpp
    backend/src/repositories/ClassificationRepository.cpp
    backend/src/services/GmailService.cpp
    backend/src/services/GoogleHttp.cpp
    backend/src/repositories/GmailRepository.cpp
    backend/src/repositories/PgRepository.cpp)
target_link_libraries(reject_gmail PUBLIC reject_health PostgreSQL::PostgreSQL PkgConfig::SODIUM PkgConfig::CURLCLIENT)

add_library(tracker_applications
    backend/src/services/ApplicationService.cpp
    backend/src/repositories/ApplicationRepository.cpp)
target_link_libraries(tracker_applications PUBLIC reject_gmail)

add_executable(follow_agent backend/src/agent/main.cpp
    backend/src/agent/TrackerCommands.cpp
    backend/src/repositories/AgentRepository.cpp)
target_link_libraries(follow_agent PRIVATE tracker_applications)
set_target_properties(follow_agent PROPERTIES CXX_EXTENSIONS OFF)

add_executable(reject_api backend/src/app/main.cpp
    backend/src/app/HttpBoundary.cpp
    backend/src/controllers/GmailController.cpp
    backend/src/controllers/ApplicationController.cpp)
target_link_libraries(reject_api PRIVATE tracker_applications)
set_target_properties(reject_api PROPERTIES CXX_EXTENSIONS OFF)

if(BUILD_TESTING)
    find_package(GTest REQUIRED)
    add_executable(reject_tests backend/tests/unit/HealthControllerTest.cpp backend/tests/unit/EngineTest.cpp)
    target_link_libraries(reject_tests PRIVATE reject_health GTest::gtest_main)
    add_executable(gmail_integration backend/tests/integration/GmailTest.cpp)
    target_link_libraries(gmail_integration PRIVATE reject_gmail GTest::gtest_main)
    add_test(NAME PostgreSQLIntegration COMMAND bash
        ${CMAKE_CURRENT_SOURCE_DIR}/backend/tests/integration/database.sh
        $<TARGET_FILE:reject_api> $<TARGET_FILE:gmail_integration> $<TARGET_FILE:follow_agent>)
    include(GoogleTest)
    gtest_discover_tests(reject_tests)
endif()
