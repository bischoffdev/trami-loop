# All third-party dependencies are fetched automatically at configure time.
include(FetchContent)

set(FETCHCONTENT_QUIET OFF)

# --- JUCE (AGPLv3) -----------------------------------------------------------
FetchContent_Declare(
    juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.10
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(juce)

# --- Rubber Band (GPLv2+) ----------------------------------------------------
# Built from its single-file amalgamation to avoid a separate Meson build.
FetchContent_Declare(
    rubberband
    GIT_REPOSITORY https://github.com/breakfastquay/rubberband.git
    GIT_TAG        v4.0.0
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(rubberband)

add_library(rubberband STATIC ${rubberband_SOURCE_DIR}/single/RubberBandSingle.cpp)
target_include_directories(rubberband PUBLIC ${rubberband_SOURCE_DIR})
target_compile_definitions(rubberband PRIVATE USE_BQRESAMPLER USE_BUILTIN_FFT)
if(WIN32)
    target_compile_definitions(rubberband PRIVATE NOMINMAX _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
endif()
set_target_properties(rubberband PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(APPLE)
    target_link_libraries(rubberband PUBLIC "-framework Accelerate")
endif()

# --- LAME libmp3lame (LGPL-2.0) ----------------------------------------------
# Official LAME 3.100 tarball compiled directly as a static C library (universal macOS + Windows MSVC).
FetchContent_Declare(
    lame
    URL      https://downloads.sourceforge.net/project/lame/lame/3.100/lame-3.100.tar.gz
    URL_HASH SHA256=ddfe36cab873794038ae2c1210557ad34857a4b6bdc515785d1da9e175b1da1e
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(lame)

set(_lame_cfg_dir "${CMAKE_CURRENT_BINARY_DIR}/lame_config")
file(MAKE_DIRECTORY "${_lame_cfg_dir}")
file(WRITE "${_lame_cfg_dir}/config.h" [=[
#pragma once
#define STDC_HEADERS 1
#define HAVE_STDINT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_STRING_H 1
#define HAVE_STDLIB_H 1
#define HAVE_LIMITS_H 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_MEMCPY 1
#define HAVE_STRCHR 1
#define SIZEOF_SHORT 2
#define SIZEOF_UNSIGNED_SHORT 2
#define SIZEOF_INT 4
#define SIZEOF_UNSIGNED_INT 4
#define SIZEOF_LONG 8
#define SIZEOF_UNSIGNED_LONG 8
#define SIZEOF_FLOAT 4
#define SIZEOF_DOUBLE 8
#define IEEE754_FLOAT32_T float
#define IEEE754_FLOAT64_T double
typedef float ieee754_float32_t;
typedef double ieee754_float64_t;
#define LAME_LIBRARY_BUILD 1
#define NOANALYSIS 1
#ifdef _MSC_VER
#define inline __inline
#define HAVE_STDINT_H 1
#else
#define HAVE_UNISTD_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_SYS_STAT_H 1
#endif
]=])

add_library(mp3lame STATIC
    ${lame_SOURCE_DIR}/libmp3lame/bitstream.c
    ${lame_SOURCE_DIR}/libmp3lame/encoder.c
    ${lame_SOURCE_DIR}/libmp3lame/fft.c
    ${lame_SOURCE_DIR}/libmp3lame/gain_analysis.c
    ${lame_SOURCE_DIR}/libmp3lame/id3tag.c
    ${lame_SOURCE_DIR}/libmp3lame/lame.c
    ${lame_SOURCE_DIR}/libmp3lame/mpglib_interface.c
    ${lame_SOURCE_DIR}/libmp3lame/newmdct.c
    ${lame_SOURCE_DIR}/libmp3lame/presets.c
    ${lame_SOURCE_DIR}/libmp3lame/psymodel.c
    ${lame_SOURCE_DIR}/libmp3lame/quantize.c
    ${lame_SOURCE_DIR}/libmp3lame/quantize_pvt.c
    ${lame_SOURCE_DIR}/libmp3lame/reservoir.c
    ${lame_SOURCE_DIR}/libmp3lame/set_get.c
    ${lame_SOURCE_DIR}/libmp3lame/tables.c
    ${lame_SOURCE_DIR}/libmp3lame/takehiro.c
    ${lame_SOURCE_DIR}/libmp3lame/util.c
    ${lame_SOURCE_DIR}/libmp3lame/vbrquantize.c
    ${lame_SOURCE_DIR}/libmp3lame/VbrTag.c
    ${lame_SOURCE_DIR}/libmp3lame/version.c
)
target_include_directories(mp3lame
    PUBLIC  ${lame_SOURCE_DIR}/include
    PRIVATE ${_lame_cfg_dir} ${lame_SOURCE_DIR}/libmp3lame
)
target_compile_definitions(mp3lame PRIVATE HAVE_CONFIG_H=1)
set_target_properties(mp3lame PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(mp3lame PRIVATE /w)
else()
    target_compile_options(mp3lame PRIVATE -w)
endif()

# --- Catch2 (tests only) -----------------------------------------------------
if(TRAMI_BUILD_TESTS)
    FetchContent_Declare(
        catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.8.1
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(catch2)
endif()
