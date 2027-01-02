/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5                            */
/*             Copyright (C)1998-2022, WWIV Software Services             */
/*                                                                        */
/*    Licensed  under the  Apache License, Version  2.0 (the "License");  */
/*    you may not use this  file  except in compliance with the License.  */
/*    You may obtain a copy of the License at                             */
/*                                                                        */
/*                http://www.apache.org/licenses/LICENSE-2.0              */
/*                                                                        */
/*    Unless  required  by  applicable  law  or agreed to  in  writing,   */
/*    software  distributed  under  the  License  is  distributed on an   */
/*    "AS IS"  BASIS, WITHOUT  WARRANTIES  OR  CONDITIONS OF ANY  KIND,   */
/*    either  express  or implied.  See  the  License for  the specific   */
/*    language governing permissions and limitations under the License.   */
/*                                                                        */
/**************************************************************************/
#include "wwivd/wwivd.h"

#include "core/command_line.h"
#include "core/file.h"
#include "core/log.h"
#include "core/net.h"
#include "core/os.h"
#include "core/scope_exit.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/version.h"
#include "sdk/config.h"
#include "wwivd/connection_data.h"
#include "wwivd/irc_bridge.h"
#include "wwivd/nets.h"
#include "wwivd/node_manager.h"
#include "wwivd/sessions.h"
#include "wwivd/shutdown.h"
#include "wwivd/signals.h"
#include "wwivd/wwivd_http.h"
#include "wwivd/wwivd_non_http.h"
#include <atomic>
#include <csignal>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <WS2tcpip.h>
#else // _WIN32
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#endif // __linux__

#include "httplib.h"

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::stl;
using namespace wwiv::strings;
using namespace wwiv::os;

#ifdef DELETE
#undef DELETE
#endif // DELETE

