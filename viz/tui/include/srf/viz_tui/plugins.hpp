#pragma once

// 코어 TUI 플러그인: topics(토픽 목록·주기·내용), teleop(키보드 주행), log(rosout).
#include <string>
#include <vector>

#include "srf/viz_tui/tui_plugin.hpp"

namespace srf::viz_tui {

void register_core_tui_plugins(TuiPluginRegistry& registry);

// to_json 한 줄 JSON을 들여쓴 줄들로. 숫자·문자열만 든 배열은 한 줄로 둔다.
std::vector<std::string> pretty_json(const std::string& json, std::size_t max_lines);

}  // namespace srf::viz_tui
