# CMake for WWIV Daemon

find_package(nlohmann_json CONFIG REQUIRED)

set(WWIVD_SOURCES 
    country_lookup.cpp
	ips.cpp
    irc_bridge.cpp
    irc_connection.cpp
    irc_session.cpp
    irc_socket.cpp
	nets.cpp
    node_manager.cpp
    node_process.cpp
    proxy.cpp
    sessions.cpp
    shutdown.cpp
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
if (NOT OS2)
  # For TLS to the IRC server and to the country web services.
  find_package(MbedTLS CONFIG REQUIRED)
  target_sources(wwivd_lib PRIVATE irc_connection_tls.cpp)
  if (WIN32)
    target_sources(wwivd_lib PRIVATE irc_cert_win32.cpp)
  endif()
  target_link_libraries(wwivd_lib MbedTLS::mbedtls MbedTLS::mbedcrypto MbedTLS::mbedx509)
  target_compile_definitions(wwivd_lib PUBLIC WWIVD_HAS_TLS)
  # PUBLIC, since everything that includes httplib.h has to agree on it.
  target_compile_definitions(wwivd_lib PUBLIC CPPHTTPLIB_MBEDTLS_SUPPORT)

  # For country databases.
  find_package(maxminddb CONFIG REQUIRED)
  target_link_libraries(wwivd_lib maxminddb::maxminddb)
  target_compile_definitions(wwivd_lib PRIVATE WWIVD_HAS_MAXMINDDB)
  if (WIN32 AND WWIV_INSTALL)
    # mbedTLS uses it for its locks. vcpkg copies it next to the programs in the
    # build directory, but the release zip needs it too.
    install(FILES "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/pthreadVC3.dll" DESTINATION .)
  endif()
endif()
add_executable(wwivd ${WWIVD_MAIN})
target_link_libraries(wwivd wwivd_lib)

## Tests
if (WWIV_BUILD_TESTS)

  set(test_sources
    country_lookup_test.cpp
    ips_test.cpp
    irc_bridge_test.cpp
    irc_connection_test.cpp
    irc_session_test.cpp
    nets_test.cpp
    node_manager_test.cpp
    node_process_test.cpp
    proxy_test.cpp
    sessions_test.cpp
    wwivd_http_test.cpp
    wwivd_non_http_test.cpp
  )
  if (UNIX)
    list(APPEND test_sources shutdown_test.cpp wwivd_unix_test.cpp)
  endif()
  list(APPEND test_sources wwivd_test_main.cpp)

  add_executable(wwivd_tests ${test_sources})
  set_max_warnings(wwivd_tests)
  target_link_libraries(wwivd_tests wwivd_lib sdk_fixtures core_fixtures core sdk GTest::gtest)
  gtest_discover_tests(wwivd_tests)

endif()


