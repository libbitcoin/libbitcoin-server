###############################################################################
#  Copyright (c) 2014-2026 libbitcoin-server developers (see COPYING).
#
#         GENERATED SOURCE CODE, DO NOT EDIT EXCEPT EXPERIMENTALLY
#
###############################################################################
cmake_minimum_required(VERSION 3.30 FATAL_ERROR)

if ( NOT CMAKE_SCRIPT_MODE_FILE )
    find_package(Git QUIET)
endif()

set( GIT_COMMIT_HASH "unknown" )
set( GIT_COMMIT_HEIGHT 0 )
set( GIT_DIRTY 0 )

if ( GIT_EXECUTABLE )
    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-parse HEAD
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE GIT_COMMIT_HASH
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET )

    if ( NOT GIT_COMMIT_HASH )
        set( GIT_COMMIT_HASH "unknown" )
    endif()

    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-list --count HEAD
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE GIT_COMMIT_HEIGHT
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET )

    if ( NOT GIT_COMMIT_HEIGHT )
        set( GIT_COMMIT_HEIGHT 0 )
    endif()

    execute_process(
        COMMAND ${GIT_EXECUTABLE} status --porcelain
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE GIT_STATUS
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET )

    if ( GIT_STATUS )
        set( GIT_DIRTY 1 )
    endif()
endif()

set( LIBBITCOIN_VERSION_MAJOR 4 )
set( LIBBITCOIN_VERSION_MINOR 0 )
set( LIBBITCOIN_VERSION_PATCH ${GIT_COMMIT_HEIGHT} )

if ( CMAKE_SCRIPT_MODE_FILE )
    configure_file( ${CONFIGURE_INPUT} ${CONFIGURE_OUTPUT} @ONLY )
    return()
endif()

project( libbitcoin-server
  VERSION ${LIBBITCOIN_VERSION_MAJOR}.${LIBBITCOIN_VERSION_MINOR}.${LIBBITCOIN_VERSION_PATCH}
  DESCRIPTION "Bitcoin Full Node and Query Server"
  LANGUAGES C CXX )

set( CMAKE_CXX_SCAN_FOR_MODULES OFF )

set( repository_root_dir "${CMAKE_CURRENT_SOURCE_DIR}/../.." )

if ( MSVC )
  set( CMAKE_STATIC_LIBRARY_PREFIX "lib" )
  set( CMAKE_SHARED_LIBRARY_PREFIX "lib" )
  set( CMAKE_IMPORT_LIBRARY_PREFIX "lib" )

  if ( BUILD_SHARED_LIBS )
    set( CMAKE_MSVC_RUNTIME_LIBRARY
      "$<IF:$<CONFIG:Debug>,MultiThreadedDebugDLL,MultiThreadedDLL>" )
  else()
    set( CMAKE_MSVC_RUNTIME_LIBRARY
      "$<IF:$<CONFIG:Debug>,MultiThreadedDebug,MultiThreaded>" )
  endif()

  set( CMAKE_C_FLAGS_DEBUG "/Od /Ob1 /Oi /Gy /RTC1 /Zi" )
  set( CMAKE_CXX_FLAGS_DEBUG "/Od /Ob1 /Oi /Gy /RTC1 /Zi" )
  set( CMAKE_C_FLAGS_RELEASE "/O2 /Ob2 /Oi /Ot /Oy /GT /Qpar /Gy /GF /GS- /guard:cf- /Zi" )
  set( CMAKE_CXX_FLAGS_RELEASE "/O2 /Ob2 /Oi /Ot /Oy /GT /Qpar /Gy /GF /GS- /guard:cf- /Zi" )

  add_compile_options(
    /W4
    /permissive-
    /Zc:inline
    /bigobj
    /Zc:__cplusplus
    /Zc:preprocessor
    $<$<CXX_COMPILER_ID:Clang>:-Wno-unused-command-line-argument>
  )

  add_compile_definitions(
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WIN32_WINNT=0x0A00
    $<$<CONFIG:Debug>:_DEBUG>
    $<$<CONFIG:Debug>:_CRTDBG_MAP_ALLOC>
    $<$<CONFIG:Release>:NDEBUG>
  )

  add_link_options(
    /ignore:4099
    $<$<CONFIG:Debug>:/DEBUG>
    $<$<CONFIG:Release>:/DEBUG>
    $<$<CONFIG:Release>:/OPT:REF>
    $<$<CONFIG:Release>:/OPT:ICF>
  )
