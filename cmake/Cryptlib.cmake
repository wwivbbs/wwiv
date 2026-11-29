# Cryptlib (used for SSH support in the BBS), from the deps/cryptlib
# submodule (https://github.com/wwivbbs/cryptlib, a fork of
# https://github.com/cryptlib/cryptlib).
#
# Defines the imported target "cryptlib":
#   Windows: the prebuilt cl32.dll / cl32.lib that ship with cryptlib. It is a
#            SHARED imported library, so wwiv_copy_runtime_dlls() can copy the
#            DLL next to executables. Also sets CL32_DLL for the install rules.
#   Others:  libcl.a, built with cryptlib's own makefile. The makefile builds
#            in its source directory, so the submodule is marked
#            "ignore = dirty" in .gitmodules.
#
# Configure with -DWWIV_SSH_CRYPTLIB=OFF to build without cryptlib (no SSH).

set(WWIV_CRYPTLIB_DIR "${PROJECT_SOURCE_DIR}/deps/cryptlib")

if (WIN32)
  add_library(cryptlib SHARED IMPORTED GLOBAL)
  set_target_properties(cryptlib PROPERTIES
    IMPORTED_LOCATION "${WWIV_CRYPTLIB_DIR}/cl32.dll"
    IMPORTED_IMPLIB   "${WWIV_CRYPTLIB_DIR}/cl32.lib"
  )
  # Used by the install rules in the top-level CMakeLists.txt
  set(CL32_DLL "${WWIV_CRYPTLIB_DIR}/cl32.dll")
  message(STATUS "Setting CL32_DLL: ${CL32_DLL}")
else()
  add_library(cryptlib STATIC IMPORTED GLOBAL)
  set(LIBCL_A "${WWIV_CRYPTLIB_DIR}/libcl.a")

  # Build with one make job per core. Its recursive makes pass $(MAKE), so
  # they share the jobserver and the -j reaches the compiles.
  include(ProcessorCount)
  ProcessorCount(_cryptlib_jobs)
  if (_cryptlib_jobs EQUAL 0)
    set(_cryptlib_jobs 1)
  endif()
  set(_cryptlib_make make "-j${_cryptlib_jobs}")

  # Use ccache for cryptlib's compiles too, when it's WWIV's compiler cache.
  # The makefile passes the compiler around as a single word and picks it
  # itself (clang if installed, else gcc, else cc; see tools/getcompiler.sh),
  # so a launcher can't be prepended to CC. Instead use ccache's masquerade
  # mode: a directory of symlinks named after the compilers, pointing at
  # ccache, put first in PATH. ccache then runs the real compiler of that
  # name from the rest of PATH. Only link compilers that exist, or the
  # makefile would pick a clang that isn't installed. sccache has no
  # masquerade mode, so it isn't used here.
  if (CMAKE_C_COMPILER_LAUNCHER)
    get_filename_component(_cryptlib_launcher "${CMAKE_C_COMPILER_LAUNCHER}" NAME_WE)
    if (_cryptlib_launcher STREQUAL "ccache")
      set(_cryptlib_ccache_dir "${CMAKE_BINARY_DIR}/cryptlib-ccache")
      file(REMOVE_RECURSE "${_cryptlib_ccache_dir}")
      file(MAKE_DIRECTORY "${_cryptlib_ccache_dir}")
      foreach(_cc clang gcc cc)
        find_program(_cryptlib_real_cc NAMES ${_cc} NO_CACHE)
        if (_cryptlib_real_cc)
          file(CREATE_LINK "${CMAKE_C_COMPILER_LAUNCHER}" "${_cryptlib_ccache_dir}/${_cc}" SYMBOLIC)
        endif()
        unset(_cryptlib_real_cc)
      endforeach()
      # A wrapper script puts the directory first in PATH when the build runs
      # (so PATH isn't frozen at configure time) and then runs make.
      set(_cryptlib_wrapper "${CMAKE_BINARY_DIR}/cryptlib-make.sh")
      file(WRITE "${_cryptlib_wrapper}"
           "#!/bin/sh\nOLDPATH=\"$PATH\"\nPATH=\"${_cryptlib_ccache_dir}:$PATH\"\nexport PATH\n"
           "t() { date +%s.%N; }\n"
           "s=$(t); \"$@\"; rc=$?; echo \"DEBUG A ccache-cold $* : $(awk \"BEGIN{print $(t) - $s}\")s rc=$rc\" >&2\n"
           "make clean >/dev/null 2>&1; s=$(t); \"$@\" >/dev/null 2>&1; echo \"DEBUG B ccache-warm $* : $(awk \"BEGIN{print $(t) - $s}\")s\" >&2\n"
           "make clean >/dev/null 2>&1; s=$(t); PATH=\"$OLDPATH\" \"$@\" >/dev/null 2>&1; echo \"DEBUG C nocache $* : $(awk \"BEGIN{print $(t) - $s}\")s\" >&2\n"
           "make clean >/dev/null 2>&1; s=$(t); PATH=\"$OLDPATH\" \"$1\" \"$3\" >/dev/null 2>&1; rc=$?; echo \"DEBUG D nocache serial $1 $3 : $(awk \"BEGIN{print $(t) - $s}\")s rc=$rc\" >&2\n"
           "exit $rc\n")
      set(_cryptlib_make sh "${_cryptlib_wrapper}" ${_cryptlib_make})
      message(STATUS "Cryptlib: building with ${_cryptlib_jobs} jobs through ccache")
    endif()
  endif()

  add_custom_command(
    OUTPUT "${LIBCL_A}"
    # XCFLAGS is added to the makefile's own CFLAGS. -w: cryptlib is
    # third-party code, so don't bury WWIV's own warnings under its warnings.
    COMMAND ${_cryptlib_make} "XCFLAGS=-w -DUSE_SSH_CTR -DUSE_DES"
    WORKING_DIRECTORY "${WWIV_CRYPTLIB_DIR}"
    COMMENT "Building cryptlib with its makefile"
    VERBATIM
  )
  add_custom_target(cryptlib_builder DEPENDS "${LIBCL_A}")
  add_dependencies(cryptlib cryptlib_builder)
  set_target_properties(cryptlib PROPERTIES IMPORTED_LOCATION "${LIBCL_A}")

  # Libraries libcl.a itself needs, so they come after it on the link line
  # (GNU ld only searches libraries that follow the one that needs them).
  # See tools/getlibs.sh: on Linux that's -lresolv -lpthread (-ldl), and
  # tools/ccopts.sh builds with the system zlib whenever
  # /usr/include/zlib.h exists.
  set(_cryptlib_deps)
  find_package(Threads REQUIRED)
  list(APPEND _cryptlib_deps Threads::Threads ${CMAKE_DL_LIBS})
  find_library(WWIV_RESOLV_LIBRARY resolv)
  if (WWIV_RESOLV_LIBRARY)
    list(APPEND _cryptlib_deps "${WWIV_RESOLV_LIBRARY}")
  endif()
  if (EXISTS "/usr/include/zlib.h")
    find_package(ZLIB REQUIRED)
    list(APPEND _cryptlib_deps ZLIB::ZLIB)
  endif()
  set_target_properties(cryptlib PROPERTIES INTERFACE_LINK_LIBRARIES "${_cryptlib_deps}")
endif()

set_target_properties(cryptlib PROPERTIES
  INTERFACE_INCLUDE_DIRECTORIES "${WWIV_CRYPTLIB_DIR}"
)
