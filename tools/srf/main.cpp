// srf — SRF 명령줄 도구.
//
//   srf bag record [-a | TOPIC...] -o FILE [--robot HOST:PORT] [--duration SEC]
//   srf bag play FILE [--robot HOST:PORT] [--rate R] [--loop] [--topics a,b] [--start-offset SEC]
//   srf bag info FILE
//   srf topic list [--robot HOST:PORT]
//   srf topic hz TOPIC [--robot HOST:PORT]
//   srf topic echo TOPIC [--robot HOST:PORT]
//
// 로봇(SRF 앱)에 PeerNetwork 피어로 붙는다. 로봇 쪽 코드는 바꿀 필요가 없다.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "srf/app.hpp"
#include "srf/bag/mcap.hpp"
#include "srf/bag/player.hpp"
#include "srf/bag/recorder.hpp"
#include "srf/net/topic_codec.hpp"

namespace {

using Clock = std::chrono::steady_clock;
std::atomic<bool> g_stop{false};

const char* kUsage =
    "usage: srf <command> ...\n"
    "\n"
    "  bag record [-a | TOPIC...] -o FILE [--duration SEC]   로봇의 토픽을 MCAP 파일에 녹화\n"
    "  bag play FILE [--rate R] [--loop] [--topics a,b] [--start-offset SEC]\n"
    "                                                         파일을 원래 시각 간격·QoS로 로봇에 재생\n"
    "  bag info FILE                                          토픽·타입·개수·주기·크기·끊긴 구간\n"
    "  topic list                                             로봇의 토픽과 타입\n"
    "  topic hz TOPIC                                         수신 주기\n"
    "  topic echo TOPIC                                       메시지 출력 (rosout은 로그 형식)\n"
    "\n"
    "공통: --robot HOST:PORT  (기본: 환경 변수 SRF_ROBOT, 없으면 127.0.0.1:9000)\n";

struct Args {
  std::vector<std::string> positional;
  std::map<std::string, std::string> options;
  std::set<std::string> flags;

