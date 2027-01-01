include_guard(GLOBAL)

function(yuanxiangos_add_application target)
    if(NOT target MATCHES "^[A-Za-z][A-Za-z0-9_-]*$")
        message(FATAL_ERROR "Invalid YuanxiangOS application target: ${target}")
    endif()
    get_filename_component(sdk_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    set(linker "${sdk_root}/linker/user_x86_64.ld")
    add_executable(${target} ${ARGN} "${sdk_root}/runtime/memory.cpp")
    set_target_properties(${target} PROPERTIES
        SUFFIX ".xap"
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
        CXX_EXTENSIONS NO
        LINK_DEPENDS "${linker}"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/applications")
    target_include_directories(${target} PRIVATE "${sdk_root}/sysroot/include")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
    target_link_options(${target} PRIVATE -T "${linker}")
endfunction()
