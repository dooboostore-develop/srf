#pragma once

// bag 파일(들)을 한 번 읽어 info·report가 같이 쓰는 요약을 만든다.
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace srf::cli {

struct TopicSummary {
  std::string topic;
  std::string type;
  std::uint64_t count = 0;
  std::uint64_t bytes = 0;
  std::uint64_t first = 0;  // ns
  std::uint64_t last = 0;
  std::uint64_t max_gap = 0;
  std::uint64_t median_gap = 0;
  long long long_gaps = 0;              // 중앙값의 3배를 넘는 간격 수
  double hz = 0.0;
  std::vector<std::uint32_t> per_second;  // 녹화 시작부터 1초 칸마다 개수
};

struct LogEntry {
  double stamp = 0.0;
  int level = 0;
  std::string name;
  std::string message;
  std::string file;
  std::uint32_t line = 0;
};

struct BagSummary {
  std::vector<std::string> files;
  std::uint64_t file_bytes = 0;
  std::uint64_t begin = 0;  // ns
  std::uint64_t end = 0;
  std::uint64_t total = 0;
  std::vector<TopicSummary> topics;     // 처음 나온 순서
  std::map<int, int> log_levels;        // 수준 → 개수
  std::vector<LogEntry> warnings;       // WARN 이상 (최대 1000개)
  std::string trajectory_topic;         // 첫 nav_msgs/Odometry 토픽
  std::vector<std::pair<double, double>> trajectory;  // (x, y), 최대 5000점
  bool skipped_chunks = false;

  [[nodiscard]] double seconds() const { return total > 0 ? static_cast<double>(end - begin) * 1e-9 : 0.0; }
};

BagSummary summarize(const std::vector<std::string>& paths);

}  // namespace srf::cli