endif()

# Link POSIX threads on BSD.
if ( CMAKE_SYSTEM_NAME MATCHES "BSD" )
  set( THREADS_PREFER_PTHREAD_FLAG ON )
  find_package( Threads REQUIRED )
  link_libraries( Threads::Threads )
endif()

include(CheckCCompilerFlag)
include(CheckCXXCompilerFlag)
include(CheckCXXSourceCompiles)

#------------------------------------------------------------------------------
# Project options.
#------------------------------------------------------------------------------
option( with-self-tests "Compile self tests." OFF )
option( with-tests "Compile with unit tests." ON )
option( with-console "Compile with console application." ON )
option( with-web "Compile web pages into the console application." ON )

#------------------------------------------------------------------------------
# Dependencies.
#------------------------------------------------------------------------------
if ( BUILD_SHARED_LIBS )
  set( libbitcoin-node_USE_STATIC_LIBS "OFF" )
else()
  set( libbitcoin-node_USE_STATIC_LIBS "ON" )
endif()

find_package( libbitcoin-node 4.0.0 REQUIRED )
set( libbitcoin_node_VERSION ${libbitcoin-node_VERSION} )

#------------------------------------------------------------------------------
# Architecture options.
#------------------------------------------------------------------------------

#------------------------------------------------------------------------------
# Compiler options.
#------------------------------------------------------------------------------
if ( NOT MSVC )

  check_cxx_compiler_flag( "-Wall" HAS_FLAG_WALL )
  if ( !HAS_FLAG_WALL )
      message( FATAL_ERROR "Compiler does not support '-Wall'." )
  endif()

  check_cxx_compiler_flag( "-Wextra" HAS_FLAG_WEXTRA )
  if ( !HAS_FLAG_WEXTRA )
      message( FATAL_ERROR "Compiler does not support '-Wextra'." )
  endif()

  check_cxx_compiler_flag( "-Wno-reorder" HAS_FLAG_WNO-REORDER )
  if ( !HAS_FLAG_WNO-REORDER )
      message( FATAL_ERROR "Compiler does not support '-Wno-reorder'." )
  endif()

  check_cxx_compiler_flag( "-Wno-missing-field-initializers" HAS_FLAG_WNO-MISSING-FIELD-INITIALIZERS )
  if ( !HAS_FLAG_WNO-MISSING-FIELD-INITIALIZERS )
      message( FATAL_ERROR "Compiler does not support '-Wno-missing-field-initializers'." )
  endif()

  check_cxx_compiler_flag( "-Wno-missing-braces" HAS_FLAG_WNO-MISSING-BRACES )
  if ( !HAS_FLAG_WNO-MISSING-BRACES )
      message( FATAL_ERROR "Compiler does not support '-Wno-missing-braces'." )
  endif()

  check_cxx_compiler_flag( "-Wno-comment" HAS_FLAG_WNO-COMMENT )
  if ( !HAS_FLAG_WNO-COMMENT )
      message( FATAL_ERROR "Compiler does not support '-Wno-comment'." )
  endif()

  check_cxx_compiler_flag( "-Wno-deprecated-copy" HAS_FLAG_WNO-DEPRECATED-COPY )
  if ( !HAS_FLAG_WNO-DEPRECATED-COPY )
      message( FATAL_ERROR "Compiler does not support '-Wno-deprecated-copy'." )
  endif()

  if ( "${CMAKE_CXX_COMPILER_ID}" STREQUAL "Clang" )
    check_cxx_compiler_flag( "-Wno-mismatched-tags" HAS_FLAG_WNO-MISMATCHED-TAGS )
    if ( !HAS_FLAG_WNO-MISMATCHED-TAGS )
        message( FATAL_ERROR "Compiler does not support '-Wno-mismatched-tags'." )
    endif()
  endif()

  check_cxx_compiler_flag( "-fstack-protector-all" HAS_FLAG_FSTACK-PROTECTOR-ALL )
  if ( !HAS_FLAG_FSTACK-PROTECTOR-ALL )
      message( FATAL_ERROR "Compiler does not support '-fstack-protector-all'." )
  endif()

  check_cxx_compiler_flag( "-Wno-ignored-attributes" HAS_FLAG_WNO-IGNORED-ATTRIBUTES )
  if ( !HAS_FLAG_WNO-IGNORED-ATTRIBUTES )
      message( FATAL_ERROR "Compiler does not support '-Wno-ignored-attributes'." )
  endif()

  check_cxx_compiler_flag( "-Wno-long-long" HAS_FLAG_WNO-LONG-LONG )
  if ( !HAS_FLAG_WNO-LONG-LONG )
      message( FATAL_ERROR "Compiler does not support '-Wno-long-long'." )
  endif()

  if ( "${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU" )
    check_cxx_compiler_flag( "-fno-var-tracking-assignments" HAS_FLAG_FNO-VAR-TRACKING-ASSIGNMENTS )
    if ( !HAS_FLAG_FNO-VAR-TRACKING-ASSIGNMENTS )
        message( FATAL_ERROR "Compiler does not support '-fno-var-tracking-assignments'." )
    endif()
  endif()
