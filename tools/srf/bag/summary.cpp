#include "summary.hpp"

#include <algorithm>
#include <filesystem>

#include "srf/bag/mcap.hpp"
#include "srf/msgs.hpp"
#include "srf/net/topic_codec.hpp"

namespace srf::cli {

BagSummary summarize(const std::vector<std::string>& paths) {
  BagSummary summary;
  summary.files = paths;
  std::map<std::pair<std::string, std::string>, std::size_t> index;  // (토픽, 타입) → topics의 자리
  std::vector<std::vector<std::uint64_t>> times;
  const auto* log_codec = srf::net::find_topic_type("rcl_interfaces/Log");
  const auto* odom_codec = srf::net::find_topic_type("nav_msgs/Odometry");
  std::vector<std::pair<double, double>> trajectory;
  for (const auto& path : paths) {
    summary.file_bytes += std::filesystem::file_size(path);
    srf::bag::Reader reader(path);
    srf::bag::Message message;
    while (reader.next(message)) {
      const auto& channel = *message.channel;
      const auto key = std::make_pair(channel.topic, channel.type);
      auto found = index.find(key);
      if (found == index.end()) {
        found = index.emplace(key, summary.topics.size()).first;
        TopicSummary created;
        created.topic = channel.topic;
        created.type = channel.type;
        summary.topics.push_back(std::move(created));
        times.emplace_back();
      }
      TopicSummary& topic = summary.topics[found->second];
      ++topic.count;
      topic.bytes += message.data.size();
      times[found->second].push_back(message.log_time);
      summary.begin = summary.total == 0 ? message.log_time : std::min(summary.begin, message.log_time);
      summary.end = std::max(summary.end, message.log_time);
      ++summary.total;
      if (log_codec != nullptr && channel.type == log_codec->name) {
        if (auto decoded = log_codec->decode(message.data.data(), message.data.size())) {
          const auto& log = *static_cast<const srf::msgs::Log*>(decoded.get());
          ++summary.log_levels[log.level];
          if (log.level >= 30 && summary.warnings.size() < 1000) {
            summary.warnings.push_back(LogEntry{log.stamp, log.level, log.name, log.msg, log.file, log.line});
          }
        }
      }
      if (odom_codec != nullptr && channel.type == odom_codec->name &&
          (summary.trajectory_topic.empty() || summary.trajectory_topic == channel.topic)) {
        if (auto decoded = odom_codec->decode(message.data.data(), message.data.size())) {
          summary.trajectory_topic = channel.topic;
          const auto& odom = *static_cast<const srf::msgs::Odometry*>(decoded.get());
          trajectory.emplace_back(odom.pose.pose.position.x, odom.pose.pose.position.y);
        }
      }
    }
    summary.skipped_chunks = summary.skipped_chunks || reader.skipped_chunks();
  }
  const std::size_t seconds = summary.total > 0 ? static_cast<std::size_t>((summary.end - summary.begin) / 1000000000ULL) + 1 : 0;
  for (std::size_t i = 0; i < summary.topics.size(); ++i) {
    auto& topic = summary.topics[i];
    auto& stamps = times[i];
    std::sort(stamps.begin(), stamps.end());
    topic.first = stamps.front();
    topic.last = stamps.back();
    topic.per_second.assign(seconds, 0);
    std::vector<std::uint64_t> gaps;
    for (std::size_t k = 0; k < stamps.size(); ++k) {
      ++topic.per_second[static_cast<std::size_t>((stamps[k] - summary.begin) / 1000000000ULL)];
      if (k > 0) {
        gaps.push_back(stamps[k] - stamps[k - 1]);
      }
    }
    const double span = static_cast<double>(topic.last - topic.first) * 1e-9;
    topic.hz = topic.count > 1 && span > 0.0 ? static_cast<double>(topic.count - 1) / span : 0.0;
    if (gaps.size() >= 3) {
      auto sorted = gaps;
      std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2), sorted.end());
      topic.median_gap = sorted[sorted.size() / 2];
      topic.max_gap = *std::max_element(gaps.begin(), gaps.end());
      topic.long_gaps = std::count_if(gaps.begin(), gaps.end(),
                                      [&](std::uint64_t g) { return topic.median_gap > 0 && g > 3 * topic.median_gap; });
    }
  }
  const std::size_t step = std::max<std::size_t>(1, trajectory.size() / 5000);
  for (std::size_t i = 0; i < trajectory.size(); i += step) {
    summary.trajectory.push_back(trajectory[i]);
  }
  return summary;
}

}  // namespace srf::cli
