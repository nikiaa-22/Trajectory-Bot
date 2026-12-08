cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

project(TrajectoryBot VERSION 1.0.0 LANGUAGES CXX)[span_0](start_span)[span_0](end_span)

add_library(${PROJECT_NAME} SHARED src/main.cpp)[span_1](start_span)[span_1](end_span)

if (NOT DEFINED ENV{GEODE_SDK})[span_2](start_span)[span_2](end_span)
    message(FATAL_ERROR "Unable to find Geode SDK! Please define GEODE_SDK environment variable.")[span_3](start_span)[span_3](end_span)
endif()
add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)[span_4](start_span)[span_4](end_span)

setup_geode_mod(${PROJECT_NAME})[span_5](start_span)[span_5](end_span)
