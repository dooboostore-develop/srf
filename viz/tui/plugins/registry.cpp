#include "srf/viz_tui/plugins.hpp"

namespace srf::viz_tui {

std::unique_ptr<ITuiPlugin> make_topics_plugin();
std::unique_ptr<ITuiPlugin> make_teleop_plugin();
std::unique_ptr<ITuiPlugin> make_log_plugin();
std::unique_ptr<ITuiPlugin> make_resources_plugin();

void register_core_tui_plugins(TuiPluginRegistry& registry) {
  registry.add("topics", make_topics_plugin);
  registry.add("teleop", make_teleop_plugin);
  registry.add("log", make_log_plugin);
  registry.add("resources", make_resources_plugin);
}

}  // namespace srf::viz_tui
