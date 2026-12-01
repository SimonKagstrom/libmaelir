# Stack usage analysis for GCC builds. Call after the target is created. The compile
# options are added to the current directory, so they apply to targets created
# afterwards in it (and in its subdirectories), like add_compile_options().
#
# -fstack-usage writes a .su file next to each object, with the frame size of each
# function. -Wstack-usage warns about frames over the limit, and about unbounded ones
# (VLAs, alloca). After TARGET is linked, the COUNT largest frames are listed, for the
# project's own code and for third party code (FetchContent) separately.
#
#   stack_usage_analysis(radbuzz.elf WARNING_LIMIT 1024 COUNT 5)
function(stack_usage_analysis TARGET)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "WARNING_LIMIT;COUNT" "")
    if(NOT arg_WARNING_LIMIT)
        set(arg_WARNING_LIMIT 1024)
    endif()
    if(NOT arg_COUNT)
        set(arg_COUNT 5)
    endif()

    add_compile_options(-fstack-usage -Wstack-usage=${arg_WARNING_LIMIT})

    add_custom_command(TARGET ${TARGET} POST_BUILD
        COMMAND
            ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tools/stack_usage_report.py
            ${CMAKE_BINARY_DIR}
            --count ${arg_COUNT}
        VERBATIM
    )
endfunction()
