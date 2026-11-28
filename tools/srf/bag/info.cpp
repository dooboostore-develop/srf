#include "../common.hpp"
#include "summary.hpp"

namespace srf::cli {

int bag_info(const Args& args) {
  if (args.positional().empty()) {
    std::fprintf(stderr, "usage: srf bag info FILE...\n");
    return 2;
  }
  const BagSummary s = summarize(args.positional());
  for (const auto& file : s.files) {
    std::printf("file:      %s\n", file.c_str());
  }
  std::printf("size:      %s\n", human_bytes(static_cast<double>(s.file_bytes)).c_str());
  std::printf("duration:  %.2f s\n", s.seconds());
  std::printf("messages:  %llu\n\n", static_cast<unsigned long long>(s.total));
  std::printf("%-28s %-32s %9s %9s %10s  %s\n", "topic", "type", "count", "Hz", "size", "gaps (>3x median)");
  for (const auto& t : s.topics) {
    char hz[16] = "-";
    if (t.hz > 0.0) {
      std::snprintf(hz, sizeof(hz), "%.1f", t.hz);
    }
    char gaps[64] = "-";
    if (t.median_gap > 0) {
      if (t.long_gaps > 0) {
        std::snprintf(gaps, sizeof(gaps), "%lld (max %.2fs)", t.long_gaps, static_cast<double>(t.max_gap) * 1e-9);
      } else {
        std::snprintf(gaps, sizeof(gaps), "0");
      }
    }
    std::printf("%-28s %-32s %9llu %9s %10s  %s\n", t.topic.c_str(), t.type.c_str(),
                static_cast<unsigned long long>(t.count), hz, human_bytes(static_cast<double>(t.bytes)).c_str(), gaps);
  }
  if (!s.log_levels.empty()) {
    std::printf("\nlogs:     ");
    for (const auto& [level, count] : s.log_levels) {
      std::printf(" %s %d", std::string(srf::log_level_name(static_cast<srf::LogLevel>(level))).c_str(), count);
    }
    std::printf("\n");
  }
  if (s.skipped_chunks) {
    std::printf("\n(풀 수 없는 압축 청크를 건너뛰었다 — 이 빌드에 zstd가 없다)\n");
  }
  return 0;
}

}  // namespace srf::cli