namespace wwiv::wwivd {

/**
 *  This program is the manager of the nodes for the WWIV BBS software
 *  on UNIX platforms.
 */
int Main(CommandLine& cmdline) {
  const auto wwiv_dir = cmdline.bbsdir();
  VLOG(2) << "Using WWIV_DIR: " << wwiv_dir;

  const auto wwiv_user = cmdline.arg("wwiv_user").as_string();
  VLOG(2) << "Using WWIV_USER: " << wwiv_user;

  const Config config{wwiv_dir};
  if (!config.IsInitialized()) {
    LOG(ERROR) << "Unable to load CONFIG.DAT";
    return EXIT_FAILURE;
  }

  wwivd_config_t c{};
  c.Load(config);
  File::set_current_directory(config.root_directory());
  LOG(INFO) << "Loaded BBSES:\r\n" << to_string(c.bbses);
  BeforeStartServer();

  std::map<const std::string, std::shared_ptr<NodeManager>> nodes;

  for (const auto& b : c.bbses) {
    nodes[b.name] = std::make_shared<NodeManager>(config, b);
  }
  // Add node manager for binkp.
  nodes["BINKP"] = std::make_shared<NodeManager>(config, ConnectionType::BINKP);

  // Add node for each BBS.
  for (const auto& n : nodes) {
    CheckNodeSemaphores(config, *n.second);
  }

  const auto concurrent_connections =
      std::make_shared<ConcurrentConnections>(c.blocking.max_concurrent_sessions);

  ConnectionData data(&config, &c, &nodes, concurrent_connections);
  if (c.blocking.use_goodip_txt) {
    data.good_ips_ = std::make_shared<GoodIp>(FilePath(config.datadir(), "goodip.txt"));
  }
  // This needs to stay in scople for the lifetime of the AutoBlocker
  SystemClock clock;
  if (c.blocking.use_badip_txt) {
    data.bad_ips_ = std::make_shared<BadIp>(FilePath(config.datadir(), "badip.txt"), clock);
  }
  if (c.blocking.auto_blocklist) {
    if (!data.bad_ips_) {
      data.bad_ips_ = std::make_shared<BadIp>(FilePath(config.datadir(), "badip.txt"), clock);
    }
    data.auto_blocker_ = std::make_shared<AutoBlocker>(data.bad_ips_, c.blocking, config.datadir(), clock);
  }

  data.country_lookup_ = create_country_lookup(c.blocking, config.root_directory(), clock);

  // Every thread that uses the locals above runs on sessions. It's declared
  // after them, so even on an exception it is stopped (hanging up every
  // caller and waiting for every thread) before they go away.
  Sessions sessions;
  data.sessions = &sessions;

  auto telnet_or_ssh_fn = [&](accepted_socket_t r) {
    // The handler owns the socket from here, so it's closed if the thread
    // isn't started.
    sessions.start([h = std::make_unique<ConnectionHandler>(data, r)] { h->HandleConnection(); });
  };
  auto binkp_fn = [&](accepted_socket_t r) {
    sessions.start(
        [h = std::make_unique<ConnectionHandler>(data, r)] { h->HandleBinkPConnection(); });
  };

  // Short select timeout so a Ctrl-C (Windows asks to exit from the
  // console handler without interrupting select) exits within a second.
  SocketSet sockets(std::chrono::seconds(1));
  if (c.telnet_port > 0) {
    sockets.add(c.telnet_port, telnet_or_ssh_fn, "TELNET", c.ipv6);
  }
  if (c.ssh_port > 0) {
    sockets.add(c.ssh_port, telnet_or_ssh_fn, "SSH", c.ipv6);
  }
  if (c.binkp_port > 0) {
    sockets.add(c.binkp_port, binkp_fn, "BINKP", c.ipv6);
  }

  if (!SwitchToNonRootUser(wwiv_user)) {
    LOG(ERROR) << "Unable to stop running as root; exiting.";
    return EXIT_FAILURE;
  }

  // Do network callouts if enabled.
  auto& nodemgr = data.nodes->at("BINKP");
  do_wwivd_callouts(config, c, nodemgr, sessions);

  // Link a chat channel to IRC if chat.ini says to.
  start_irc_bridge(config, sessions);

  std::unique_ptr<httplib::Server> svr;
  std::thread srv_thread;
  if (c.http_port > 0) {
    svr = std::make_unique<httplib::Server>();
    // Register all status endpoints
    const auto status_fn = [&data](const httplib::Request& req, httplib::Response& res) {
      StatusHandler(data.nodes, data.config, req, res);
    };
    svr->Get("/status", status_fn);
    svr->Get("/instances", status_fn);
    // Register blocking endpoint
    svr->Get("/blocking", [&data](const httplib::Request& req, httplib::Response& res) {
      BlockingHandler(&data, req, res);
    });
    // Register sysop endpoint
    svr->Get("/sysop", [&data](const httplib::Request& req, httplib::Response& res) {
      SysopHandler(&data, req, res);
    });
    // Register laston endpoint
    svr->Get("/laston", [&data](const httplib::Request& req, httplib::Response& res) {
      LastOnHandler(&data, req, res);
    });
    svr->set_logger([](const httplib::Request& req, const httplib::Response& res) {
      // Not the body, which has callers' addresses and handles.
      VLOG(1) << "HTTP " << req.remote_addr << " " << req.method << " " << req.path << " "
              << res.status << " (" << res.body.size() << " bytes)";
    });
    // An empty address would mean every one, and the server has no login.
    const auto address = c.http_address.empty() ? std::string("127.0.0.1") : c.http_address;
    // Bind here, so stopping the server can't come before it has started.
    if (svr->bind_to_port(address, c.http_port)) {
      LOG(INFO) << "Listening to HTTP on " << address << " port: " << c.http_port;
      srv_thread = std::thread([&svr] {
        if (!svr->listen_after_bind()) {
          LOG(ERROR) << "The HTTP status server stopped unexpectedly.";
        }
      });
    } else {
      LOG(ERROR) << "Unable to listen to HTTP on " << address << " port: " << c.http_port
                 << "; the status server is not running.";
    }
  }

  int result = EXIT_SUCCESS;
  if (!sockets.Run(exit_flag())) {
    LOG(INFO) << "Error accepting client socket. " << errno;
    result = 2;
  }
  LOG(INFO) << "wwivd is shutting down.";
  // New callers are refused, rather than left waiting for an answer.
  sockets.close();
  WarnAndWait(config, c, nodes, sessions, exit_now_requested);

  if (srv_thread.joinable()) {
    svr->wait_until_ready();
    svr->stop();
    srv_thread.join();
  }
  sessions.stop();
  LOG(INFO) << "All sessions have ended.";

  return result;
}

} // namespace wwiv

int main(int argc, char* argv[]) {
  LoggerConfig config(LogDirFromConfig);
  Logger::Init(argc, argv, config);

  auto at_exit = finally(Logger::ExitLogger);
  CommandLine cmdline(argc, argv, "net");
  cmdline.AddStandardArgs();
  cmdline.add_argument({"wwiv_user", "WWIV User to use.", "wwiv", "WWIV_USER"});
  cmdline.add_argument(BooleanCommandLineArgument{"version", 'V', "Display version.", false});
  cmdline.set_no_args_allowed(true);

  if (!cmdline.Parse()) {
    std::cout << cmdline.GetHelp() << std::endl;
    return EXIT_FAILURE;
  }
  if (cmdline.help_requested()) {
    std::cout << cmdline.GetHelp() << std::endl;
    return EXIT_SUCCESS;
  }
  if (cmdline.barg("version")) {
    std::cout << full_version() << std::endl;
    return 0;
  }

  LOG(INFO) << "wwivd - WWIV Daemon.";

  try {
    return wwiv::wwivd::Main(cmdline);
  } catch (const std::exception& e) {
    LOG(ERROR) << "Caught top level exception: " << e.what();
    return EXIT_FAILURE;
  }
}
