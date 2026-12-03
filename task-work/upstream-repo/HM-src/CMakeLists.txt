# minimum required cmake version
cmake_minimum_required( VERSION 3.10 FATAL_ERROR )

# project name
if( EXTENSION_360_VIDEO )
  project( HM360 )
else()
  project( HM )
endif()

# use ccache
find_program( CCACHE_FOUND ccache )
if( CCACHE_FOUND )
  message( STATUS "ccache found. using it." )
  set_property( GLOBAL PROPERTY RULE_LAUNCH_COMPILE ccache )
  set_property( GLOBAL PROPERTY RULE_LAUNCH_LINK ccache )
endif()

# set default CMAKE_BUILD_TYPE to Release if not set
if( NOT CMAKE_BUILD_TYPE )
  set( CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the type of build, options are: Debug Release RelWithDebInfo MinSizeRel." FORCE )
endif()

if( CMAKE_SYSTEM_NAME STREQUAL "Linux" )
  if( CMAKE_CXX_COMPILER_ID STREQUAL "GNU" )
    set( USE_ADDRESS_SANITIZER OFF CACHE BOOL "Compiles with -sanitize=address and links to libasan" )
  endif()
endif()

set( EXTENSION_360_VIDEO OFF CACHE BOOL "If EXTENSION_360_VIDEO is on, 360Lib will be added" )
set( ENABLE_EXT          OFF CACHE BOOL "Enable HEVC extensions (MV) support" )
set( ENABLE_SVC          OFF CACHE BOOL "Enable Scalable HEVC (SHVC/SVC_EXTENSION) support" )
if( ENABLE_SVC AND NOT ENABLE_EXT )
  message( STATUS "ENABLE_SVC is ON: enabling ENABLE_EXT (HEVC_EXT=1) automatically as required by SHVC." )
  set( ENABLE_EXT ON )
endif()
if( NOT ENABLE_SVC )
  message( STATUS "ENABLE_SVC is OFF: the scalable extension (SHVC) is not built. Use -DENABLE_SVC=ON for encoder and decoder to encode or decode scalable bitstreams." )
endif()
set( SET_ENABLE_TRACING OFF CACHE BOOL "Set ENABLE_TRACING as a compiler flag" )
set( ENABLE_TRACING OFF CACHE BOOL "If SET_ENABLE_TRACING is on, it will be set to this value" )
set( HIGH_BITDEPTH OFF CACHE BOOL "Build libraries and applications with high bit depth support" )
set( ENABLE_NEON    ON  CACHE BOOL "Enable ARM NEON SIMD optimizations" )
if( NOT ENABLE_NEON )
  add_compile_definitions( DISABLE_NEON=1 )
endif()

# Generate a header that changes when build options toggle, forcing full recompilation
# of all library sources (avoids stale-object ABI mismatches with guards)
set( _svc_stamp "${CMAKE_BINARY_DIR}/SvcStamp.h" )
file( WRITE "${_svc_stamp}" "/* ENABLE_SVC=${ENABLE_SVC} HIGH_BITDEPTH=${HIGH_BITDEPTH} ENABLE_NEON=${ENABLE_NEON} ENABLE_EXT=${ENABLE_EXT}*/\n" )

set( ENABLE_SEARCH_OPENSSL ON CACHE BOOL "ENABLE_SEARCH_OPENSSL will be set to this value" )

if( CMAKE_COMPILER_IS_GNUCC )
  set( BUILD_STATIC OFF CACHE BOOL "Build static executables" )
endif()

# set c++17
set( CMAKE_CXX_STANDARD 17 )
set( CMAKE_CXX_STANDARD_REQUIRED ON )

# compile everything position independent (even static libraries)
set( CMAKE_POSITION_INDEPENDENT_CODE TRUE )

# set verbose compile options
#set( CMAKE_VERBOSE_MAKEFILE ON )

# use folders in IDEs for projects (e.g. lib sample app test)
set_property( GLOBAL PROPERTY USE_FOLDERS ON )

# Isolate output bin/lib directories by configuration variant to prevent cross-tree contamination
set( _variant_suffix "" )
if( HIGH_BITDEPTH )
  set( _variant_suffix "${_variant_suffix}_highbit" )
endif()
if( ENABLE_EXT )
  set( _variant_suffix "${_variant_suffix}_ext" )
endif()
if( ENABLE_SVC )
  set( _variant_suffix "${_variant_suffix}_svc" )
endif()
if( NOT ENABLE_NEON )
  set( _variant_suffix "${_variant_suffix}_noneon" )
endif()
if( _variant_suffix )
  set( BBuildEnv_SHARED_DIR_POSTFIX "${_variant_suffix}" )
endif()

# Include a utility module providing functions, macros, and settings
include( ${CMAKE_SOURCE_DIR}/cmake/CMakeBuild/cmake/modules/BBuildEnv.cmake )

# Enable multithreading
bb_multithreading()

find_package(OpenMP)

if( OpenMP_FOUND )
  set( CMAKE_C_FLAGS          "${CMAKE_C_FLAGS} ${OpenMP_C_FLAGS}" )
  set( CMAKE_CXX_FLAGS        "${CMAKE_CXX_FLAGS} ${OpenMP_CXX_FLAGS}" )
  set( CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} ${OpenMP_EXE_LINKER_FLAGS}" )
endif()

# Enable warnings for some generators and toolsets.
# bb_enable_warnings( gcc warnings-as-errors -Wno-sign-compare )
# bb_enable_warnings( gcc -Wno-unused-variable )
# bb_enable_warnings( gcc-4.8 warnings-as-errors -Wno-unused-variable )
# for gcc 8.2:
bb_enable_warnings( gcc warnings-as-errors -Wno-sign-compare -Wno-class-memaccess)

if( XCODE )
  bb_enable_warnings( clang warnings-as-errors
                            -Wno-deprecated-declarations
                            -Wno-unknown-attributes
                            -Wno-deprecated-register
                            -Wno-pessimizing-move
                            -Wno-absolute-value
                            -Wno-unused-const-variable )
else()
  bb_enable_warnings( clang warnings-as-errors
                            -Wno-unknown-attributes
                            -Wno-deprecated-register
                            -Wno-pessimizing-move
                            -Wno-absolute-value
                            -Wno-unused-const-variable )
endif()
#bb_enable_warnings( clang warnings-as-errors )

# enable warnings
bb_enable_warnings( msvc warnings-as-errors "/wd4996" )

# enable sse4.1 build for all source files for gcc and clang
# Skip on arm64/aarch64 — check both SYSTEM_PROCESSOR and OSX_ARCHITECTURES
# (the latter matters when cross-compiling arm64 from a Rosetta x86_64 shell)
if( (UNIX OR MINGW)
    AND NOT (CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64|ARM64")
    AND NOT (CMAKE_OSX_ARCHITECTURES  MATCHES "arm64|aarch64") )
  add_compile_options( "-msse4.1" )
endif()

# enable parallel build for Visual Studio
if( MSVC )
  add_compile_options( "/MP" )
  add_compile_options( "/EHsc" )
endif()

# set address sanitizer compiler arguments
if( CMAKE_CXX_COMPILER_ID STREQUAL "GNU" )
  if( CMAKE_SYSTEM_NAME STREQUAL "Linux" )
    if( USE_ADDRESS_SANITIZER )
      # add compile options
      add_compile_options( "-fsanitize=address" )
      add_link_options( "-fsanitize=address" )
    endif()
  endif()

  if( CMAKE_CXX_COMPILER_VERSION VERSION_LESS 5.0 )
    add_compile_options( "-fabi-version=6" )
  endif()
endif()

# add needed subdirectories
add_subdirectory( "source/Lib/TLibCommon" )
add_subdirectory( "source/Lib/TLibCommonAnalyser" )
if( EXTENSION_360_VIDEO )
  add_subdirectory( "source/Lib/Lib360" )
  add_subdirectory( "source/Lib/AppEncHelper360" )
endif()
add_subdirectory( "source/Lib/TLibDecoder" )
add_subdirectory( "source/Lib/TLibDecoderAnalyser" )
add_subdirectory( "source/Lib/TLibEncoder" )
add_subdirectory( "source/Lib/Utilities" )

add_subdirectory( "source/App/TAppDecoder" )
add_subdirectory( "source/App/TAppDecoderAnalyser" )
add_subdirectory( "source/App/TAppEncoder" )
add_subdirectory( "source/App/TAppMCTSExtractor" )
add_subdirectory( "source/App/Parcat" )
add_subdirectory( "source/App/SEIRemovalApp" )
add_subdirectory( "source/App/SEIFilmGrainApp" )
if( EXTENSION_360_VIDEO )
  add_subdirectory( "source/App/utils/360ConvertApp" )
endif()
add_subdirectory( "source/App/TAppDownConvert" )

# ====================================================================================================================
# CI Bit-Exact Verification Tests (CTest)
# ====================================================================================================================
enable_testing()
find_package( Python3 COMPONENTS Interpreter QUIET )
if( Python3_Interpreter_FOUND )
  if( HIGH_BITDEPTH )
    add_test( NAME BitExactConformanceCheck
              COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/test/ci_bit_exact_check.py"
                      --decoder "$<TARGET_FILE:TAppDecoder>"
                      --encoder "$<TARGET_FILE:TAppEncoder>"
                      --skip-conformance )
  else()
    add_test( NAME BitExactConformanceCheck
              COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/test/ci_bit_exact_check.py"
                      --decoder "$<TARGET_FILE:TAppDecoder>"
                      --encoder "$<TARGET_FILE:TAppEncoder>" )
  endif()
  add_test( NAME SHVCCheck
            COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/test/shvc_check.py"
                    --decoder "$<TARGET_FILE:TAppDecoder>"
                    --encoder "$<TARGET_FILE:TAppEncoder>" )
endif()
