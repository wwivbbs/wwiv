############################################################################### 
#
# CMake for WWIV

cmake_minimum_required(VERSION 3.21 FATAL_ERROR)

if(POLICY CMP0092)
  # MSVC warning flags are not in CMAKE_<LANG>_FLAGS by default.
  cmake_policy(SET CMP0092 NEW)
endif()
if(POLICY CMP0141)
  # MSVC debug info format is chosen by CMAKE_MSVC_DEBUG_INFORMATION_FORMAT,
  # which cmake/BuildSpeed.cmake uses to select /Z7 for ccache/sccache. The
  # default is unchanged (/Zi for Debug). Must be set before project().
  cmake_policy(SET CMP0141 NEW)
endif()

# SSH support in the BBS, and the library it uses:
#   cryptlib: the deps/cryptlib submodule (see cmake/Cryptlib.cmake).
#   libssh:   libssh and OpenSSL from vcpkg (the "libssh" feature in vcpkg.json).
#   deucessh: the deps/deucessh submodule, with OpenSSL from vcpkg (the
#             "deucessh" feature in vcpkg.json).
#   off:      no SSH.
# This has to be decided before project() since that is when vcpkg installs the
# packages from vcpkg.json. WWIV_SSH_CRYPTLIB=OFF is the old way to say "off".
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "OS2" OR (DEFINED WWIV_SSH_CRYPTLIB AND NOT WWIV_SSH_CRYPTLIB))
  set(_wwiv_ssh_default "off")
else()
  set(_wwiv_ssh_default "cryptlib")
endif()
set(WWIV_SSH "${_wwiv_ssh_default}" CACHE STRING "SSH support in the BBS: cryptlib, libssh, deucessh or off")
set_property(CACHE WWIV_SSH PROPERTY STRINGS cryptlib libssh deucessh off)
if(NOT WWIV_SSH MATCHES "^(cryptlib|libssh|deucessh|off)$")
  message(FATAL_ERROR "WWIV_SSH is \"${WWIV_SSH}\"; it must be cryptlib, libssh, deucessh or off.")
endif()

# Required git submodules. Fail early with a useful message instead of a
# confusing error later on.
set(_wwiv_required_submodule_files
  "vcpkg/scripts/buildsystems/vcpkg.cmake"
  "deps/pdcurses/CMakeLists.txt"
)
if(WWIV_SSH STREQUAL "cryptlib")
  list(APPEND _wwiv_required_submodule_files "deps/cryptlib/makefile")
elseif(WWIV_SSH STREQUAL "deucessh")
  list(APPEND _wwiv_required_submodule_files "deps/deucessh/CMakeLists.txt")
endif()
foreach(_f IN LISTS _wwiv_required_submodule_files)
  if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_f}")
    message(FATAL_ERROR
      "Missing ${_f}: the git submodules have not been checked out.\n"
      "Run this from the top of the source tree and then configure again:\n"
      "    git submodule update --init --recursive")
  endif()
endforeach()

# Dependencies come from vcpkg (see vcpkg.json). This is the one place the
# toolchain is chosen; it defaults to the vcpkg submodule but you can pass
# -DCMAKE_TOOLCHAIN_FILE=... to use a different vcpkg install. The first
# configure builds all of the dependencies, so expect it to take a while.
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/vcpkg/scripts/buildsystems/vcpkg.cmake"
    CACHE FILEPATH "Vcpkg toolchain file")
endif()

# FSED spell check (Hunspell). This has to be decided before project() since
# that is when vcpkg installs the packages from vcpkg.json. Windows has no
# system Hunspell, so by default vcpkg builds it there (the "spellcheck"
# feature in vcpkg.json). Linux uses the distro package (libhunspell-dev).
option(WWIV_HUNSPELL "Include FSED spell check using Hunspell (if found)" ON)
if(CMAKE_HOST_WIN32)
  set(_wwiv_hunspell_vcpkg_default ON)
else()
  set(_wwiv_hunspell_vcpkg_default OFF)
endif()
option(WWIV_HUNSPELL_VCPKG "Have vcpkg build Hunspell (the spellcheck feature in vcpkg.json)"
  ${_wwiv_hunspell_vcpkg_default})
if(WWIV_HUNSPELL AND WWIV_HUNSPELL_VCPKG AND NOT "spellcheck" IN_LIST VCPKG_MANIFEST_FEATURES)
  list(APPEND VCPKG_MANIFEST_FEATURES "spellcheck")
