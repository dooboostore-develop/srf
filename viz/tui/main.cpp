// 코어 터미널 Viz: 코어 플러그인만. 프로젝트 플러그인은 각 프로젝트 viz/tui main이 registry에 더한다.
#include <fcntl.h>
#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "srf/app.hpp"
#include "srf/viz_tui/plugins.hpp"
#include "srf/viz_tui/viz_tui.hpp"

int main(int argc, char** argv) {
  srf::viz_tui::VizTuiOptions options;
  bool help = false;
  std::string error;
  if (!srf::viz_tui::parse_viz_tui_options(argc, argv, options, help, error)) {
    std::fprintf(stderr, "[viz-tui] %s\n", error.c_str());
    return 1;
  }
  if (help) {
    return 0;
  }

  srf::viz_tui::TuiPluginRegistry registry;
  srf::viz_tui::register_core_tui_plugins(registry);

  srf::net::PeerNetworkOptions network;
  network.name = "srf_viz_tui";
  network.add_server(options.robot_host, options.robot_port);
  network.token = options.token;

  // 엔진 콘솔 로그(stderr)가 화면을 깨지 않게 도는 동안 파일로 돌린다. 로봇 로그는 log 탭(rosout)에서 본다.
  const std::string log_path = (std::filesystem::temp_directory_path() / "srf_viz_tui.log").string();
  const int saved_stderr = ::dup(STDERR_FILENO);
  const int log_fd = ::open(log_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (log_fd >= 0) {
    ::dup2(log_fd, STDERR_FILENO);
    ::close(log_fd);
  }
  int code = 0;
  {
    srf::App app(nullptr, network);
    code = srf::viz_tui::VizTui(std::move(options), std::move(registry), app.context()).run();
  }
  ::dup2(saved_stderr, STDERR_FILENO);
  if (code != 0) {  // 실패 이유(예: 없는 플러그인)는 파일에 갔으니 보여 준다
    std::cerr << std::ifstream(log_path).rdbuf();
  }
  std::fprintf(stderr, "[viz-tui] 엔진 로그: %s\n", log_path.c_str());
  return code;
}
