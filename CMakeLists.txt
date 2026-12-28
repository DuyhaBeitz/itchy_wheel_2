cmake_minimum_required(VERSION 3.20)
project(game LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_BUILD_TYPE Release)
option(PLATFORM "platform (Desktop/Web/Android)" Desktop)

if(ANDROID)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

add_library(shared STATIC
    src/Game.cpp
    src/Car.cpp
    src/CarDriver.cpp
    src/HUD.cpp
    src/AdvancedText.cpp
    src/BuildingGeneratorComponent.cpp
    src/CityBuilder.cpp
    src/CityLayout.cpp
    src/CityTraffic.cpp
)
target_include_directories(shared PUBLIC ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(shared PUBLIC lil_engine::lil_engine)

if(ANDROID)
    add_library(game SHARED src/game.cpp)
else()
    add_executable(game src/game.cpp)
    add_executable(editor src/editor.cpp)
endif()

target_link_libraries(game PRIVATE shared)
target_sources(game PRIVATE src/Tuning.cpp)
include(cmake/toon.cmake)
include(lil_engine_sdk/lil_engine.cmake)
if(ANDROID)
    target_link_options(game PRIVATE "-u" "ANativeActivity_onCreate")
else()
    target_link_libraries(editor PRIVATE shared lil_engine::lil_editor)
endif()

# add_executable(game
#     src/Player.cpp
#     src/Game.cpp
#     src/Car.cpp
#     src/Stepper.cpp
#     src/HUD.cpp
#     src/HumanCharacter.cpp
#     src/game.cpp
# )

# target_include_directories(game PUBLIC ${CMAKE_SOURCE_DIR}/include)
# target_link_libraries(game PUBLIC lil_engine::lil_engine)

# include(lil_engine_sdk/lil_engine.cmake)

# set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=address -g -O1")
# set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -fsanitize=address")

# set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O0")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O0")

if (PLATFORM STREQUAL "Web")
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/web.cmake)
endif()
if (NOT ANDROID AND NOT PLATFORM STREQUAL "Web")
    add_executable(city_layout_tests EXCLUDE_FROM_ALL tests/CityLayoutTests.cpp)
    target_link_libraries(city_layout_tests PRIVATE shared)
    add_executable(city_traffic_tests EXCLUDE_FROM_ALL tests/CityTrafficTests.cpp)
    target_link_libraries(city_traffic_tests PRIVATE shared)
endif()
