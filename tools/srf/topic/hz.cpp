#include "../common.hpp"

namespace srf::cli {

int topic_hz(const Args& args) {
  if (args.positional().empty()) {
    std::fprintf(stderr, "usage: srf topic hz TOPIC [--robot HOST:PORT]\n");
    return 2;
  }
  const std::string robot = robot_address(args);
  const std::string topic = args.positional()[0];
  srf::App app(nullptr, peer_options(args, "srf_topic"));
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

}  // namespace srf::cli
