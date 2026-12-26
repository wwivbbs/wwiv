# CMake for WWIV

add_library(
  bbs_lib 
  acs.cpp
  application.cpp
  archivers.cpp
  attach.cpp
  automsg.cpp
  batch.cpp
  bbs.cpp
  bbs_event_handlers.cpp
  bbslist.cpp
  bbsovl1.cpp
  bbsovl2.cpp
  bbsovl3.cpp
  bbsutl.cpp
  bbsutl1.cpp
  bbsutl2.cpp
  chains.cpp
  chat.cpp
  chat_config.cpp
  chat_users.cpp
  chat_view.cpp
  chnedit.cpp
  conf.cpp
  confutil.cpp
  connect1.cpp
  crc.cpp
  defaults.cpp
  diredit.cpp
  dirlist.cpp
  dropfile.cpp
  dsz.cpp
  email.cpp
  execexternal.cpp
  external_edit.cpp
  external_edit_qbbs.cpp
  external_edit_wwiv.cpp
  extract.cpp
  finduser.cpp
  gfiles.cpp
  gfileedit.cpp
  hangup_signal.cpp
  hop.cpp
  inetmsg.cpp
  inmsg.cpp
  instmsg.cpp
  interpret.cpp
  lilo.cpp
  listplus.cpp
  lpfunc.cpp
  misccmd.cpp
  message_file.cpp
  message_find.cpp
  mmkey.cpp
  msgbase1.cpp
  msgscan.cpp
  multinst.cpp
  multmail.cpp
  netsup.cpp
  newuser.cpp
  normupld.cpp
  personal_info.cpp
  save_qscan.cpp
  readmail.cpp
  read_message.cpp
  received_files.cpp
  shortmsg.cpp
  showfiles.cpp
  sr.cpp
  srrcv.cpp
  srsend.cpp
  stuffin.cpp
  subacc.cpp
  subedit.cpp
  sublist.cpp
  subreq.cpp
  syschat.cpp
  sysopf.cpp
  sysoplog.cpp
  trashcan.cpp
  trytoul.cpp
  uedit.cpp
  utility.cpp
  valscan.cpp
  vote.cpp
  voteedit.cpp
  wqscn.cpp
  xfer.cpp
  xferovl.cpp
  xferovl1.cpp
  xfertmp.cpp
  xinit.cpp
  wfc.cpp
  wwivfoss_inband.cpp
  basic/basic.cpp
  menus/config_menus.cpp
  menus/mainmenu.cpp
  menus/menucommands.cpp
  menus/menuspec.cpp
  menus/menusupp.cpp
  menus/printcommands.cpp
  qwk/qwk.cpp
  qwk/qwk_email.cpp
  qwk/qwk_mail_packet.cpp
  qwk/qwk_reply.cpp
  qwk/qwk_text.cpp
  qwk/qwk_ui.cpp
  qwk/qwk_util.cpp
  prot/crctab.cpp
  prot/zmodem.cpp
  prot/zmodemcrc.cpp
  prot/zmodemr.cpp
  prot/zmodemt.cpp
  prot/zmutil.cpp
  prot/zmwwiv.cpp
)


if(UNIX) 
  message(STATUS "UNIX ROCKS")
  target_sources(bbs_lib PRIVATE
      exec_unix.cpp 
      "exec_socket.cpp"
      make_abs_cmd_unix.cpp 
  )  
  if(CMAKE_SYSTEM_NAME MATCHES "SunOS.*")
    list(APPEND CMAKE_EXE_LINKER_FLAGS "-lsocket -lnsl -lkstat -lssp")
  endif()

  find_package (Threads)
  target_link_libraries(bbs_lib z util ${CMAKE_DL_LIBS} ${CMAKE_THREAD_LIBS_INIT} nlohmann_json::nlohmann_json)

endif()

if(WIN32)
  target_sources(bbs_lib PRIVATE
		exec_win32.cpp 
		"exec_socket.cpp"
		make_abs_cmd_win32.cpp 
  )

  set_max_warnings(bbs_lib)
endif()

if(OS2)
  target_sources(bbs_lib PRIVATE
		exec_os2.cpp 
		make_abs_cmd_os2.cpp 
  )
endif()
find_package(nlohmann_json CONFIG REQUIRED)

target_link_libraries(
  bbs_lib 
  local_io 
  localui 
  common
  core 
  fsed
  sdk 
  nlohmann_json::nlohmann_json

)

 find_path(CPP_HTTPLIB_INCLUDE_DIRS "httplib.h")
target_include_directories(bbs_lib PRIVATE ${CPP_HTTPLIB_INCLUDE_DIRS})

