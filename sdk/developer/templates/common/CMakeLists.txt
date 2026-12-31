cmake_minimum_required(VERSION 3.24)
project(GraphOSApplication LANGUAGES CXX)

if(NOT DEFINED GRAPHOS_APP_NAME OR NOT DEFINED GRAPHOS_GENERATED_DIR)
    message(FATAL_ERROR "Use graphos build to configure this application")
endif()

get_filename_component(sdk_root "${CMAKE_TOOLCHAIN_FILE}/../.." ABSOLUTE)
include("${sdk_root}/cmake/GraphOSApplication.cmake")
file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
graphos_add_application(${GRAPHOS_APP_NAME} ${sources} "${GRAPHOS_GENERATED_DIR}/manifest.cpp")
target_include_directories(${GRAPHOS_APP_NAME} PRIVATE "${GRAPHOS_GENERATED_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/include")
