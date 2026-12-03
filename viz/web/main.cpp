#include <cstdio>
#include <string>
#include <utility>

#include "srf/app.hpp"
#include "srf/viz_web/viz_web.hpp"
#include "srf/viz_web/viz_web_cli.hpp"
#include "srf/viz_web/viz_web_plugins.hpp"

int main(int argc, char** argv) {
  srf::viz_web::VizWebOptions options;
  bool help = false;
  std::string error;
  if (!srf::viz_web::parse_viz_web_options(argc, argv, options, help, error)) {
    std::fprintf(stderr, "[viz-web] %s\n", error.c_str());
    return 1;
  }
  if (help) {
    return 0;
  }

  // 코어 웹 Viz 플러그인. 프로젝트 전용 플러그인은 각 프로젝트 viz-web main이 추가한다.
  srf::viz_web::VizWebPluginRegistry registry;
  srf::viz_web::register_core_web_plugins(registry,
                                            {"slam", "navigation", "teleop", "diagnostics", "markers", "resources", "mapeditor"});

  srf::net::PeerNetworkOptions network;
  network.name = "srf_viz_web";
  if (!options.robot_host.empty()) {
    network.add_server(options.robot_host, options.robot_port);
  }
  network.token = options.token;
  srf::App app(nullptr, network);
  srf::viz_web::VizWeb web(std::move(options), std::move(registry), app.context());
  if (!web.initialize(error)) {
    std::fprintf(stderr, "[viz-web] %s\n", error.c_str());
    return 1;
  }
  return web.run();
}
