#include "../common.hpp"
#include "srf/bag/recorder.hpp"

namespace srf::cli {

int bag_record(const Args& args) {
  const std::string path = args.get("-o", args.get("--output"));
  const bool all = args.flag("-a");
  if (path.empty() || (!all && args.positional().empty())) {
    std::fprintf(stderr, "usage: srf bag record [-a | TOPIC...] -o FILE [--robot HOST:PORT] [--duration SEC] [--compress]\n"
                         "                      [--max-size 500M] [--max-duration 10m]\n");
    return 2;
  }
  const std::string robot = robot_address(args);
  const double duration = parse_duration(args.get("--duration", "0"));
  srf::bag::RecorderOptions recorder_options;
  recorder_options.path = path;
  recorder_options.compress = args.flag("--compress");
  recorder_options.max_bytes = parse_size(args.get("--max-size"));
  recorder_options.max_duration = parse_duration(args.get("--max-duration"));
  recorder_options.topics = all ? std::vector<std::string>{} : args.positional();
  auto recorder = std::make_unique<srf::bag::Recorder>(recorder_options);
  auto* recorder_ptr = recorder.get();
  srf::App app(nullptr, peer_options(args, "srf_bag_record"), srf::extensions(std::move(recorder)));
  if (!wait_connected(app.context(), robot)) {
    return 1;
  }
  // 로봇이 이 토픽들을 보내도록 구독한다 (콜백은 비어 있고, 녹화는 Recorder의 탭이 한다).
  const auto topics = args.positional();
  const std::set<std::string> wanted(topics.begin(), topics.end());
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

}  // namespace srf::cli
