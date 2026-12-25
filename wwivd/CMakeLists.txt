# CMake for WWIV Daemon

find_package(nlohmann_json CONFIG REQUIRED)

set(WWIVD_SOURCES 
	ips.cpp
    irc_bridge.cpp
    irc_connection.cpp
    irc_session.cpp
	nets.cpp
    node_manager.cpp
    node_process.cpp
    sessions.cpp
    signals.cpp
    wwivd_http.cpp
    wwivd_non_http.cpp
    )

set(WWIVD_MAIN wwivd.cpp)

if (UNIX)
  find_package (Threads)
  list(APPEND WWIVD_SOURCES wwivd_unix.cpp)
  if(CMAKE_SYSTEM_NAME MATCHES "SunOS.*")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -lsocket -lnsl -lkstat -lssp")
  endif()
elseif(WIN32)
    list(APPEND WWIVD_SOURCES wwivd_win.cpp)
elseif(OS2)
  list(APPEND WWIVD_SOURCES wwivd_os2.cpp)
endif()

add_library(wwivd_lib ${WWIVD_SOURCES})
set_max_warnings(wwivd_lib)
target_link_libraries(wwivd_lib sdk core sdk ${CMAKE_THREAD_LIBS_INIT})
if (WWIV_SSH_CRYPTLIB AND NOT OS2)
  # For TLS to the IRC server.
  target_sources(wwivd_lib PRIVATE irc_connection_tls.cpp)
  target_link_libraries(wwivd_lib cryptlib)
  target_compile_definitions(wwivd_lib PUBLIC WWIV_HAS_CRYPTLIB)
endif()
add_executable(wwivd ${WWIVD_MAIN})
target_link_libraries(wwivd wwivd_lib)
if (WWIV_SSH_CRYPTLIB AND NOT OS2)
  # Copies cl32.dll next to wwivd.exe on Windows.
  wwiv_copy_runtime_dlls(wwivd)
endif()

## Tests
if (WWIV_BUILD_TESTS)

  set(test_sources
    ips_test.cpp
    irc_bridge_test.cpp
    irc_session_test.cpp
    nets_test.cpp
    node_manager_test.cpp
    node_process_test.cpp
    sessions_test.cpp
    wwivd_http_test.cpp
    wwivd_non_http_test.cpp
  )
  if (UNIX)
    list(APPEND test_sources wwivd_unix_test.cpp)
  endif()
  list(APPEND test_sources wwivd_test_main.cpp)

  add_executable(wwivd_tests ${test_sources})
  set_max_warnings(wwivd_tests)
  target_link_libraries(wwivd_tests wwivd_lib sdk_fixtures core_fixtures core sdk GTest::gtest)
  if (WWIV_SSH_CRYPTLIB AND NOT OS2)
    wwiv_copy_runtime_dlls(wwivd_tests)
    # Both copy cl32.dll to the same directory, and vcpkg's post-link step
    # opens the DLLs there, so don't do that at the same time.
    add_dependencies(wwivd_tests wwivd)
  endif()
  gtest_discover_tests(wwivd_tests)

endif()


