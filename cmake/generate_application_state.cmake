# Application state from YAML files, which can be composed from one or more bases, e.g.,
#
#   declare_application_state(common_state FILES parameters_common.yml)
#   generate_application_state(my_state BASE common_state FILES parameters.yml application_state.yml)
#
# The base files come before the own files (in the order of the bases), and relative paths are
# from the calling directory. The bases are linked, so their usage requirements (include
# directories etc) come along. They can be defined before or after, since their files are only
# looked up at generate time.
#
# Parameters can be grouped (also in several levels) in the YAML files, e.g.,
#
#   parameters:                  application_state:
#     configuration:               configuration:
#       max_watts:                   max_watts: 1000
#         type: uint16_t
#
# which is accessed as AS::configuration::max_watts. Parameters are independent of others in the
# group, but AS::configuration can be used in lists of parameters instead of listing all of them.
#
# Parameters to store in the NVM are marked with "persistent: true", either on the parameter or
# on a group:
#
#   parameters:
#     configuration:
#       persistent: true
#       max_watts:
#         type: uint16_t
#       home_position:
#         type: struct HomePosition
#         persistent: false
#
# A group's setting is for all of the group (also its subgroups, and where the group is extended
# in other files), and the closest one wins. Persistent parameters get a kNameHash, the Fnv1aHash()
# of the name (e.g., "configuration::max_watts"), and are listed in AS::persistent_parameters.
# They must be in the application state, and of a type INvm can store (also trivially copyable
# structs), or a std::optional of one, which is erased from the NVM when empty. The keys must be
# unique.
#
# Large parameters, which should neither be copied nor allocated when changed, are marked with
# "in_place: true":
#
#   parameters:
#     track:
#       type: struct Track
#       in_place: true
#
# There's a single instance of these, which is used with a mutex locked, via
# ApplicationState::LockWritable() and LockReadable(). The type doesn't have to be copyable or
# comparable. They can't be persistent, or of a simple (atomic) type.
#
# It can also be set on a group, as for persistent, where simple types need "in_place: false".
# Each parameter in the group still has its own mutex, so use a struct for values which should be
# locked together.

# Collect the YAML files of BASE and FILES into OUT_VAR
function(_collect_application_state_files DEST_LIBRARY OUT_VAR)
    cmake_parse_arguments(PARSE_ARGV 2 ARG "" "" "BASE;FILES")
    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "${DEST_LIBRARY}: Unknown arguments ${ARG_UNPARSED_ARGUMENTS}")
    endif()

    set(files)
    foreach(base IN LISTS ARG_BASE)
        # Evaluated at generate time, so the base can be defined after this. The base's
        # files can in turn refer to its base, hence TARGET_GENEX_EVAL
        list(APPEND files
            "$<TARGET_GENEX_EVAL:${base},$<TARGET_PROPERTY:${base},APPLICATION_STATE_FILES>>")
    endforeach()

    foreach(file IN LISTS ARG_FILES)
        get_filename_component(file ${file} ABSOLUTE)
        list(APPEND files ${file})
    endforeach()

    set(${OUT_VAR} ${files} PARENT_SCOPE)
    set(${OUT_VAR}_BASE ${ARG_BASE} PARENT_SCOPE)
endfunction()

# An application state which is only used as a base, i.e., without generated code
function(declare_application_state DEST_LIBRARY)
    _collect_application_state_files(${DEST_LIBRARY} files ${ARGN})

    add_library(${DEST_LIBRARY} INTERFACE)
    set_target_properties(${DEST_LIBRARY} PROPERTIES APPLICATION_STATE_FILES "${files}")
    if(files_BASE)
        target_link_libraries(${DEST_LIBRARY} INTERFACE ${files_BASE})
    endif()
endfunction()

function(generate_application_state DEST_LIBRARY)
    _collect_application_state_files(${DEST_LIBRARY} files ${ARGN})

    set(OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${DEST_LIBRARY}_generated/application_state/)

    set(out_cc ${OUTPUT_DIRECTORY}/generated_application_state.cc)
    set(out_hh ${OUTPUT_DIRECTORY}/generated_application_state.hh)

    message(STATUS "Generating application state ${DEST_LIBRARY}")
    add_custom_command(
        OUTPUT ${out_cc} ${out_hh}
        COMMAND python3 ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tools/generate_application_state.py ${OUTPUT_DIRECTORY} ${files}
        WORKING_DIRECTORY ${CMAKE_CURRENT_FUNCTION_LIST_DIR}
        DEPENDS
          ${files}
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
    set_target_properties(${DEST_LIBRARY} PROPERTIES APPLICATION_STATE_FILES "${files}")

    target_include_directories(${DEST_LIBRARY}
    PUBLIC
        ${OUTPUT_DIRECTORY}
        # in_place.hh and parameter_list.hh, also without a base
        ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../application_state/include
    )
    # mutex.hh and shared_ptr.hh
    target_link_libraries(${DEST_LIBRARY} PUBLIC libmaelir_interface)
    if(files_BASE)
        target_link_libraries(${DEST_LIBRARY} PUBLIC ${files_BASE})
    endif()
endfunction()