  [[nodiscard]] std::string get(const std::string& key, const std::string& fallback = {}) const {
    const auto found = options.find(key);
    return found == options.end() ? fallback : found->second;
  }
};

Args parse(int argc, char** argv, int from) {
  static const std::set<std::string> kFlags = {"-a", "--loop", "-h", "--help"};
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
  if (const char* env = std::getenv("SRF_ROBOT"); env != nullptr && *env != '\0') {
    return args.get("--robot", env);
  }
  return args.get("--robot", "127.0.0.1:9000");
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

srf::Context::Options peer_options(const std::string& robot, const std::string& name) {
  srf::Context::Options options;
  options.name = name;
  options.network.name = name;
  options.network.servers = {robot};
  return options;
}

bool wait_connected(srf::Context& context, const std::string& robot, double seconds = 5.0) {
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

// ---------------------------------------------------------------------------
// srf bag
// ---------------------------------------------------------------------------

int bag_record(const Args& args) {
  const std::string path = args.get("-o", args.get("--output"));
  const bool all = args.flags.count("-a") != 0;
  if (path.empty() || (!all && args.positional.empty())) {
    std::fprintf(stderr, "usage: srf bag record [-a | TOPIC...] -o FILE [--robot HOST:PORT] [--duration SEC]\n");
    return 2;
  }
  const std::string robot = robot_address(args);
  const double duration = std::stod(args.get("--duration", "0"));
  srf::bag::RecorderOptions recorder_options;
  recorder_options.path = path;
  recorder_options.topics = all ? std::vector<std::string>{} : args.positional;
  auto recorder = std::make_unique<srf::bag::Recorder>(recorder_options);
  auto* recorder_ptr = recorder.get();
  srf::App app(nullptr, peer_options(robot, "srf_bag_record"), srf::extensions(std::move(recorder)));
  if (!wait_connected(app.context(), robot)) {
    return 1;
  }
  // 로봇이 이 토픽들을 보내도록 구독한다 (콜백은 비어 있고, 녹화는 Recorder의 탭이 한다).
  const std::set<std::string> wanted(args.positional.begin(), args.positional.end());
  std::map<std::string, std::shared_ptr<srf::detail::SubscriptionBase>> subscriptions;
  const auto start = Clock::now();
  auto last_refresh = Clock::time_point{};
  while (!g_stop.load()) {
    if (Clock::now() - last_refresh > std::chrono::seconds(1)) {
      last_refresh = Clock::now();
      for (const auto& [topic, type] : remote_topics(app.context())) {
        if (subscriptions.count(topic) != 0 || (!all && wanted.count(topic) == 0)) {
          continue;
        }
        const auto* codec = srf::net::find_topic_type(type);
        if (codec == nullptr) {
          continue;  // 코덱이 없는 타입은 담을 수 없다 (info에 unsupported로 나온다)
        }
        subscriptions[topic] = codec->subscribe(app.context().topics(), topic, [](const void*) {}, srf::QOS_KEEP_ALL);
      }
    }
    const auto stats = recorder_ptr->stats();
    const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
    std::fprintf(stderr, "\r  %5.0fs  topics %zu  messages %llu  %s  dropped %llu   ", elapsed, subscriptions.size(),
                 static_cast<unsigned long long>(stats.recorded), human_bytes(static_cast<double>(stats.bytes)).c_str(),
                 static_cast<unsigned long long>(stats.dropped));
    if (duration > 0.0 && elapsed >= duration) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }
  std::fprintf(stderr, "\n");
  app.shutdown();
  return 0;
}

int bag_play(const Args& args) {
  if (args.positional.empty()) {
    std::fprintf(stderr, "usage: srf bag play FILE [--robot HOST:PORT] [--rate R] [--loop] [--topics a,b]\n");
    return 2;
  }
  const std::string robot = robot_address(args);
  srf::bag::PlayerOptions options;
  options.path = args.positional[0];
  options.rate = std::stod(args.get("--rate", "1"));
  options.loop = args.flags.count("--loop") != 0;
  options.start_offset = std::stod(args.get("--start-offset", "0"));
  options.topics = split_commas(args.get("--topics"));
  std::atomic<bool> connected{false};
  options.start_when = [&] { return connected.load(); };
  auto player = std::make_unique<srf::bag::Player>(options);
  auto* player_ptr = player.get();
  srf::App app(nullptr, peer_options(robot, "srf_bag_play"), srf::extensions(std::move(player)));
  if (!wait_connected(app.context(), robot)) {
    return 1;
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(300));  // 상대의 구독 목록을 받을 시간
  connected = true;
  std::fprintf(stderr, "playing %s → %s (rate %.2f%s)\n", options.path.c_str(), robot.c_str(), options.rate,
               options.loop ? ", loop" : "");
  while (!g_stop.load() && !player_ptr->wait_finished(0.2)) {
    std::fprintf(stderr, "\r  played %llu   ", static_cast<unsigned long long>(player_ptr->played()));
  }
  std::fprintf(stderr, "\n");
  std::this_thread::sleep_for(std::chrono::milliseconds(200));  // 마지막 프레임이 나가도록
  app.shutdown();
  return 0;
}

int bag_info(const Args& args) {
  if (args.positional.empty()) {
    std::fprintf(stderr, "usage: srf bag info FILE\n");
    return 2;
  }
  const std::string path = args.positional[0];
  struct Stat {
    std::uint64_t count = 0;
    std::uint64_t bytes = 0;
    std::uint64_t first = 0;
    std::uint64_t last = 0;
    std::uint64_t max_gap = 0;
    std::vector<std::uint64_t> gaps;
  };
  srf::bag::Reader reader(path);
  std::map<std::uint16_t, Stat> stats;
  std::uint64_t begin = UINT64_MAX;
  std::uint64_t end = 0;
  std::uint64_t total = 0;
  std::map<int, int> log_levels;
  srf::bag::Message message;
  while (reader.next(message)) {
    Stat& stat = stats[message.channel->id];
    if (stat.count > 0) {
      const std::uint64_t gap = message.log_time > stat.last ? message.log_time - stat.last : 0;
      stat.max_gap = std::max(stat.max_gap, gap);
      stat.gaps.push_back(gap);
    } else {
      stat.first = message.log_time;
    }
    stat.last = message.log_time;
    ++stat.count;
    stat.bytes += message.data.size();
    begin = std::min(begin, message.log_time);
    end = std::max(end, message.log_time);
    ++total;
    if (message.channel->type == "rcl_interfaces/Log") {
      if (const auto* codec = srf::net::find_topic_type("rcl_interfaces/Log")) {
        if (auto log = codec->decode(message.data.data(), message.data.size())) {
          ++log_levels[static_cast<const srf::msgs::Log*>(log.get())->level];
        }
      }
    }
  }
  const double seconds = total > 0 ? static_cast<double>(end - begin) * 1e-9 : 0.0;
  std::printf("file:      %s\n", path.c_str());
  std::printf("size:      %s\n", human_bytes(static_cast<double>(std::filesystem::file_size(path))).c_str());
  std::printf("duration:  %.2f s\n", seconds);
  std::printf("messages:  %llu\n\n", static_cast<unsigned long long>(total));
  std::printf("%-28s %-30s %9s %9s %10s  %s\n", "topic", "type", "count", "Hz", "size", "gaps (>3x median)");
  for (const auto& [id, stat] : stats) {
    const auto& channel = reader.channels().at(id);
    const double span = static_cast<double>(stat.last - stat.first) * 1e-9;
    const double hz = stat.count > 1 && span > 0.0 ? static_cast<double>(stat.count - 1) / span : 0.0;
    std::string gaps = "-";
    if (stat.gaps.size() >= 3) {
      auto sorted = stat.gaps;
      std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2), sorted.end());
      const std::uint64_t median = sorted[sorted.size() / 2];
      const auto long_gaps = std::count_if(stat.gaps.begin(), stat.gaps.end(), [&](std::uint64_t g) { return median > 0 && g > 3 * median; });
      char text[64];
      std::snprintf(text, sizeof(text), "%ld (max %.2fs)", static_cast<long>(long_gaps), static_cast<double>(stat.max_gap) * 1e-9);
      gaps = long_gaps > 0 ? text : "0";
    }
    char hz_text[16] = "-";
    if (hz > 0.0) {
      std::snprintf(hz_text, sizeof(hz_text), "%.1f", hz);
    }
    std::printf("%-28s %-30s %9llu %9s %10s  %s\n", channel.topic.c_str(), channel.type.c_str(),
                static_cast<unsigned long long>(stat.count), hz_text, human_bytes(static_cast<double>(stat.bytes)).c_str(),
                gaps.c_str());
  }
  if (!log_levels.empty()) {
    std::printf("\nlogs:     ");
    for (const auto& [level, count] : log_levels) {
      std::printf(" %s %d", std::string(srf::log_level_name(static_cast<srf::LogLevel>(level))).c_str(), count);
    }
    std::printf("\n");
  }
  if (reader.skipped_chunks()) {
    std::printf("\n(청크/압축 레코드를 건너뛰었다 — SRF가 쓴 파일이 아니다)\n");
  }
  return 0;
}

// ---------------------------------------------------------------------------
// srf topic
// ---------------------------------------------------------------------------

int topic_list(const Args& args) {
  const std::string robot = robot_address(args);
  srf::App app(nullptr, peer_options(robot, "srf_topic"));
  if (!wait_connected(app.context(), robot)) {
    return 1;
  }
  const auto topics = remote_topics(app.context());
  for (const auto& [topic, type] : topics) {
    std::printf("%-32s %s%s\n", topic.c_str(), type.c_str(), srf::net::find_topic_type(type) ? "" : "  (원격 전송 미지원)");
  }
  return 0;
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

int topic_hz(const Args& args) {
  if (args.positional.empty()) {
    std::fprintf(stderr, "usage: srf topic hz TOPIC [--robot HOST:PORT]\n");
    return 2;
  }
  const std::string robot = robot_address(args);
  const std::string topic = args.positional[0];
  srf::App app(nullptr, peer_options(robot, "srf_topic"));
  if (!wait_connected(app.context(), robot)) {
    return 1;
  }
  const auto* codec = resolve(app.context(), topic);
  if (codec == nullptr) {
    return 1;
  }
  std::mutex mutex;
  std::vector<Clock::time_point> arrivals;
  auto subscription = codec->subscribe(app.context().topics(), topic, [&](const void*) {
    std::lock_guard<std::mutex> lock(mutex);
    arrivals.push_back(Clock::now());
  }, srf::QOS_KEEP_ALL);
  while (!g_stop.load()) {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    std::vector<Clock::time_point> window;
    {
      std::lock_guard<std::mutex> lock(mutex);
      window.swap(arrivals);
    }
    if (window.size() < 2) {
      std::printf("%s: no messages\n", topic.c_str());
      continue;
    }
    double min_gap = 1e9;
    double max_gap = 0.0;
    for (std::size_t i = 1; i < window.size(); ++i) {
      const double gap = std::chrono::duration<double>(window[i] - window[i - 1]).count();
      min_gap = std::min(min_gap, gap);
      max_gap = std::max(max_gap, gap);
    }
    const double span = std::chrono::duration<double>(window.back() - window.front()).count();
    std::printf("%s: %.2f Hz  (min %.1f ms, max %.1f ms, n=%zu)\n", topic.c_str(),
                static_cast<double>(window.size() - 1) / span, min_gap * 1e3, max_gap * 1e3, window.size());
    std::fflush(stdout);
  }
  subscription->cancel();
  return 0;
}

int topic_echo(const Args& args) {
  if (args.positional.empty()) {
    std::fprintf(stderr, "usage: srf topic echo TOPIC [--robot HOST:PORT]\n");
    return 2;
  }
  const std::string robot = robot_address(args);
  const std::string topic = args.positional[0];
  srf::App app(nullptr, peer_options(robot, "srf_topic"));
  if (!wait_connected(app.context(), robot)) {
    return 1;
  }
  const auto* codec = resolve(app.context(), topic);
  if (codec == nullptr) {
    return 1;
  }
  std::atomic<std::uint64_t> count{0};
  auto subscription = codec->subscribe(app.context().topics(), topic, [&](const void* message) {
    const auto n = ++count;
    if (codec->name == "rcl_interfaces/Log") {
      const auto& log = *static_cast<const srf::msgs::Log*>(message);
      std::printf("[%.3f] [%s] [%s]: %s  (%s:%u)\n", log.stamp,
                  std::string(srf::log_level_name(static_cast<srf::LogLevel>(log.level))).c_str(), log.name.c_str(),
                  log.msg.c_str(), std::filesystem::path(log.file).filename().string().c_str(), log.line);
    } else if (codec->name == "std_msgs/String") {
      std::printf("%s\n", static_cast<const srf::msgs::String*>(message)->data.c_str());
    } else {
      srf::net::RpcWriter writer;
      codec->encode(writer, message);
      std::printf("#%llu %s (%zu bytes)\n", static_cast<unsigned long long>(n), std::string(codec->name).c_str(),
                  writer.data.size());
    }
    std::fflush(stdout);
  }, srf::QOS_KEEP_ALL);
  while (!g_stop.load()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  subscription->cancel();
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  std::signal(SIGINT, [](int) { g_stop = true; });
  std::signal(SIGTERM, [](int) { g_stop = true; });
  if (argc < 3) {
    std::fputs(kUsage, argc >= 2 && (std::string(argv[1]) == "-h" || std::string(argv[1]) == "--help") ? stdout : stderr);
    return argc >= 2 ? 0 : 2;
  }
  const std::string group = argv[1];
  const std::string command = argv[2];
  const Args args = parse(argc, argv, 3);
  try {
    if (group == "bag" && command == "record") {
      return bag_record(args);
    }
    if (group == "bag" && command == "play") {
      return bag_play(args);
    }
    if (group == "bag" && command == "info") {
      return bag_info(args);
    }
    if (group == "topic" && command == "list") {
      return topic_list(args);
    }
    if (group == "topic" && command == "hz") {
      return topic_hz(args);
    }
    if (group == "topic" && command == "echo") {
      return topic_echo(args);
    }
  } catch (const std::exception& error) {
    std::fprintf(stderr, "srf: %s\n", error.what());
    return 1;
  }
  std::fputs(kUsage, stderr);
  return 2;
}
