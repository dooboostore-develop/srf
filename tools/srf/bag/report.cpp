// srf bag report — bag 파일(들)의 요약을 HTML 한 장으로 (외부 파일·스크립트 없음).
//   토픽 표(개수·Hz·크기·끊김) + 초당 메시지 수 그래프 · 경고/오류 로그 · odom 궤적
#include <fstream>
#include <sstream>

#include "../common.hpp"
#include "summary.hpp"

namespace srf::cli {

namespace {

std::string html(std::string_view text) {
  std::string out;
  for (const char c : text) {
    switch (c) {
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '&': out += "&amp;"; break;
      case '"': out += "&quot;"; break;
      default: out += c;
    }
  }
  return out;
}

// 초당 개수를 작은 막대 그래프로.
std::string sparkline(const std::vector<std::uint32_t>& counts) {
  if (counts.empty()) {
    return {};
  }
  const double width = 240.0;
  const double height = 28.0;
  const std::uint32_t peak = std::max<std::uint32_t>(1, *std::max_element(counts.begin(), counts.end()));
  const double bar = width / static_cast<double>(counts.size());
  std::ostringstream svg;
  svg << "<svg class=\"spark\" viewBox=\"0 0 " << width << " " << height << "\" preserveAspectRatio=\"none\">";
  for (std::size_t i = 0; i < counts.size(); ++i) {
    const double h = height * static_cast<double>(counts[i]) / static_cast<double>(peak);
    svg << "<rect x=\"" << static_cast<double>(i) * bar << "\" y=\"" << height - h << "\" width=\""
        << std::max(bar - 0.5, 0.5) << "\" height=\"" << h << "\"" << (counts[i] == 0 ? " class=\"zero\"" : "")
        << "/>";
  }
  svg << "</svg>";
  return svg.str();
}

std::string trajectory_svg(const std::vector<std::pair<double, double>>& points) {
  if (points.size() < 2) {
    return {};
  }
  double min_x = points[0].first, max_x = min_x, min_y = points[0].second, max_y = min_y;
  for (const auto& [x, y] : points) {
    min_x = std::min(min_x, x);
    max_x = std::max(max_x, x);
    min_y = std::min(min_y, y);
    max_y = std::max(max_y, y);
  }
  const double span = std::max({max_x - min_x, max_y - min_y, 0.1});
  const double size = 420.0;
  const double margin = 16.0;
  const auto map = [&](double x, double y) {
    const double scale = (size - 2 * margin) / span;
    return std::make_pair(margin + (x - min_x) * scale, size - margin - (y - min_y) * scale);  // y는 위로
  };
  std::ostringstream svg;
  svg << "<svg class=\"traj\" viewBox=\"0 0 " << size << " " << size << "\"><polyline points=\"";
  for (const auto& [x, y] : points) {
    const auto [px, py] = map(x, y);
    svg << px << "," << py << " ";
  }
  const auto [sx, sy] = map(points.front().first, points.front().second);
  const auto [ex, ey] = map(points.back().first, points.back().second);
  svg << "\"/><circle class=\"start\" cx=\"" << sx << "\" cy=\"" << sy << "\" r=\"5\"/>"
      << "<circle class=\"end\" cx=\"" << ex << "\" cy=\"" << ey << "\" r=\"5\"/></svg>";
  char extent[96];
  std::snprintf(extent, sizeof(extent), "<p class=\"muted\">범위 %.2f × %.2f m · 초록 = 시작, 빨강 = 끝</p>", max_x - min_x,
                max_y - min_y);
  return svg.str() + extent;
}

}  // namespace

int bag_report(const Args& args) {
  const std::string output = args.get("-o", args.get("--output", "report.html"));
  if (args.positional().empty()) {
    std::fprintf(stderr, "usage: srf bag report FILE... [-o report.html]\n");
    return 2;
  }
  const BagSummary s = summarize(args.positional());
  std::ostringstream body;
  body << "<header><h1>srf bag report</h1><p class=\"muted\">";
  for (const auto& file : s.files) {
    body << html(std::filesystem::path(file).filename().string()) << " ";
  }
  body << "</p></header>";

  int warnings = 0;
  int errors = 0;
  for (const auto& [level, count] : s.log_levels) {
    if (level >= 40) {
      errors += count;
    } else if (level >= 30) {
      warnings += count;
    }
  }
  long long gap_topics = 0;
  for (const auto& t : s.topics) {
    gap_topics += t.long_gaps > 0 ? 1 : 0;
  }
  char duration[32];
  std::snprintf(duration, sizeof(duration), "%.1f s", s.seconds());
  body << "<section class=\"cards\">"
       << "<div><b>" << duration << "</b><span>길이</span></div>"
       << "<div><b>" << s.total << "</b><span>메시지</span></div>"
       << "<div><b>" << s.topics.size() << "</b><span>토픽</span></div>"
       << "<div><b>" << html(human_bytes(static_cast<double>(s.file_bytes))) << "</b><span>크기</span></div>"
       << "<div class=\"" << (gap_topics > 0 ? "warn" : "") << "\"><b>" << gap_topics << "</b><span>끊긴 토픽</span></div>"
       << "<div class=\"" << (warnings > 0 ? "warn" : "") << "\"><b>" << warnings << "</b><span>WARN</span></div>"
       << "<div class=\"" << (errors > 0 ? "error" : "") << "\"><b>" << errors << "</b><span>ERROR 이상</span></div>"
       << "</section>";

  body << "<section><h2>토픽</h2><table><thead><tr><th>토픽</th><th>타입</th><th class=\"num\">개수</th>"
          "<th class=\"num\">Hz</th><th class=\"num\">크기</th><th>끊김 (중앙값의 3배 초과)</th><th>초당 메시지</th></tr></thead><tbody>";
  for (const auto& t : s.topics) {
    char hz[16] = "-";
    if (t.hz > 0.0) {
      std::snprintf(hz, sizeof(hz), "%.1f", t.hz);
    }
    char gaps[64] = "-";
    if (t.median_gap > 0) {
      std::snprintf(gaps, sizeof(gaps), t.long_gaps > 0 ? "%lld회 (최대 %.2fs)" : "없음", t.long_gaps,
                    static_cast<double>(t.max_gap) * 1e-9);
    }
    body << "<tr><td><code>" << html(t.topic) << "</code></td><td class=\"muted\">" << html(t.type)
         << "</td><td class=\"num\">" << t.count << "</td><td class=\"num\">" << hz << "</td><td class=\"num\">"
         << html(human_bytes(static_cast<double>(t.bytes))) << "</td><td" << (t.long_gaps > 0 ? " class=\"warn\"" : "")
         << ">" << gaps << "</td><td>" << sparkline(t.per_second) << "</td></tr>";
  }
  body << "</tbody></table></section>";

  if (!s.trajectory.empty()) {
    body << "<section><h2>궤적 <span class=\"muted\">(" << html(s.trajectory_topic) << ")</span></h2>"
         << trajectory_svg(s.trajectory) << "</section>";
  }

  body << "<section><h2>경고 · 오류 로그</h2>";
  if (s.warnings.empty()) {
    body << "<p class=\"muted\">없음</p>";
  } else {
    body << "<table><thead><tr><th class=\"num\">시각(s)</th><th>수준</th><th>노드</th><th>메시지</th><th>위치</th></tr></thead><tbody>";
    for (const auto& w : s.warnings) {
      char stamp[32];
      std::snprintf(stamp, sizeof(stamp), "%.3f", w.stamp);
      body << "<tr class=\"" << (w.level >= 40 ? "error" : "warn") << "\"><td class=\"num\">" << stamp << "</td><td>"
           << html(srf::log_level_name(static_cast<srf::LogLevel>(w.level))) << "</td><td>" << html(w.name)
           << "</td><td>" << html(w.message) << "</td><td class=\"muted\">"
           << html(std::filesystem::path(w.file).filename().string()) << ":" << w.line << "</td></tr>";
    }
    body << "</tbody></table>";
  }
  body << "</section>";

  std::ofstream out(output);
  out << R"(<!doctype html><html lang="ko"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1"><title>srf bag report</title><style>
:root{--bg:#fafaf9;--fg:#1c1917;--muted:#78716c;--line:#e7e5e4;--card:#fff;--accent:#2563eb;--warn:#b45309;--warn-bg:#fef3c7;--error:#b91c1c;--error-bg:#fee2e2}
@media (prefers-color-scheme:dark){:root{--bg:#0c0a09;--fg:#e7e5e4;--muted:#a8a29e;--line:#292524;--card:#1c1917;--accent:#60a5fa;--warn:#fbbf24;--warn-bg:#422006;--error:#f87171;--error-bg:#450a0a}}
body{margin:0;padding:24px 16px;background:var(--bg);color:var(--fg);font:14px/1.5 system-ui,-apple-system,sans-serif}
header,section{max-width:1100px;margin:0 auto 24px}h1{font-size:22px;margin:0}h2{font-size:16px;margin:0 0 8px}
.muted{color:var(--muted)}code{font:13px ui-monospace,monospace}
.cards{display:grid;grid-template-columns:repeat(auto-fit,minmax(120px,1fr));gap:8px}
.cards div{background:var(--card);border:1px solid var(--line);border-radius:8px;padding:10px 12px}
.cards b{display:block;font-size:20px}.cards span{color:var(--muted);font-size:12px}
.cards .warn{background:var(--warn-bg)}.cards .error{background:var(--error-bg)}
table{width:100%;border-collapse:collapse;background:var(--card);border:1px solid var(--line);border-radius:8px;overflow:hidden;display:block;overflow-x:auto}
th,td{padding:6px 10px;border-bottom:1px solid var(--line);text-align:left;white-space:nowrap}th{font-weight:600;font-size:12px;color:var(--muted)}
.num{text-align:right;font-variant-numeric:tabular-nums}td.warn,tr.warn td:nth-child(2){color:var(--warn)}tr.error td:nth-child(2){color:var(--error)}
.spark{width:240px;height:28px;display:block}.spark rect{fill:var(--accent)}.spark rect.zero{fill:var(--line)}
.traj{width:100%;max-width:420px;background:var(--card);border:1px solid var(--line);border-radius:8px}
.traj polyline{fill:none;stroke:var(--accent);stroke-width:2}.traj .start{fill:#16a34a}.traj .end{fill:#dc2626}
</style></head><body>)" << body.str() << "</body></html>\n";
  std::printf("report → %s (%zu topics, %llu messages)\n", output.c_str(), s.topics.size(),
              static_cast<unsigned long long>(s.total));
  return 0;
}

}  // namespace srf::cli
