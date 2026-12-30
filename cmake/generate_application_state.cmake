# Application state from YAML files, see src/application_state/README.md
#
#   declare_application_state(<library> [BASE <libraries>...] [LINK <libraries>...] FILES <files>...)
#   generate_application_state(<library> [BASE <libraries>...] [FILES <files>...])
#   application_state_programs(<generated library> <programs>...)
#
# A declared state is an INTERFACE library with YAML files. A generated state has the files of the
# declared (and generated) states which it, or its programs, link, also indirectly. BASE is the
# same as linking them. The parameters of the other declared states become orphans.
#
# LINK is for the usage requirements of the files' cpp_includes, e.g., their include directories.

# Absolute paths of the files, from the calling directory
function(_application_state_files OUT_VAR)
    set(files)
    foreach(file IN LISTS ARGN)
        get_filename_component(file ${file} ABSOLUTE)
        list(APPEND files ${file})
    endforeach()

    set(${OUT_VAR} ${files} PARENT_SCOPE)
endfunction()

# Depth-first over the link graph from TGT, collecting APPLICATION_STATE_FILES. Dependencies
# come before the target's own files
function(_collect_application_state_files TGT OUT_VAR VISITED_VAR)
    set(out ${${OUT_VAR}})
    set(visited ${${VISITED_VAR}})

    get_target_property(aliased ${TGT} ALIASED_TARGET)
    if(aliased)
        set(TGT ${aliased})
    endif()
    if(TGT IN_LIST visited)
        return()
    endif()
    list(APPEND visited ${TGT})

    get_target_property(type ${TGT} TYPE)
    set(deps)
    if(NOT type STREQUAL "INTERFACE_LIBRARY")
        get_target_property(direct ${TGT} LINK_LIBRARIES)
        if(direct)
            list(APPEND deps ${direct})
        endif()
    endif()
    get_target_property(interface ${TGT} INTERFACE_LINK_LIBRARIES)
    if(interface)
        list(APPEND deps ${interface})
    endif()

    foreach(dep IN LISTS deps)
        # PRIVATE links of static libraries are $<LINK_ONLY:x>. Other generator expressions
        # (and e.g. linker flags) aren't followed
        string(REGEX REPLACE "^\\$<LINK_ONLY:(.*)>$" "\\1" dep "${dep}")
        if(TARGET ${dep})
            _collect_application_state_files(${dep} out visited)
        endif()
    endforeach()

    get_target_property(files ${TGT} APPLICATION_STATE_FILES)
    if(files)
        list(APPEND out ${files})
    endif()

    set(${OUT_VAR} ${out} PARENT_SCOPE)
    set(${VISITED_VAR} ${visited} PARENT_SCOPE)
endfunction()

# Deferred to the end of the top-level directory, when all links and programs are known
function(_resolve_application_state DEST_LIBRARY)
    get_target_property(programs ${DEST_LIBRARY} APPLICATION_STATE_PROGRAMS)
    if(NOT programs)
        set(programs)
    endif()

    set(files)
    set(visited)
    foreach(target IN ITEMS ${DEST_LIBRARY} ${programs})
        if(NOT TARGET ${target})
            message(FATAL_ERROR "${DEST_LIBRARY}: Unknown program ${target}")
        endif()
        _collect_application_state_files(${target} files visited)
    endforeach()

    # The own files last, e.g., to override default values
    get_target_property(own_files ${DEST_LIBRARY} APPLICATION_STATE_FILES)
    if(own_files)
        list(REMOVE_ITEM files ${own_files})
        list(APPEND files ${own_files})
    endif()
    list(REMOVE_DUPLICATES files)

    # The parameters of the declared states which aren't linked are still declared (as orphans),
    # so that code which uses them if present (IsPresent()) builds
    get_property(declared GLOBAL PROPERTY APPLICATION_STATE_DECLARED)
    set(declaration_files)
    foreach(state IN LISTS declared)
        get_target_property(state_files ${state} APPLICATION_STATE_FILES)
        list(APPEND declaration_files ${state_files})
    endforeach()
    if(files)
        list(REMOVE_ITEM declaration_files ${files})
    endif()
    list(REMOVE_DUPLICATES declaration_files)

    set_target_properties(${DEST_LIBRARY} PROPERTIES
        APPLICATION_STATE_RESOLVED_FILES "${files}"
        APPLICATION_STATE_DECLARATION_FILES "${declaration_files}"
    )

    # The generated header includes their cpp_includes, so everyone using the state needs their
    # include directories etc, as for a base
    set(states ${declared})
    foreach(target IN LISTS visited)
        get_target_property(state_files ${target} APPLICATION_STATE_FILES)
        if(state_files AND NOT target STREQUAL DEST_LIBRARY)
            list(APPEND states ${target})
        endif()
    endforeach()
    list(REMOVE_DUPLICATES states)
    if(states)
        target_link_libraries(${DEST_LIBRARY} PUBLIC ${states})
    endif()
