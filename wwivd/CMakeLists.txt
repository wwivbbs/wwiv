# CMake for WWIV Daemon

find_package(nlohmann_json CONFIG REQUIRED)

set(WWIVD_SOURCES 
	country_lookup.cpp
	ips.cpp
	nets.cpp
    node_manager.cpp
    node_process.cpp
    proxy.cpp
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
add_executable(wwivd ${WWIVD_MAIN})
target_link_libraries(wwivd wwivd_lib)

## Tests
if (WWIV_BUILD_TESTS)

  set(test_sources
    country_lookup_test.cpp
    ips_test.cpp
    nets_test.cpp
    node_manager_test.cpp
    node_process_test.cpp
    proxy_test.cpp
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
  target_link_libraries(wwivd_tests wwivd_lib core_fixtures core sdk GTest::gtest)
  gtest_discover_tests(wwivd_tests)

endif()


