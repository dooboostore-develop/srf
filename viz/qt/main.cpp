#include <QApplication>

#include <cstdio>
#include <string>
#include <utility>

#include "srf/app.hpp"
#include "srf/viz/plugins/registry.hpp"
#include "srf/viz/viz.hpp"
#include "srf/viz/viz_cli.hpp"

int main(int argc, char** argv) {
  QApplication application(argc, argv);

  srf::viz::VizCliDefaults defaults;
  defaults.fixed_frame = "odom";
  defaults.tab = "3d";
  defaults.plugins = "slam,navigation,resources";

  srf::viz::VizOptions options;
  bool help = false;
  std::string error;
  if (!srf::viz::parse_viz_options(argc, argv, defaults, options, help, error)) {
    std::fprintf(stderr, "[viz] %s\n", error.c_str());
    return 1;
  }
  if (help) {
    return 0;
  }

  srf::viz::VizPluginRegistry registry;
  srf::viz::register_core_plugins(registry, options.plugins);

  // 원격 Viz도 별도 net::Client 대신 App + PeerNetwork를 쓴다.
  srf::App app(nullptr, srf::viz::peer_network_options(options));
  srf::viz::Viz viz(app.context(), std::move(options), std::move(registry));
  if (!viz.initialize(error)) {
    std::fprintf(stderr, "[viz] %s\n", error.c_str());
    return 1;
  }
  return viz.run();
}
