cmake_minimum_required(VERSION 3.24)
project(YuanxiangOSNativeSmoke LANGUAGES CXX)

get_filename_component(YUANXIANGOS_SDK_ROOT "${CMAKE_TOOLCHAIN_FILE}/../.." ABSOLUTE)
include("${YUANXIANGOS_SDK_ROOT}/cmake/YuanxiangOSApplication.cmake")
yuanxiangos_add_application(NativeSmoke main.cpp)
