#pragma once

// 터미널 Viz: SSH로 로봇에 들어가서도 쓰는 가벼운 뷰어. 탭은 전부 플러그인이다.
#include <cstdint>
#include <string>
#include <vector>

#include "srf/viz_tui/tui_plugin.hpp"

namespace srf::viz_tui {

struct VizTuiOptions {
  std::string robot_host = "127.0.0.1";
  std::uint16_t robot_port = 9000;
  std::string token;                 // 로봇이 토큰 인증을 쓰면 같은 값
  std::vector<std::string> plugins;  // 비우면 등록된 전부 (등록 순서대로 탭)
};

// --robot HOST:PORT, --token TOKEN, --plugins a,b. --help면 help=true로 두고 true.
bool parse_viz_tui_options(int argc, char** argv, VizTuiOptions& options, bool& help, std::string& error);

class VizTui {
 public:
  VizTui(VizTuiOptions options, TuiPluginRegistry registry, Context& context);
  // 화면을 띄우고 q(또는 Ctrl+C)로 닫힐 때까지 돈다.
  int run();

 private:
  VizTuiOptions options_;
  TuiPluginRegistry registry_;
  Context& context_;
};

}  // namespace srf::viz_tui
