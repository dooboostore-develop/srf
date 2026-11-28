#include "srf/viz/viz_cli.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

#include "srf/util/args.hpp"
#include "srf/util/strings.hpp"

namespace srf::viz {

namespace {

std::vector<std::string> split_list(const std::string& text) {
  std::vector<std::string> result;
  for (const auto& item : srf::strings::split(text, ',')) {
    if (const auto name = srf::strings::trim(item); !name.empty()) result.push_back(name);
  }
  return result;
}

void ensure_plugin(std::vector<std::string>& plugins, const std::string& id) {
  if (std::find(plugins.begin(), plugins.end(), id) == plugins.end()) {
    plugins.push_back(id);
  }
}

void remove_plugin(std::vector<std::string>& plugins, const std::string& id) {
  plugins.erase(std::remove(plugins.begin(), plugins.end(), id), plugins.end());
}

void print_usage(const std::string& program, const VizCliDefaults& defaults) {
  std::printf(
      "usage: %s [--server HOST[:PORT]] [--fixed-frame FRAME] [--tab 3d|map|moveit]\n"
      "       [--plugins a,b,...] [--manual|--teleop|--manipulator|--no-manual] [--no-plugins]\n"
      "       [--distance M] [--screenshot PATH] [--duration SEC]%s\n",
      program.c_str(),
      defaults.usage_extra.empty() ? "" : ("\n       " + defaults.usage_extra).c_str());
}

}  // namespace

bool parse_viz_options(int argc, char** argv, const VizCliDefaults& defaults, VizOptions& options,
                       bool& help, std::string& error) {
  options = VizOptions{};
  options.fixed_frame = defaults.fixed_frame;
  options.tab = defaults.tab;
  std::string plugins_text = defaults.plugins;
  bool teleop = false;
  bool manipulator = false;
  bool no_manual = false;
  help = false;
  error.clear();

  std::string program = argc > 0 && argv[0] != nullptr ? argv[0] : "viz";
  const std::size_t slash = program.find_last_of('/');
  if (slash != std::string::npos) {
    program = program.substr(slash + 1);
  }

  // 앱 전용 플래그는 각 앱이 따로 처리하므로 모르는 인자는 무시한다.
  try {
    const srf::Args args(argc, argv);
    if (args.flag("--help")) {
      print_usage(program, defaults);
      help = true;
      return true;
    }
    options.screenshot = args.get("--screenshot", options.screenshot);
    options.duration = args.get("--duration", options.duration);
    options.token = args.get("--token", options.token);
    options.server = args.get("--server", options.server);
    options.fixed_frame = args.get("--fixed-frame", options.fixed_frame);
    options.tab = args.get("--tab", options.tab);
    plugins_text = args.get("--plugins", plugins_text);
    options.distance = args.get("--distance", options.distance);
    if (args.flag("--manual")) teleop = manipulator = true;
    teleop = args.flag("--teleop") || teleop;
    manipulator = args.flag("--manipulator") || manipulator;
    no_manual = args.flag("--no-manual");
    if (args.flag("--no-plugins")) plugins_text.clear();
  } catch (const std::invalid_argument& exception) {
    error = exception.what();
    return false;
  }

  options.plugins = split_list(plugins_text);
  if (teleop) {
    ensure_plugin(options.plugins, "teleop");
  }
  if (manipulator) {
    ensure_plugin(options.plugins, "manipulator");
  }
  if (no_manual) {
    remove_plugin(options.plugins, "teleop");
    remove_plugin(options.plugins, "manipulator");
  }
  return true;
}

}  // namespace srf::viz