# The script engine (wwivbasic) and its wwiv.* bindings. Without
# WWIV_WWIVBASIC the BBS can't run scripts.
if (WWIV_WWIVBASIC)
  target_sources(bbs_lib PRIVATE
    basic/next/bbs_console.cpp
    basic/next/bbs_file_base.cpp
    basic/next/bbs_message_base.cpp
    basic/next/bbs_user_base.cpp
    basic/next/debug_server.cpp
    basic/next/debug_session.cpp
    basic/next/next_engine.cpp
    basic/next/script_keys.cpp
    basic/next/wwiv.cpp
    basic/next/wwiv_data.cpp
    basic/next/wwiv_file.cpp
    basic/next/wwiv_files.cpp
    basic/next/wwiv_io.cpp
    basic/next/wwiv_msg.cpp
    basic/next/wwiv_screen.cpp
    basic/next/wwiv_user.cpp
    basic/next/wwiv_os.cpp
    basic/next/wwiv_time.cpp
  )
  target_link_libraries(bbs_lib wwivbasic_interpreter)
  target_compile_definitions(bbs_lib PUBLIC WWIV_WWIVBASIC)
endif()

if (WWIV_SSH STREQUAL "cryptlib")
  target_sources(bbs_lib PRIVATE ssh.cpp ssh_cryptlib.cpp)
  target_link_libraries(bbs_lib cryptlib)
  target_compile_definitions(bbs_lib PRIVATE WWIV_HAS_SSH)
elseif (WWIV_SSH STREQUAL "libssh")
  target_sources(bbs_lib PRIVATE ssh.cpp ssh_libssh.cpp)
  target_link_libraries(bbs_lib ssh)
  target_compile_definitions(bbs_lib PRIVATE WWIV_HAS_SSH)
elseif (WWIV_SSH STREQUAL "deucessh")
  target_sources(bbs_lib PRIVATE ssh.cpp ssh_deucessh.cpp)
  target_link_libraries(bbs_lib deucessh::static)
  target_compile_definitions(bbs_lib PRIVATE WWIV_HAS_SSH)
endif()


add_executable(bbs bbs_main.cpp)
target_link_libraries(bbs bbs_lib fmt::fmt-header-only)

# Developer tool: compares how the BBS's reader and sdk/msgapi read every post
# in a BBS's message areas (see msgcompare_main.cpp). Not installed.
add_executable(msgcompare msgcompare_main.cpp)
target_link_libraries(msgcompare bbs_lib fmt::fmt-header-only)
set_max_warnings(msgcompare)
if (WWIV_SSH STREQUAL "cryptlib")
  # Copies cl32.dll next to bbs.exe on Windows.
  wwiv_copy_runtime_dlls(bbs)
  # msgcompare and bbs_tests are built into the same directory. vcpkg's
  # post-link applocal step opens every DLL there, and bbs_tests copies
  # cl32.dll there too. Build them after bbs, so cl32.dll is written once
  # before anything reads it; later copies are no-ops (copy_if_different).
  # Otherwise a parallel build can fail with "open_for_read(cl32.dll):
  # permission denied".
  add_dependencies(msgcompare bbs)
endif()

