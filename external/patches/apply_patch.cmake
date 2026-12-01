# Applies PATCH to the current (git) directory, unless already applied. For FetchContent
# PATCH_COMMAND, which can run again on an already patched source:
#
#   cmake -DPATCH=<file> -P apply_patch.cmake
execute_process(
    COMMAND git apply --reverse --check ${PATCH}
    RESULT_VARIABLE not_applied
    OUTPUT_QUIET
    ERROR_QUIET
)

if(not_applied)
    execute_process(
        COMMAND git apply ${PATCH}
        RESULT_VARIABLE result
    )
    if(result)
        message(FATAL_ERROR "Failed to apply ${PATCH}")
    endif()
endif()
