cmake_minimum_required(VERSION 3.19)
project(fooyin_plex VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(BUILD_TESTING "Build unit tests" ON)

find_package(Fooyin REQUIRED)
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Widgets Network)

# Plex parsing with no fooyin dependency, so it can be unit tested on its own.
add_library(plex_core STATIC src/core/plexapi.cpp)
set_target_properties(plex_core PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)
target_include_directories(plex_core PUBLIC src)
target_link_libraries(plex_core PUBLIC Qt6::Core)

create_fooyin_plugin(plex
    JSON_IN plex.json.in
    DEPENDS Fooyin::Core Fooyin::Gui Fooyin::Utils Qt6::Widgets Qt6::Network plex_core
    SOURCES
        src/plexplugin.cpp
        src/plexplugin.h
        src/browser.cpp
        src/browser.h
        src/client.cpp
        src/client.h
        src/input.cpp
        src/input.h
        src/session.cpp
        src/session.h
        src/settings.cpp
        src/settings.h
        src/settingsdialog.cpp
        src/settingsdialog.h
        src/tracks.cpp
        src/tracks.h
)
target_include_directories(plex PRIVATE src)

# cmake --build build --target package_plugin  ->  installable .fyplugin archive
create_fooyin_plugin_bundle(plex NAME fooyin-plex FILES README.md COPYING)

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    enable_testing()
    add_executable(plex_tests tests/tst_plexapi.cpp)
    target_link_libraries(plex_tests PRIVATE plex_core Qt6::Test)
    add_test(NAME plexapi COMMAND plex_tests)
endif()