## Tests
if (WWIV_BUILD_TESTS)

    set(test_sources
      bbs_test_main.cpp
      bbs_helper.cpp
      bbs_macro_context_test.cpp
      attach_test.cpp
      batch_test.cpp
      chat_fixture.cpp
      chat_test.cpp
      chat_view_test.cpp
      bbslist_test.cpp
      bputs_test.cpp
      bputch_test.cpp
      datetime_test.cpp
      dropfile_test.cpp
      dsz_test.cpp
      email_fixture.cpp
      email_test.cpp
      filelist_test.cpp
      lilo_test.cpp
      hangup_signal_test.cpp
      input_test.cpp
      instmsg_test.cpp
      make_abs_test.cpp
      message_file_test.cpp
      mouse_input_test.cpp
      msgapi_legacy_compare_test.cpp
      msgbase1_test.cpp
      msgscan_test.cpp
      multmail_test.cpp
      net_log_recent_test.cpp
      netsup_test.cpp
      subedit_test.cpp
      newuser_test.cpp
      nscan_daten_test.cpp
      pause_test.cpp
      personal_info_test.cpp
      printfile_test.cpp
      quote_test.cpp
      qwk_test.cpp
      readmail_test.cpp
      received_files_test.cpp
      reload_dirs_test.cpp
      reload_subs_test.cpp
      sr_test.cpp
      subreq_test.cpp
      stuffin_test.cpp
      trashcan_test.cpp
      utility_test.cpp
      vote_test.cpp
      wutil_test.cpp
      wwivfoss_inband_test.cpp
      xfer_test.cpp
      xferovl_test.cpp
      zmodem_receive_test.cpp
    )
    if (WWIV_WWIVBASIC)
      list(APPEND test_sources
        basic/basic_test.cpp
        basic/next/debug_session_test.cpp
        basic/next/next_engine_test.cpp
        basic/next/wwiv_bindings_test.cpp
        basic/next/wwiv_data_test.cpp
        basic/next/wwiv_file_os_test.cpp
        basic/next/wwiv_files_test.cpp
        basic/next/wwiv_msg_test.cpp
        basic/next/wwiv_user_test.cpp
        basic/next/wwiv_io_screen_test.cpp
        basic/next/wwiv_screen_test.cpp
        basic/next/shipped_scripts_test.cpp
        basic/next/type_ahead_test_util.cpp
      )
    endif()
    if (UNIX)
      # Forks a child to play the door.
      list(APPEND test_sources exec_socket_test.cpp execexternal_test.cpp)
    endif()
    add_executable(bbs_tests ${test_sources})
    if (WWIV_WWIVBASIC)
      # shipped_scripts_test.cpp runs the scripts WWIV ships (and
      # wwiv_msg_test.cpp runs msgview.bas). They are built into bbs_tests as byte arrays (oneliners.bas isn't UTF-8), so
      # the test doesn't need the source tree when it runs.
      set(_scripts_dir "${PROJECT_SOURCE_DIR}/install/scripts")
      set(_scripts_h "${CMAKE_CURRENT_BINARY_DIR}/generated/install_scripts.h")
      set(_content "// Generated by bbs/CMakeLists.txt from install/scripts.\n#pragma once\n")
      foreach(_name hello msgview oneliners)
        set(_src "${_scripts_dir}/${_name}.bas")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_src}")
        file(READ "${_src}" _hex HEX)
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
        string(APPEND _content "inline constexpr unsigned char k_${_name}_bas[] = {${_bytes}};\n")
      endforeach()
      # Only touch the header when a script changes.
      file(WRITE "${_scripts_h}.tmp" "${_content}")
      configure_file("${_scripts_h}.tmp" "${_scripts_h}" COPYONLY)
      target_include_directories(bbs_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
    endif()

    if (WWIV_SSH STREQUAL "libssh")
      # Uses libssh's client to call the BBS's SSH server.
      target_sources(bbs_tests PRIVATE ssh_libssh_test.cpp)
    elseif (WWIV_SSH STREQUAL "deucessh")
      # The same with DeuceSSH's client.
      target_sources(bbs_tests PRIVATE ssh_deucessh_test.cpp)
    endif()

    if (WWIV_SSH STREQUAL "cryptlib")
      # Copies cl32.dll next to bbs_tests.exe on Windows, so the tests
      # can be discovered and run without copying it by hand.
      wwiv_copy_runtime_dlls(bbs_tests)
      # See add_dependencies(msgcompare bbs) above.
      add_dependencies(bbs_tests bbs)
    endif()

    if(APPLE)
      target_link_libraries(program "-framework CoreFoundation" "-framework Security" " -framework Foundation")
    endif()

    if(UNIX) 
      if(CMAKE_SYSTEM_NAME MATCHES "SunOS.*")
        set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS}  -lnsl -lkstat -lssp")
        endif()
      find_package(ZLIB REQUIRED)
    endif()

  include(GoogleTest)

  target_link_libraries(bbs_tests core bbs_lib core_fixtures common_fixtures GTest::gtest)
  gtest_discover_tests(bbs_tests)

  # End-to-end SSH test: OpenSSH client -> bbs -XS (WWIV's SSH server).
  # Windows has no ssh in this setup.
  if (NOT WWIV_SSH STREQUAL "off" AND NOT WIN32)
    find_package(Python3 COMPONENTS Interpreter)
    if (Python3_Interpreter_FOUND)
      add_test(NAME ssh_logon_test
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/ssh_logon_test.py"
          --bbs "$<TARGET_FILE:bbs>"
          --wwivconfig "$<TARGET_FILE:wwivconfig>"
          --source "${PROJECT_SOURCE_DIR}")
      # The same logon, then 15 idle seconds with a client keepalive every 7.
      # A keepalive request has no data for the BBS, and bbs used to hang up
      # about 5 seconds after one. 7 is longer than cryptlib's 5 second wait
      # after it answers a request, so the first keepalive comes after the
      # logon prompt.
      add_test(NAME ssh_keepalive_test
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/ssh_logon_test.py"
          --bbs "$<TARGET_FILE:bbs>"
          --wwivconfig "$<TARGET_FILE:wwivconfig>"
          --source "${PROJECT_SOURCE_DIR}"
          --keepalive 7 --idle 15)
      # 77: no ssh client on this machine.
      set_tests_properties(ssh_logon_test ssh_keepalive_test PROPERTIES
        SKIP_RETURN_CODE 77 TIMEOUT 180 LABELS integration)
      if (NOT WWIV_SSH STREQUAL "cryptlib")
        # The same with each SSH client on this machine. One of them can't log
        # on to a cryptlib build (issue 1829), nor two to a DeuceSSH build (see
        # the script).
        if (WWIV_SSH STREQUAL "deucessh")
          set(_ssh_clients --only openssh,plink)
        endif()
        add_test(NAME ssh_clients_test
          COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/ssh_clients_test.py"
            --bbs "$<TARGET_FILE:bbs>"
            --wwivconfig "$<TARGET_FILE:wwivconfig>"
            --source "${PROJECT_SOURCE_DIR}"
            ${_ssh_clients})
        set_tests_properties(ssh_clients_test PROPERTIES
          SKIP_RETURN_CODE 77 TIMEOUT 300 LABELS integration)
      endif()
    endif()
  endif()

endif() # WWIV_BUILD_TESTS