endfunction()

# An application state which is only used as a base, or linked, i.e., without generated code
function(declare_application_state DEST_LIBRARY)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "BASE;FILES;LINK")
    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${DEST_LIBRARY}: Unknown arguments ${ARG_UNPARSED_ARGUMENTS}")
    endif()
    _application_state_files(files ${ARG_FILES})

    add_library(${DEST_LIBRARY} INTERFACE)
    set_target_properties(${DEST_LIBRARY} PROPERTIES APPLICATION_STATE_FILES "${files}")
    set_property(GLOBAL APPEND PROPERTY APPLICATION_STATE_DECLARED ${DEST_LIBRARY})
    if(ARG_BASE OR ARG_LINK)
        target_link_libraries(${DEST_LIBRARY} INTERFACE ${ARG_BASE} ${ARG_LINK})
    endif()
endfunction()

# The programs which use the state (also via an alias, e.g., generated_application_state). The
# states they link, also indirectly, are added to it. Can be called before they are defined
function(application_state_programs STATE)
    get_target_property(aliased ${STATE} ALIASED_TARGET)
    if(aliased)
        set(STATE ${aliased})
    endif()

    set_property(TARGET ${STATE} APPEND PROPERTY APPLICATION_STATE_PROGRAMS ${ARGN})
endfunction()

function(generate_application_state DEST_LIBRARY)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "BASE;FILES")
    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${DEST_LIBRARY}: Unknown arguments ${ARG_UNPARSED_ARGUMENTS}")
    endif()
    _application_state_files(own_files ${ARG_FILES})

    set(OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${DEST_LIBRARY}_generated/application_state/)

    set(out_cc ${OUTPUT_DIRECTORY}/generated_application_state.cc)
    set(out_hh ${OUTPUT_DIRECTORY}/generated_application_state.hh)
    # From _resolve_application_state(), at generate time
    set(files "$<TARGET_PROPERTY:${DEST_LIBRARY},APPLICATION_STATE_RESOLVED_FILES>")
    set(declaration_files "$<TARGET_PROPERTY:${DEST_LIBRARY},APPLICATION_STATE_DECLARATION_FILES>")

    message(STATUS "Generating application state ${DEST_LIBRARY}")
    add_custom_command(
        OUTPUT ${out_cc} ${out_hh}
        COMMAND python3 ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tools/generate_application_state.py
            ${OUTPUT_DIRECTORY} ${files} --declarations-only ${declaration_files}
        WORKING_DIRECTORY ${CMAKE_CURRENT_FUNCTION_LIST_DIR}
        DEPENDS
          ${files}
          ${declaration_files}
          ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/templates/generated_application_state.hh.jinja2
          ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/templates/generated_application_state.cc.jinja2
          ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tools/generate_application_state.py
        COMMENT "Generating application state ${DEST_LIBRARY}"
        COMMAND_EXPAND_LISTS
    )

    # Library for the C/header files
    add_library(${DEST_LIBRARY} STATIC EXCLUDE_FROM_ALL
        ${out_cc}
    )
    add_custom_target(${DEST_LIBRARY}_target
    DEPENDS
        ${out_cc}
        ${out_hh}
    )
    add_dependencies(${DEST_LIBRARY} ${DEST_LIBRARY}_target)
    # Only the own files, so that it can also be linked by (or be the base of) another state
    set_target_properties(${DEST_LIBRARY} PROPERTIES APPLICATION_STATE_FILES "${own_files}")

    target_include_directories(${DEST_LIBRARY}
    PUBLIC
        ${OUTPUT_DIRECTORY}
        # in_place.hh and parameter_list.hh, also without a base
        ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../application_state/include
    )
    # mutex.hh and shared_ptr.hh
    target_link_libraries(${DEST_LIBRARY} PUBLIC libmaelir_interface os)
    if(ARG_BASE)
        target_link_libraries(${DEST_LIBRARY} PUBLIC ${ARG_BASE})
    endif()

    # Arguments of a deferred call are expanded when it runs, so expand them here
    cmake_language(EVAL CODE "
        cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]]
            CALL _resolve_application_state [[${DEST_LIBRARY}]])")
endfunction()
