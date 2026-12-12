# Find the lv_font_conv executable
find_program(LV_FONT_CONV_EXECUTABLE NAMES lv_font_conv REQUIRED)

include(FetchContent)

# Material Symbols (outlined, Apache 2.0), only the font file. Downloaded on first use
FetchContent_Declare(material_symbols
    URL https://raw.githubusercontent.com/google/material-design-icons/10ecc14790612ca8fd164e3f4ffe9c16fc50d5b7/variablefont/MaterialSymbolsOutlined%5BFILL%2CGRAD%2Copsz%2Cwght%5D.ttf
    URL_HASH SHA256=f7837ba8573d9a7a74931618ced8307bc81f96d49af296bf6c8052c772ed5282
    DOWNLOAD_NAME MaterialSymbolsOutlined.ttf
    DOWNLOAD_NO_EXTRACT TRUE
)

# The path of the Material Symbols font, e.g., for convert_font()
function(get_material_symbols_font OUT_VAR)
    FetchContent_MakeAvailable(material_symbols)
    set(${OUT_VAR} ${material_symbols_SOURCE_DIR}/MaterialSymbolsOutlined.ttf PARENT_SCOPE)
endfunction()

# Resolve icon names to codepoints of an icon font, and write ${BASE_NAME}_symbols.hh with UTF-8
# strings for them (see convert_icon_font()). OUT_RANGE is set to the codepoints, as an
# lv_font_conv range. Needs fontTools (pip install fonttools)
function(get_icon_codepoints BASE_NAME TTF OUT_RANGE)
    set(tool ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tools/icon_font_codepoints.py)
    set(header ${CMAKE_BINARY_DIR}/generated/${BASE_NAME}/${BASE_NAME}_symbols.hh)

    # At configure time, since lv_font_conv needs the codepoints on its command line
    execute_process(
        COMMAND python3 ${tool} ${TTF} ${header} ${BASE_NAME}_symbols ${ARGN}
        OUTPUT_VARIABLE range
        ERROR_VARIABLE error
        RESULT_VARIABLE result
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${BASE_NAME}: ${error}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${TTF} ${tool})

    set(${OUT_RANGE} ${range} PARENT_SCOPE)
endfunction()

# Anti-aliased, with 4 bits per pixel. ICONS can be given, see convert_font_with_bpp()
function(convert_font BASE_NAME TTF SIZE_PIXELS RANGE EXTRA_SYMBOLS)
    convert_font_with_bpp(
        ${BASE_NAME} "${TTF}" ${SIZE_PIXELS} 4 "${RANGE}" "${EXTRA_SYMBOLS}" ${ARGN})
endfunction()

# Without anti-aliasing, e.g., for displays with few colors. ICONS can be given, see
# convert_font_with_bpp()
function(convert_font_1bit BASE_NAME TTF SIZE_PIXELS RANGE EXTRA_SYMBOLS)
    convert_font_with_bpp(
        ${BASE_NAME} "${TTF}" ${SIZE_PIXELS} 1 "${RANGE}" "${EXTRA_SYMBOLS}" ${ARGN})
endfunction()

