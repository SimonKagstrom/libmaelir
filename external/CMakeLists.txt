include(FetchContent)

FetchContent_Declare(
  etl
  GIT_REPOSITORY https://github.com/ETLCPP/etl.git
  GIT_TAG        20.49.0
  GIT_SHALLOW    TRUE
)

# No CMakeLists.txt, so only populated. Targets are defined below
FetchContent_Declare(
  pngdec
  GIT_REPOSITORY https://github.com/bitbank2/PNGdec.git
  GIT_TAG        1.1.7
  GIT_SHALLOW    TRUE
)

# Not 12.2.x, which fails to build for riscv32 (operator~ on the fallback uint128). Both
# that and the patch are fixed in fmt master, so bump and drop the patch after 12.2.x
FetchContent_Declare(
  fmt
  GIT_REPOSITORY https://github.com/fmtlib/fmt.git
  GIT_TAG        12.1.0
  GIT_SHALLOW    TRUE
  # Removes the (unused) locale digit grouping code, which has a 2 KB stack frame
  PATCH_COMMAND  ${CMAKE_COMMAND}
                 -DPATCH=${CMAKE_CURRENT_LIST_DIR}/patches/fmt_no_locale_float_grouping.patch
                 -P ${CMAKE_CURRENT_LIST_DIR}/patches/apply_patch.cmake
)

FetchContent_Declare(
  lvgl
  GIT_REPOSITORY https://github.com/lvgl/lvgl.git
  GIT_TAG        v9.6.0
  GIT_SHALLOW    TRUE
)

# Its CMakeLists.txt needs CMake < 4, so only populated (no such subdirectory). The target is
# defined below
FetchContent_Declare(
  cjson
  GIT_REPOSITORY https://github.com/DaveGamble/cJSON.git
  GIT_TAG        v1.7.19
  GIT_SHALLOW    TRUE
  SOURCE_SUBDIR  none
)

# Normal variables, so that lvgl's option() doesn't put them in the cache. Zephyr treats CONFIG_*
# cache variables as Kconfig symbols, and aborts on reconfiguration
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CONFIG_LV_BUILD_DEMOS OFF)
set(CONFIG_LV_BUILD_EXAMPLES OFF)
set(CONFIG_LV_USE_PRIVATE_API OFF)
set(CONFIG_LV_USE_THORVG ON)
set(CONFIG_LV_USE_THORVG_INTERNAL ON)

# fmt instead of std::format, which links ~150 KB more of locale and float formatting code
set(FMT_INSTALL OFF)
set(FMT_MODULE OFF)
set(FMT_OS OFF)
set(FMT_SYSTEM_HEADERS ON)

FetchContent_MakeAvailable(etl fmt pngdec lvgl cjson)
set(PNGDEC_SRC ${pngdec_SOURCE_DIR}/src)

# Size optimizations, see https://fmt.dev/latest/api/#binary-size-optimization. Not
# FMT_BUILTIN_TYPES=0, which grows the binary (per-call overhead) and breaks const char* const
target_compile_definitions(fmt
PUBLIC
    FMT_OPTIMIZE_SIZE=2
)

# Only built when linked, e.g., lvgl not for applications without a display
foreach(excluded_target fmt fmt-c lvgl lvgl_thorvg)
    if(TARGET ${excluded_target})
        set_target_properties(${excluded_target} PROPERTIES EXCLUDE_FROM_ALL ON)
    endif()
endforeach()

# Built here also for ESP-IDF (instead of its cjson component), for the same nesting limit and
# stack usage reports everywhere. The parser recurses per level, so keep the stack bounded
add_library(cjson STATIC EXCLUDE_FROM_ALL
    ${cjson_SOURCE_DIR}/cJSON.c
)

target_include_directories(cjson SYSTEM
PUBLIC
    ${cjson_SOURCE_DIR}
)

target_compile_definitions(cjson
PUBLIC
    CJSON_NESTING_LIMIT=8
)

# Third party, e.g., sprintf deprecation warnings on macOS
target_compile_options(cjson
PRIVATE
    -w
)

get_property(SUPPORTS_SHARED GLOBAL PROPERTY TARGET_SUPPORTS_SHARED_LIBS)
if (SUPPORTS_SHARED)
    # Build as shared for host, since this otherwise conflicts with libz
    set(LIB_TYPE SHARED)
    message("Building pngdec_zlib as shared library, to avoid host conflicts")
else()
    set(LIB_TYPE STATIC)
    message("Building pngdec_zlib as a static library")
endif()

add_library(pngdec_zlib ${LIB_TYPE} EXCLUDE_FROM_ALL
    ${PNGDEC_SRC}/adler32.c
    ${PNGDEC_SRC}/crc32.c
    ${PNGDEC_SRC}/infback.c
    ${PNGDEC_SRC}/inffast.c
    ${PNGDEC_SRC}/inflate.c
    ${PNGDEC_SRC}/inftrees.c
    ${PNGDEC_SRC}/zutil.c
)

target_compile_options(pngdec_zlib
PRIVATE
    -Wno-deprecated-non-prototype
)

add_library(pngdec ${LIB_TYPE} EXCLUDE_FROM_ALL
    ${PNGDEC_SRC}/PNGdec.cpp
)
target_link_libraries(pngdec
PRIVATE
    # Link privately, to avoid conflicts with system libz
    pngdec_zlib
)

target_compile_definitions(pngdec
PUBLIC
    -D__MACH__
)

target_include_directories(pngdec PUBLIC
    ${PNGDEC_SRC}
)
