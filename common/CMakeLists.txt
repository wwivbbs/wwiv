# CMake for WWIV
Include(FindWWIVCurses)

set(COMMON_SOURCES 
 "bgetch.cpp"
 "checka.cpp"
 "com.cpp"
 "context.cpp"
 "datetime.cpp"
 "full_screen.cpp"
 "input.cpp"
 "input_line_editor.cpp"
 "input_range.cpp"
 "iobase.cpp"
 "language.cpp"
 "macro_context.cpp"
 "menus/menu_data_util.cpp"
 "menus/menu_generator.cpp"
 "message_editor_data.cpp"
 "mouse.cpp"
 "null_remote_io.cpp"
 "output.cpp"
 "pause.cpp"
 "pipe_expr.cpp"
 "printfile.cpp"
 "image_preview.cpp"
 "stb_image_impl.cpp"
 "quote.cpp"
 "remote_io.cpp"
 "remote_socket_io.cpp"
 "terminal_caps.cpp"
 "value/bbsvalueprovider.cpp"
 "value/uservalueprovider.cpp"
 "workspace.cpp"
)

add_library(
  common 
  ${COMMON_SOURCES} 
) 

# libwebp decoder (deps/libwebp, v1.5.0, BSD license), used by
# image_preview.cpp to decode WebP files. Portable C only for the parts that
# pick CPU specific code at run time; the SSE2/SSE4.1/NEON files are built in
# but only used on those CPUs.
file(GLOB WWIV_LIBWEBP_SOURCES
  "${CMAKE_SOURCE_DIR}/deps/libwebp/src/dec/*.c"
  "${CMAKE_SOURCE_DIR}/deps/libwebp/src/dsp/*.c"
  "${CMAKE_SOURCE_DIR}/deps/libwebp/src/utils/*.c"
)
add_library(wwiv_libwebp STATIC ${WWIV_LIBWEBP_SOURCES})
target_include_directories(wwiv_libwebp PRIVATE ${CMAKE_SOURCE_DIR}/deps/libwebp)
if (MSVC)
  target_compile_options(wwiv_libwebp PRIVATE /W0)
else()
  target_compile_options(wwiv_libwebp PRIVATE -w)
endif()
set_target_properties(wwiv_libwebp PROPERTIES C_STANDARD 99)

target_link_libraries(
  common 
  fmt::fmt-header-only
  local_io 
  core 
  sdk 
  wwiv_libwebp
)

if (OS2 OR WIN32)
  target_sources(common PRIVATE "remote_pipe_io.cpp")
endif()

set_max_warnings(common)

target_include_directories(common PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

# Tests

if (WWIV_BUILD_TESTS)

  set(common_test_sources
    "acs_test.cpp"
    "datetime_test.cpp"
    "door_input_filter_test.cpp"
    "input_line_editor_test.cpp"
    "input_range_test.cpp"
    "common_test_main.cpp"
    "menu_data_util_test.cpp"
    "mouse_test.cpp"
    "pipe_expr_test.cpp"
    "remote_socket_io_test.cpp"
    "terminal_caps_test.cpp"
    "image_preview_test.cpp"
  )

  set(common_fixture_sources
    common_helper.cpp 
  )

  add_library(common_fixtures ${common_fixture_sources})
  target_link_libraries(common_fixtures common core core_fixtures)

  add_executable(common_tests ${common_test_sources})
  target_link_libraries(common_tests common_fixtures common GTest::gmock GTest::gtest)
  gtest_discover_tests(common_tests)

endif()
