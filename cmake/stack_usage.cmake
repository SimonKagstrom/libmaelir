# Stack usage analysis for GCC builds. Call after the target is created. The compile
# options are added to the current directory, so they apply to targets created
# afterwards in it (and in its subdirectories), like add_compile_options(). Targets
# created before, e.g., Zephyr's app, can be given with EXISTING_TARGETS.
#
# -fstack-usage writes a .su file next to each object, with the frame size of each
# function. -Wstack-usage warns about frames over the limit, and about unbounded ones
# (VLAs, alloca). After TARGET is linked, the COUNT largest frames are listed, for the
# project's own code and for third party code (FetchContent) separately.
#
#   stack_usage_analysis(radbuzz.elf WARNING_LIMIT 1024 COUNT 5)
#   stack_usage_analysis(zephyr_final WARNING_LIMIT 1024 COUNT 5 EXISTING_TARGETS app)
function(stack_usage_analysis TARGET)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "WARNING_LIMIT;COUNT" "EXISTING_TARGETS")
    if(NOT arg_WARNING_LIMIT)
        set(arg_WARNING_LIMIT 1024)
    endif()
    if(NOT arg_COUNT)
        set(arg_COUNT 5)
    endif()

    set(options -fstack-usage -Wstack-usage=${arg_WARNING_LIMIT})
    add_compile_options(${options})
    foreach(existing_target ${arg_EXISTING_TARGETS})
        target_compile_options(${existing_target} PRIVATE ${options})
    endforeach()

    set(report
        ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tools/stack_usage_report.py
        ${CMAKE_BINARY_DIR}
        --count ${arg_COUNT}
    )

    get_target_property(target_dir ${TARGET} SOURCE_DIR)
    if(target_dir STREQUAL CMAKE_CURRENT_SOURCE_DIR)
        add_custom_command(TARGET ${TARGET} POST_BUILD
            COMMAND ${report}
            VERBATIM
        )
    else()
        # POST_BUILD only works for targets created in this directory, unlike e.g. Zephyr's
        # zephyr_final. Depending on the target also reruns it when the target is relinked
        set(stamp ${CMAKE_CURRENT_BINARY_DIR}/stack_usage_report.stamp)
        add_custom_command(OUTPUT ${stamp}
            COMMAND ${report}
            COMMAND ${CMAKE_COMMAND} -E touch ${stamp}
            DEPENDS ${TARGET}
            VERBATIM
        )
        add_custom_target(stack_usage_report ALL DEPENDS ${stamp})
    endif()
endfunction()
