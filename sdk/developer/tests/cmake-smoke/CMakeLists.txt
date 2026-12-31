cmake_minimum_required(VERSION 3.24)
project(GraphOSNativeSmoke LANGUAGES CXX)

get_filename_component(GRAPHOS_SDK_ROOT "${CMAKE_TOOLCHAIN_FILE}/../.." ABSOLUTE)
include("${GRAPHOS_SDK_ROOT}/cmake/GraphOSApplication.cmake")
graphos_add_application(NativeSmoke main.cpp)
