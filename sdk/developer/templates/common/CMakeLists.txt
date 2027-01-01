cmake_minimum_required(VERSION 3.24)
project(YuanxiangOSApplication LANGUAGES CXX)

if(NOT DEFINED YUANXIANGOS_APP_NAME OR NOT DEFINED YUANXIANGOS_GENERATED_DIR)
    message(FATAL_ERROR "Use yuanxiangos build to configure this application")
endif()

get_filename_component(sdk_root "${CMAKE_TOOLCHAIN_FILE}/../.." ABSOLUTE)
include("${sdk_root}/cmake/YuanxiangOSApplication.cmake")
file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
yuanxiangos_add_application(${YUANXIANGOS_APP_NAME} ${sources} "${YUANXIANGOS_GENERATED_DIR}/manifest.cpp")
target_include_directories(${YUANXIANGOS_APP_NAME} PRIVATE "${YUANXIANGOS_GENERATED_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/include")