endif()

# wwivbasic (wwivbasic/), the BASIC interpreter that runs WWIVbasic scripts, is
# built by default except on OS/2, which has no ANTLR runtime. Without it the
# BBS can't run scripts. It adds the "wwivbasic" feature in vcpkg.json (the
# ANTLR runtime), so like the spellcheck feature above it has to be decided
# before project().
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "OS2")
  set(_wwiv_wwivbasic_default OFF)
else()
  set(_wwiv_wwivbasic_default ON)
endif()
option(WWIV_WWIVBASIC "Build wwivbasic, the interpreter for WWIVbasic scripts"
  ${_wwiv_wwivbasic_default})
if(WWIV_WWIVBASIC AND NOT "wwivbasic" IN_LIST VCPKG_MANIFEST_FEATURES)
  list(APPEND VCPKG_MANIFEST_FEATURES "wwivbasic")
endif()

# See WWIV_SSH above.
if(WWIV_SSH MATCHES "^(libssh|deucessh)$" AND NOT WWIV_SSH IN_LIST VCPKG_MANIFEST_FEATURES)
  list(APPEND VCPKG_MANIFEST_FEATURES "${WWIV_SSH}")
endif()

project(wwiv)


list(APPEND CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)

# Set the current root as the Include directory for the compiler,
# since WWIV uses include paths like "core/foo.h"
include_directories(${CMAKE_SOURCE_DIR})

include(Common)
# ccache/sccache and mold/lld, when installed. Before any targets are created.
include(BuildSpeed)
include(FindASan)
find_package(fmt CONFIG REQUIRED)
find_package(cereal CONFIG REQUIRED)

MACRO_ENSURE_OUT_OF_SOURCE_BUILD()
ENSURE_MINIMUM_COMPILER_VERSIONS()

