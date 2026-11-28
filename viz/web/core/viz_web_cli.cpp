#include "srf/viz_web/viz_web_cli.hpp"

#include <cstdio>
#include <stdexcept>
#include <string>

#include "srf/util/args.hpp"
#include "srf/util/strings.hpp"

namespace srf::viz_web {

namespace {

void print_usage(const std::string& program) {
  std::printf(
      "usage: %s [--robot HOST:PORT] [--token TOKEN] [--port PORT] [--bind ADDRESS] [--www DIR]\n",
      program.c_str());
}

void parse_robot(const std::string& text, VizWebOptions& options) {
  const std::size_t colon = text.rfind(':');
  if (colon == std::string::npos) {
    options.robot_host = text;
    return;
  }
  options.robot_host = text.substr(0, colon);
  const long long port = srf::strings::to_int(text.substr(colon + 1)).value_or(0);
  options.robot_port = port > 0 && port <= 65535 ? static_cast<std::uint16_t>(port) : 9000;
}

}  // namespace

bool parse_viz_web_options(int argc, char** argv, VizWebOptions& options, bool& help,
                           std::string& error) {
  help = false;
  error.clear();

  std::string program = argc > 0 && argv[0] != nullptr ? argv[0] : "srf_viz_web";
  const std::size_t slash = program.find_last_of('/');
  if (slash != std::string::npos) {
    program = program.substr(slash + 1);
  }

  try {
    const srf::Args args(argc, argv);
    if (args.help()) {
      print_usage(program);
      help = true;
      return true;
    }
    options.token = args.get("--token", options.token);
    if (const auto robot = args.value("--robot")) parse_robot(*robot, options);
    const int port = args.get("--port", static_cast<int>(options.port));
    if (port <= 0 || port > 65535) {
      error = "--port 값이 포트 범위(1..65535)가 아니다: " + std::to_string(port);
      return false;
    }
    options.port = static_cast<std::uint16_t>(port);
    options.bind_address = args.get("--bind", options.bind_address);
    options.www_root = args.get("--www", options.www_root);
    if (const auto unknown = args.unknown(); !unknown.empty()) {
      error = "알 수 없는 인자: " + unknown.front();
      return false;
    }
    if (const auto extra = args.positional(); !extra.empty()) {
      error = "알 수 없는 인자: " + extra.front();
      return false;
    }
  } catch (const std::invalid_argument& exception) {
    error = exception.what();
    return false;
  }
  return true;
}

}  // namespace srf::viz_web
