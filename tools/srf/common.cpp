#include "common.hpp"

#include <cctype>

namespace srf::cli {

std::atomic<bool> g_stop{false};

Args parse(int argc, char** argv, int from) {
  static const std::set<std::string> kFlags = {"-a", "--loop", "--compress", "-h", "--help"};
  Args args;
  for (int i = from; i < argc; ++i) {
    const std::string argument = argv[i];
    if (kFlags.count(argument) != 0) {
      args.flags.insert(argument);
    } else if (argument.rfind("-", 0) == 0 && i + 1 < argc) {
      args.options[argument] = argv[++i];
    } else {
      args.positional.push_back(argument);
    }
  }
  return args;
}

std::string robot_address(const Args& args) {
  const char* env = std::getenv("SRF_ROBOT");
  const std::string robot = args.get("--robot", env != nullptr && *env != '\0' ? env : "127.0.0.1:9000");
  if (robot != "auto") {
    return robot;
  }
  // --robot auto: 같은 네트워크에서 알림을 보내는 SRF 앱이 하나면 거기에 붙는다. 한 번만 찾는다.
  static std::string discovered;
  if (!discovered.empty()) {
    return discovered;
  }
  const auto found = srf::net::discover(2.0);
  if (found.size() == 1) {
    std::fprintf(stderr, "srf: 찾음 %s (%s:%u)\n", found[0].name.c_str(), found[0].host.c_str(),
                 static_cast<unsigned>(found[0].port));
    discovered = found[0].host + ":" + std::to_string(found[0].port);
    return discovered;
  }
  std::string message = found.empty() ? "알림을 보내는 SRF 앱을 찾지 못했다 (같은 네트워크인지, 로봇 앱이 --port로 대기 중인지 확인)"
                                      : "여러 대를 찾았다 — --robot HOST:PORT로 고르라:";
  for (const auto& peer : found) {
    message += "\n  " + peer.name + "  " + peer.host + ":" + std::to_string(peer.port);
  }
  throw std::runtime_error(message);
}

std::vector<std::string> split_commas(const std::string& text) {
  std::vector<std::string> items;
  std::stringstream stream(text);
  std::string item;
  while (std::getline(stream, item, ',')) {
    if (!item.empty()) {
      items.push_back(item);
    }
  }
  return items;
}

srf::Context::Options peer_options(const Args& args, const std::string& name) {
  srf::Context::Options options;
  options.name = name;
  options.network.name = name;
  options.network.servers = {robot_address(args)};
  const char* env = std::getenv("SRF_TOKEN");
  options.network.token = args.get("--token", env != nullptr ? env : "");
  return options;
}

bool wait_connected(srf::Context& context, const std::string& robot, double seconds) {
  const auto deadline = Clock::now() + std::chrono::duration<double>(seconds);
  while (Clock::now() < deadline && !g_stop.load()) {
    if (!context.peer_network()->peer_endpoints().empty()) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  std::fprintf(stderr, "srf: 로봇 %s에 연결하지 못했다 (로봇 앱이 --port로 대기 중인지 확인)\n", robot.c_str());
  return false;
}

std::map<std::string, std::string> remote_topics(srf::Context& context) {
  context.peer_network()->request_remote_topics();
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  return context.peer_network()->remote_topics();
}

const srf::net::TopicType* resolve(srf::Context& context, const std::string& topic) {
  for (int attempt = 0; attempt < 10 && !g_stop.load(); ++attempt) {
    const auto topics = remote_topics(context);
    if (const auto found = topics.find(topic); found != topics.end()) {
      const auto* codec = srf::net::find_topic_type(found->second);
      if (codec == nullptr) {
        std::fprintf(stderr, "srf: '%s'(%s)는 원격으로 받을 수 없는 타입이다\n", topic.c_str(), found->second.c_str());
      }
      return codec;
    }
  }
  std::fprintf(stderr, "srf: 로봇에 '%s' 토픽이 없다 (srf topic list로 확인)\n", topic.c_str());
  return nullptr;
}

std::string human_bytes(double bytes) {
  char text[32];
  if (bytes >= 1e9) {
    std::snprintf(text, sizeof(text), "%.1f GB", bytes / 1e9);
  } else if (bytes >= 1e6) {
    std::snprintf(text, sizeof(text), "%.1f MB", bytes / 1e6);
  } else if (bytes >= 1e3) {
    std::snprintf(text, sizeof(text), "%.1f KB", bytes / 1e3);
  } else {
    std::snprintf(text, sizeof(text), "%.0f B", bytes);
  }
  return text;
}

std::uint64_t parse_size(const std::string& text) {
  if (text.empty()) {
    return 0;
  }
  const char unit = static_cast<char>(std::toupper(static_cast<unsigned char>(text.back())));
  const double value = std::stod(text);
  const double scale = unit == 'K' ? 1e3 : unit == 'M' ? 1e6 : unit == 'G' ? 1e9 : 1.0;
  return static_cast<std::uint64_t>(value * scale);
}

double parse_duration(const std::string& text) {
  if (text.empty()) {
    return 0.0;
  }
  const char unit = text.back();
  const double value = std::stod(text);
  return unit == 'h' ? value * 3600.0 : unit == 'm' ? value * 60.0 : value;
}

}  // namespace srf::cli
