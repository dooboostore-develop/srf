// TUI 코어 검사: JSON 들여쓰기, 플러그인 등록 순서, 인자 해석.
#include <cassert>
#include <cstdio>

#include "srf/viz_tui/plugins.hpp"
#include "srf/viz_tui/viz_tui.hpp"

using namespace srf::viz_tui;

int main() {
  const auto lines = pretty_json(R"({"a":1,"b":{"c":[1,2,3],"d":"x,]{"},"e":[{"f":2}],"g":{}})", 100);
  const std::vector<std::string> expected = {
      "{", "  \"a\": 1,", "  \"b\": {", "    \"c\": [1, 2, 3],", "    \"d\": \"x,]{\"", "  },",
      "  \"e\": [", "    {", "      \"f\": 2", "    }", "  ],", "  \"g\": {", "  }", "}"};
  if (lines != expected) {
    for (const auto& line : lines) std::printf("|%s|\n", line.c_str());
  }
  assert(lines == expected);
  assert(pretty_json(R"({"a":1,"b":2,"c":3})", 2).size() == 2);  // 줄 수 제한

  TuiPluginRegistry registry;
  register_core_tui_plugins(registry);
  assert((registry.ids() == std::vector<std::string>{"topics", "teleop", "log", "resources"}));
  assert(registry.create("teleop")->info().id == "teleop");
  assert(registry.create("resources")->info().id == "resources");
  assert(registry.create("nope") == nullptr);

  VizTuiOptions options;
  bool help = false;
  std::string error;
  const char* argv[] = {"srf_viz_tui", "--robot", "10.0.0.5:9100", "--plugins", "log,topics", "--token", "t"};
  assert(parse_viz_tui_options(7, const_cast<char**>(argv), options, help, error));
  assert(options.robot_host == "10.0.0.5" && options.robot_port == 9100 && options.token == "t");
  assert((options.plugins == std::vector<std::string>{"log", "topics"}));
  const char* bad[] = {"srf_viz_tui", "--robot", "h:99999"};
  assert(!parse_viz_tui_options(3, const_cast<char**>(bad), options, help, error));

  std::printf("all tests passed (viz_tui)\n");
  return 0;
}