# Optionally with Material Symbols icons in the same font, given by name after ICONS. E.g.,
#
#   convert_font_1bit(small_numbers_font ${TTF} 16 0x30-0x39 ":" ICONS call)
#
# also gives small_numbers_font_symbols.hh with small_numbers_font_symbols::kCall, so that
# labels can switch between text and icons without changing the font
function(convert_font_with_bpp BASE_NAME TTF SIZE_PIXELS BPP RANGE EXTRA_SYMBOLS)
    cmake_parse_arguments(PARSE_ARGV 6 arg "" "" "ICONS")

    set(DEST_LIBRARY ${BASE_NAME}_library)
    set(OUTPUT_DIR ${CMAKE_BINARY_DIR}/generated/${BASE_NAME}/)
    set(out_c ${OUTPUT_DIR}/${BASE_NAME}.c)
    set(out_h ${OUTPUT_DIR}/${BASE_NAME}.h)

    set(FONT_CONV_CMD
        ${LV_FONT_CONV_EXECUTABLE}
        --no-compress
        --no-prefilter
        --bpp ${BPP}
        --size ${SIZE_PIXELS}
    )

    foreach(FONT_FILE IN LISTS TTF)
        list(APPEND FONT_CONV_CMD --font ${FONT_FILE})
    endforeach()

    if(NOT "${RANGE}" STREQUAL "")
        list(APPEND FONT_CONV_CMD -r ${RANGE})
    endif()

    if(NOT "${EXTRA_SYMBOLS}" STREQUAL "")
        list(APPEND FONT_CONV_CMD --symbols ${EXTRA_SYMBOLS})
    endif()

    # The ranges above apply to the fonts before, so the icon font goes last
    set(font_dependencies ${TTF})
    if(arg_ICONS)
        get_material_symbols_font(icon_font)
        get_icon_codepoints(${BASE_NAME} ${icon_font} icon_range ${arg_ICONS})
        list(APPEND FONT_CONV_CMD --font ${icon_font} -r ${icon_range})
        list(APPEND font_dependencies ${icon_font})
    endif()

    list(APPEND FONT_CONV_CMD
        --format lvgl
        -o ${out_c}
        --force-fast-kern-format
    )

    # The header is static, so write it at configure time (only touched when changed)
    file(CONFIGURE OUTPUT ${out_h} CONTENT
"#pragma once
#include \"lvgl.h\"
constexpr auto kPixelSize_${BASE_NAME} = ${SIZE_PIXELS};
extern const lv_font_t ${BASE_NAME};
")

    # VERBATIM, so that ranges like 0xB7=>0x22C5 (glyph remapping) are not shell-interpreted
    add_custom_command(
        OUTPUT ${out_c}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${OUTPUT_DIR}
        COMMAND ${FONT_CONV_CMD}
        DEPENDS ${font_dependencies}
        VERBATIM
    )


    # Library for the C/header files
    add_library(${DEST_LIBRARY} STATIC EXCLUDE_FROM_ALL
        ${out_c}
    )
    add_custom_target(${DEST_LIBRARY}_target
        DEPENDS ${out_c}
    )

    # The address sanitizer is redundant for this (generated) data
    target_compile_options(${DEST_LIBRARY}
    PRIVATE
        -fno-sanitize=all
    )
    add_dependencies(${DEST_LIBRARY} ${DEST_LIBRARY}_target)

    target_include_directories(${DEST_LIBRARY}
    PUBLIC
        ${OUTPUT_DIR}
    )
    target_link_libraries(${DEST_LIBRARY}
    PUBLIC
        lvgl
    )
    
endfunction()

# An icon font with the icons given by name, e.g., from Material Symbols, and a header with
# UTF-8 strings for them (for labels). Needs fontTools (pip install fonttools). E.g.,
#
#   convert_icon_font(weather_icons_48 ${TTF} 48 1 ICONS sunny partly_cloudy_day)
#
# gives the font weather_icons_48 and weather_icons_48_symbols.hh with
#
#   namespace weather_icons_48_symbols
#   {
#   constexpr auto kSunny = "\xee\xa0\x9a"; // sunny, U+E81A
#   constexpr auto kPartlyCloudyDay = "\xef\x85\xb2"; // partly_cloudy_day, U+F172
#   }
function(convert_icon_font BASE_NAME TTF SIZE_PIXELS BPP)
    cmake_parse_arguments(PARSE_ARGV 4 arg "" "" "ICONS")
    if(NOT arg_ICONS)
        message(FATAL_ERROR "convert_icon_font(${BASE_NAME}): no ICONS given")
    endif()

    get_icon_codepoints(${BASE_NAME} ${TTF} range ${arg_ICONS})

    convert_font_with_bpp(${BASE_NAME} "${TTF}" ${SIZE_PIXELS} ${BPP} "${range}" "")
endfunction()

# convert_icon_font() for Material Symbols, with names from https://fonts.google.com/icons
#
#   convert_material_symbols(weather_icons_48 48 1 ICONS sunny partly_cloudy_day)
function(convert_material_symbols BASE_NAME SIZE_PIXELS BPP)
    get_material_symbols_font(font)
    convert_icon_font(${BASE_NAME} ${font} ${SIZE_PIXELS} ${BPP} ${ARGN})
endfunction()

function(convert_symbols BASE_NAME SIZE_PIXELS RANGE )
    # The FontAwesome font shipped with LVGL. A generator expression, since LVGL is fetched
    # after users of this function may have been configured
    set(font $<TARGET_PROPERTY:lvgl,SOURCE_DIR>/scripts/generators/built_in_font/FontAwesome5-Solid+Brands+Regular.woff)
    convert_font(${BASE_NAME} ${font} ${SIZE_PIXELS} ${RANGE} "")
endfunction()