endif()

#------------------------------------------------------------------------------
# Linker options.
#------------------------------------------------------------------------------
include(CheckLinkerFlag)

#------------------------------------------------------------------------------
# Configurable file(s).
#------------------------------------------------------------------------------

configure_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/../../include/bitcoin/server/version.hpp.in
  ${CMAKE_CURRENT_BINARY_DIR}/include/bitcoin/server/version.hpp
  @ONLY )

configure_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/../../src/version.cpp.in
  ${CMAKE_CURRENT_BINARY_DIR}/src/version.cpp
  @ONLY )

#------------------------------------------------------------------------------
# libbitcoin-server library
#------------------------------------------------------------------------------
add_library( libbitcoin-server )
add_library( bitcoin::server ALIAS libbitcoin-server )

target_compile_features( libbitcoin-server
  PUBLIC
    cxx_std_20
)

if ( NOT MSVC )
  target_compile_options( libbitcoin-server
    PRIVATE
      -Wall
      -Wextra
      $<$<COMPILE_LANGUAGE:CXX>:-Wno-reorder>
      $<$<COMPILE_LANGUAGE:CXX>:-Wno-missing-field-initializers>
      $<$<COMPILE_LANGUAGE:CXX>:-Wno-missing-braces>
      $<$<COMPILE_LANGUAGE:CXX>:-Wno-comment>
      $<$<COMPILE_LANGUAGE:CXX>:-Wno-deprecated-copy>
      $<$<CXX_COMPILER_ID:Clang>:-Wno-mismatched-tags>
      $<$<COMPILE_LANGUAGE:CXX>:-fstack-protector-all>
  )
endif()

target_compile_definitions( libbitcoin-server
  PUBLIC
    $<$<BOOL:${with-self-tests}>:WITH_SELF_TESTS>
)

if ( MSVC )
  if ( BUILD_SHARED_LIBS )
    target_compile_definitions( libbitcoin-server
      PRIVATE
        BCS_DLL
        _DLL
        _WINDLL
    )
  else()
    target_compile_definitions( libbitcoin-server
      PUBLIC
        BCS_STATIC
      PRIVATE
        _LIB
    )
  endif()
endif()

