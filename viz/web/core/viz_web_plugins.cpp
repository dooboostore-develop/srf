#include "srf/viz_web/viz_web_plugins.hpp"

#include "srf/util/json.hpp"

namespace srf::viz_web {


std::string VizWebPluginRegistry::manifest_json() const {
  Json list = Json::array();
  for (const auto& plugin : plugins_) {
    Json entry = Json::object();
    entry["name"] = plugin.name;
    entry["title"] = plugin.title;
    entry["module"] = plugin.module;
    list.push(std::move(entry));
  }
  return list.dump();
}

void register_core_web_plugins(VizWebPluginRegistry& registry,
                               const std::vector<std::string>& ids) {
  for (const auto& id : ids) {
    if (id == "slam") {
      registry.add(id, "SLAM / Map", "/plugins/slam.js");
    } else if (id == "navigation") {
      registry.add(id, "Navigation", "/plugins/navigation.js");
    } else if (id == "teleop") {
      registry.add(id, "Teleop", "/plugins/teleop.js");
    } else if (id == "diagnostics") {
      registry.add(id, "Diagnostics", "/plugins/diagnostics.js");
    } else if (id == "markers") {
      registry.add(id, "지도 마커 · 구역", "/plugins/markers.js");
    } else if (id == "scheduler") {
      registry.add(id, "스케줄", "/plugins/scheduler.js");
    } else if (id == "mapeditor") {
      registry.add(id, "Map Editor", "/plugins/mapeditor.js");
    } else if (id == "resources") {
      registry.add(id, "Resources", "/plugins/resources.js");
    }
  }
}

}  // namespace srf::viz_web