if(WWIV_ASAN_ENABLED)
  string(REGEX REPLACE "/RTC(su|[1su])" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
  message(STATUS "Enabling -fsanitize=address")
  message(STATUS "CMAKE_CXX_FLAGS: ${CMAKE_CXX_FLAGS}\n")
  add_compile_options(-fsanitize=address)
endif()

# fanalyzer
if(WWIV_GCC_ANALYZER_ENABLED)
  message(STATUS "Enabling -fanalyzer")
  add_compile_options(-fanalyzer)
endif()

if (WWIV_BUILD_TESTS)
  message (STATUS "WWIV_BUILD_TESTS is ON")
  find_package(GTest CONFIG REQUIRED)

  # Workaround gtest really wanting to compile with /Mtd vs /MD
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  enable_testing()
  include(GoogleTest)
endif (WWIV_BUILD_TESTS)

message(STATUS "WWIV_SSH is ${WWIV_SSH}")
if (WWIV_SSH STREQUAL "cryptlib")
  include(Cryptlib)
elseif (WWIV_SSH STREQUAL "libssh")
  find_package(libssh CONFIG REQUIRED)
elseif (WWIV_SSH STREQUAL "deucessh")
  set(DEUCESSH_CRYPTO_BACKEND "OpenSSL")
  set(DEUCESSH_BUILD_SHARED OFF)
  # EXCLUDE_FROM_ALL also keeps its headers and library out of our install.
  add_subdirectory(deps/deucessh EXCLUDE_FROM_ALL)
  if (NOT MSVC)
    # Its debug builds use -Werror, so a newer compiler could stop our build.
    target_compile_options(deucessh_static PRIVATE -Wno-error)
  endif()
endif()


if(WIN32 OR OS2)
  # We only use pdcurses on Win32
  add_definitions(-DPDC_WIDE)
  add_subdirectory(deps/pdcurses EXCLUDE_FROM_ALL)
endif()

#if (NOT OS2)
set(WWIV_BUILD_WWIVD ON)
#endif()
add_subdirectory(bbs)
add_subdirectory(binkp)
add_subdirectory(common)
add_subdirectory(core)
add_subdirectory(fsed)
add_subdirectory(lnet)
add_subdirectory(local_io)
add_subdirectory(localui)
add_subdirectory(net_core)
add_subdirectory(network)
add_subdirectory(network1)
add_subdirectory(network2)
add_subdirectory(network3)
add_subdirectory(networkb)
add_subdirectory(networkc)
add_subdirectory(networkf)
add_subdirectory(networkt)
add_subdirectory(sdk)
add_subdirectory(wwivconfig)

if (WWIV_BUILD_WWIVD)
add_subdirectory(wwivd)
endif()

add_subdirectory(wwivfsed)
add_subdirectory(wwivutil)

if (WWIV_WWIVBASIC)
  add_subdirectory(wwivbasic)
endif()

if (WWIV_INSTALL)
  # Create build.nfo
  message(STATUS "Writing ${CMAKE_BINARY_DIR}/BUILD.NFO")
  file(
    WRITE "${CMAKE_BINARY_DIR}/build.nfo"
    "Build URL $ENV{BUILD_URL}\n"
    "Build Version: $ENV{BUILD_NUMBER}\n\n"
  )

  if(WWIV_ZIP_INSTALL_FILES)
    create_datafile_archive("data" "${WWIV_INSTALL_SRC}/data")
    create_datafile_archive("inifiles" "${WWIV_INSTALL_SRC}/inifiles")
    create_datafile_archive("gfiles" "${WWIV_INSTALL_SRC}/gfiles")
    create_datafile_archive("menus" "${WWIV_INSTALL_SRC}/menus")
    create_datafile_archive("scripts" "${WWIV_INSTALL_SRC}/scripts")
    create_datafile_archive("zip-city" "${WWIV_INSTALL_SRC}/zip-city")
    create_datafile_archive("regions" "${WWIV_INSTALL_SRC}/regions")
    if (UNIX)
      create_datafile_archive("unix" "${WWIV_INSTALL_SRC}/platform/unix")
    endif()
  endif()

  install(TARGETS bbs DESTINATION .)
  install(TARGETS lnet DESTINATION .)
  install(TARGETS network DESTINATION .)
  install(TARGETS networkb DESTINATION .)
  install(TARGETS networkc DESTINATION .)
  install(TARGETS networkf DESTINATION .)
  install(TARGETS networkt DESTINATION .)
  install(TARGETS network1 DESTINATION .)
  install(TARGETS network2 DESTINATION .)
  install(TARGETS network3 DESTINATION .)
  install(TARGETS wwivconfig DESTINATION .)
  install(TARGETS wwivfsed DESTINATION .)
if(WWIV_BUILD_WWIVD)
  install(TARGETS wwivd DESTINATION .)
endif()
  install(TARGETS wwivutil DESTINATION .)

  if (UNIX)
    set(PLATFORM_DIR "${WWIV_INSTALL_SRC}/platform/unix")
    # Copy shell scripts, rest can be from unix.zip
    file(GLOB PLATFORM_FILES "${PLATFORM_DIR}/*.sh" "${PLATFORM_DIR}/*.bash")
    foreach(file ${PLATFORM_FILES})
      message(DEBUG "Installing Platform Specific File: ${file}")
      INSTALL(FILES "${file}" 
              PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
              DESTINATION .)
    endforeach()
  elseif(WIN32)
    set(PLATFORM_DIR "${WWIV_INSTALL_SRC}/platform/win32")
    file(GLOB PLATFORM_FILES "${PLATFORM_DIR}/*")
    foreach(file ${PLATFORM_FILES})
      message(DEBUG "Installing Platform Specific File: ${file}")
      INSTALL(FILES "${file}" DESTINATION .)
    endforeach()
    if (CL32_DLL)
      INSTALL(FILES "${CL32_DLL}" DESTINATION .)
    endif()
    if (WWIV_SSH MATCHES "^(libssh|deucessh)$")
      # vcpkg copies these next to the programs in the build directory, but the
      # release zip needs them too.
      file(GLOB _libcrypto_dll "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/libcrypto*.dll")
      INSTALL(FILES ${_libcrypto_dll} DESTINATION .)
    endif()
    if (WWIV_SSH STREQUAL "libssh")
      INSTALL(FILES "$<TARGET_FILE:ssh>" DESTINATION .)
    endif()

  elseif(OS2)
    set(PLATFORM_DIR "${WWIV_INSTALL_SRC}/platform/os2")
    file(GLOB PLATFORM_FILES "${PLATFORM_DIR}/*")
    foreach(file ${PLATFORM_FILES})
      message(DEBUG "Installing Platform Specific File: ${file}")
      INSTALL(FILES "${file}" DESTINATION .)
    endforeach()
  endif()

  file(GLOB DOCS_FILES "${WWIV_INSTALL_SRC}/docs/*")
  foreach(file ${DOCS_FILES})
    INSTALL(FILES "${file}" DESTINATION .)
  endforeach()
endif (WWIV_INSTALL)