file( GLOB_RECURSE libbitcoin_server_HEADERS CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/../../include/*.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../include/*.hpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../include/*.ipp"
)

file( GLOB_RECURSE libbitcoin_server_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/../../src/*.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../src/*.cpp"
)

target_sources( libbitcoin-server
  PUBLIC
    FILE_SET HEADERS
    BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/../../include"
    FILES
      ${libbitcoin_server_HEADERS}
    FILE_SET HEADERS
    BASE_DIRS "${CMAKE_CURRENT_BINARY_DIR}/include"
    FILES
      "${CMAKE_CURRENT_BINARY_DIR}/include/bitcoin/server/version.hpp"
  PRIVATE
    ${libbitcoin_server_SOURCES}
)

target_include_directories( libbitcoin-server
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../include>
    $<INSTALL_INTERFACE:include>
)

target_link_libraries( libbitcoin-server
  PUBLIC
    bitcoin::node
)

add_custom_target( libbitcoin-server-version.cpp
  COMMAND ${CMAKE_COMMAND}
    -DGIT_EXECUTABLE=${GIT_EXECUTABLE}
    -DCONFIGURE_INPUT=${CMAKE_CURRENT_SOURCE_DIR}/../../src/version.cpp.in
    -DCONFIGURE_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/src/version.cpp
    -P ${CMAKE_CURRENT_LIST_FILE}
  WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
  BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/src/version.cpp
  VERBATIM )

add_dependencies( libbitcoin-server libbitcoin-server-version.cpp )
target_sources( libbitcoin-server PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/src/version.cpp )

set_target_properties( libbitcoin-server
  PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    EXPORT_NAME server
    OUTPUT_NAME bitcoin-server
)

#------------------------------------------------------------------------------
# libbitcoin-server-test tests
#------------------------------------------------------------------------------
if ( with-tests )
  add_executable( libbitcoin-server-test )

  enable_testing()

  add_test( NAME libbitcoin-server-test
    COMMAND libbitcoin-server-test
    --run_test=*
    --log_level=warning
    --show_progress=no
    --detect_memory_leak=0
    --report_level=no
    --build_info=yes
  )

  if ( WIN32 AND BUILD_SHARED_LIBS )
    set_tests_properties( libbitcoin-server-test
      PROPERTIES
        ENVIRONMENT_MODIFICATION
          "PATH=path_list_prepend:$<JOIN:$<TARGET_RUNTIME_DLL_DIRS:libbitcoin-server-test>,\;>"
    )
  endif()

  target_compile_features( libbitcoin-server-test
    PUBLIC
      cxx_std_20
  )

  if ( NOT MSVC )
    target_compile_options( libbitcoin-server-test
      PRIVATE
        -Wall
        -Wextra
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-reorder>
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-missing-field-initializers>
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-missing-braces>
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-comment>
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-deprecated-copy>
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-ignored-attributes>
        $<$<CXX_COMPILER_ID:Clang>:-Wno-mismatched-tags>
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-long-long>
        $<$<CXX_COMPILER_ID:GNU>:-fno-var-tracking-assignments>
        $<$<COMPILE_LANGUAGE:CXX>:-fstack-protector-all>
    )
  endif()

  if ( MSVC )
    target_compile_definitions( libbitcoin-server-test
      PRIVATE
        _CONSOLE
    )
  endif()

  file( GLOB_RECURSE libbitcoin_server_test_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/../../test/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../test/*.cpp"
  )

  target_sources( libbitcoin-server-test
    PRIVATE
      ${libbitcoin_server_test_SOURCES}
  )

  target_link_libraries( libbitcoin-server-test
    PRIVATE
      bitcoin::server
  )

  set_target_properties( libbitcoin-server-test
    PROPERTIES
      VERSION ${PROJECT_VERSION}
      SOVERSION ${PROJECT_VERSION_MAJOR}
  )
endif()

#------------------------------------------------------------------------------
# bitcoin-server executable
#------------------------------------------------------------------------------
if ( with-console )
  add_library( bitcoin-server-objects STATIC )

  target_compile_features( bitcoin-server-objects
    PUBLIC
      cxx_std_20
  )

  if ( NOT MSVC )
    target_compile_options( bitcoin-server-objects
      PRIVATE
        -Wall
        -Wextra
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-reorder>
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-missing-field-initializers>
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-missing-braces>
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-comment>
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-deprecated-copy>
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-ignored-attributes>
        $<$<CXX_COMPILER_ID:Clang>:-Wno-mismatched-tags>
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-long-long>
        $<$<CXX_COMPILER_ID:GNU>:-fno-var-tracking-assignments>
        $<$<COMPILE_LANGUAGE:CXX>:-fstack-protector-all>
    )
  endif()

  target_compile_definitions( bitcoin-server-objects
    PRIVATE
      $<$<BOOL:${with-web}>:WITH_WEB>
  )

  if ( MSVC )
    target_compile_definitions( bitcoin-server-objects
      PRIVATE
        _CONSOLE
    )
  endif()

  file( GLOB_RECURSE bitcoin_server_objects_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/../../console/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../console/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../console/*.ipp"
  )

  file( GLOB_RECURSE bitcoin_server_objects_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/../../console/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../console/*.cpp"
  )

  set( bitcoin_server_objects_BASELINE ${bitcoin_server_objects_SOURCES} )
  list( FILTER bitcoin_server_objects_BASELINE INCLUDE REGEX "/baseline[.]cpp$" )
  list( FILTER bitcoin_server_objects_SOURCES EXCLUDE REGEX "/baseline[.]cpp$" )
  list( PREPEND bitcoin_server_objects_SOURCES ${bitcoin_server_objects_BASELINE} )

  target_sources( bitcoin-server-objects
    PRIVATE
      FILE_SET HEADERS
      BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/../../console"
      FILES
        ${bitcoin_server_objects_HEADERS}
    PRIVATE
      ${bitcoin_server_objects_SOURCES}
  )

  target_include_directories( bitcoin-server-objects
    PRIVATE
      $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../console>
      $<INSTALL_INTERFACE:console>
  )

  target_link_libraries( bitcoin-server-objects
    PRIVATE
      bitcoin::server
  )

  file( CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bitcoin-server.cpp" CONTENT "" )
  add_executable( bitcoin-server "${CMAKE_CURRENT_BINARY_DIR}/bitcoin-server.cpp" )

  if ( WIN32 )
    file( GLOB bitcoin_server_RESOURCES CONFIGURE_DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/../../builds/msvc/*.rc" )
    target_sources( bitcoin-server PRIVATE ${bitcoin_server_RESOURCES} )
    target_include_directories( bitcoin-server
      PRIVATE
        $<TARGET_PROPERTY:bitcoin-server-objects,INCLUDE_DIRECTORIES>
    )

    if ( MSVC )
      target_link_options( bitcoin-server PRIVATE /MANIFEST:NO )
    endif()
  endif()

  target_link_libraries( bitcoin-server
    PRIVATE
      $<LINK_LIBRARY:WHOLE_ARCHIVE,bitcoin-server-objects>
  )

  set_target_properties( bitcoin-server
    PROPERTIES
      VERSION ${PROJECT_VERSION}
      SOVERSION ${PROJECT_VERSION_MAJOR}
      EXPORT_NAME server
      OUTPUT_NAME bs
  )
endif()

#------------------------------------------------------------------------------
# Installation routine.
#------------------------------------------------------------------------------
include( GNUInstallDirs )
include( CMakePackageConfigHelpers )

install( TARGETS libbitcoin-server
  EXPORT libbitcoin-server-targets
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
  FILE_SET HEADERS
)

install( EXPORT libbitcoin-server-targets
  NAMESPACE bitcoin::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/libbitcoin-server
  FILE libbitcoin-server-targets.cmake
)

configure_package_config_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/libbitcoin-server-config.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/libbitcoin-server-config.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/libbitcoin-server
)

write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/libbitcoin-server-config-version.cmake"
  VERSION ${PACKAGE_VERSION}
  COMPATIBILITY SameMajorVersion
)

install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/libbitcoin-server-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/libbitcoin-server-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/libbitcoin-server
)
if ( with-console )
  install( TARGETS bitcoin-server
    EXPORT bitcoin-server-targets
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    FILE_SET HEADERS
  )

endif()
