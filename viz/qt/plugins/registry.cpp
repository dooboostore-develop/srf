#include "srf/viz/plugins/registry.hpp"

#include <memory>

#include "srf/viz/plugins/manipulator_plugin.hpp"
#include "srf/viz/plugins/navigation_plugin.hpp"
#include "srf/viz/plugins/resources_plugin.hpp"
#include "srf/viz/plugins/slam_plugin.hpp"
#include "srf/viz/plugins/teleop_plugin.hpp"

namespace srf::viz {

void register_core_plugins(VizPluginRegistry& registry, const std::vector<std::string>& ids) {
  for (const auto& id : ids) {
    if (id == "teleop") {
      registry.add(id, [] { return std::make_unique<TeleopPlugin>(); });
    } else if (id == "slam") {
      registry.add(id, [] { return std::make_unique<SlamPlugin>(); });
    } else if (id == "navigation") {
      registry.add(id, [] { return std::make_unique<NavigationPlugin>(); });
    } else if (id == "manipulator") {
      registry.add(id, [] { return std::make_unique<ManipulatorPlugin>(); });
    } else if (id == "resources") {
      registry.add(id, [] { return std::make_unique<ResourcesPlugin>(); });
    }
  }
}

}  // namespace srf::viz
