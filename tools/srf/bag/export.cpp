// srf bag export — 분석 도구로 넘기기.
//   --format jsonl     한 줄에 메시지 하나: {"time":초,"topic":..,"type":..,"data":{...}}
//   --format csv       토픽마다 CSV 하나 (중첩 필드는 a.b.c, 짧은 숫자 배열은 a[0], 긴 배열은 a.len)
//   --format foxglove  JSON 메시지로 된 MCAP (Foxglove 등에서 그래프로 본다)
#include <fstream>

#include "../common.hpp"
#include "srf/bag/mcap.hpp"

namespace srf::cli {

namespace {

// 우리가 만든 JSON(to_json)을 평평한 (열 이름, 값) 목록으로 푼다. 작은 파서로 충분하다.
class Flattener {
 public:
  explicit Flattener(const std::string& text) : text_(text) {}

  std::vector<std::pair<std::string, std::string>> run() {
    value("");
    return std::move(out_);
  }

 private:
  void skip() {
    while (at_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[at_]))) {
      ++at_;
    }
  }
  std::string string() {
    std::string result;
    ++at_;  // "
    while (at_ < text_.size() && text_[at_] != '"') {
      if (text_[at_] == '\\' && at_ + 1 < text_.size()) {
        ++at_;
        const char c = text_[at_];
        result += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
      } else {
        result += text_[at_];
      }
      ++at_;
    }
    ++at_;  // "
    return result;
  }
  std::string scalar() {
    const std::size_t start = at_;
    while (at_ < text_.size() && text_[at_] != ',' && text_[at_] != '}' && text_[at_] != ']') {
      ++at_;
    }
    return text_.substr(start, at_ - start);
  }
  // 배열을 펼칠지: 원소가 모두 스칼라이고 32개 이하면 a[0], a[1] ...
  void value(const std::string& name) {
    skip();
    if (at_ >= text_.size()) {
      return;
    }
    const char c = text_[at_];
    if (c == '{') {
      ++at_;
      skip();
      while (at_ < text_.size() && text_[at_] != '}') {
        skip();
        const std::string key = string();
        skip();
        ++at_;  // :
        value(name.empty() ? key : name + "." + key);
        skip();
        if (at_ < text_.size() && text_[at_] == ',') {
          ++at_;
        }
        skip();
      }
      ++at_;
    } else if (c == '[') {
      ++at_;
      std::vector<std::pair<std::string, std::string>> items;
      bool scalars = true;
      std::size_t count = 0;
      skip();
      while (at_ < text_.size() && text_[at_] != ']') {
        skip();
        if (text_[at_] == '{' || text_[at_] == '[') {
          scalars = false;
          Flattener nested(text_);
          nested.at_ = at_;
          nested.value("");
          at_ = nested.at_;
        } else {
          items.emplace_back(name + "[" + std::to_string(count) + "]", text_[at_] == '"' ? string() : scalar());
        }
        ++count;
        skip();
        if (at_ < text_.size() && text_[at_] == ',') {
          ++at_;
        }
        skip();
      }
      ++at_;
      if (scalars && count <= 32) {
        out_.insert(out_.end(), items.begin(), items.end());
      } else {
        out_.emplace_back(name + ".len", std::to_string(count));
      }
    } else if (c == '"') {
      out_.emplace_back(name, string());
    } else {
      out_.emplace_back(name, scalar());
    }
  }

  const std::string& text_;
  std::size_t at_ = 0;
  std::vector<std::pair<std::string, std::string>> out_;
};

std::string csv_cell(const std::string& value) {
  if (value.find_first_of(",\"\n") == std::string::npos) {
    return value;
  }
  std::string quoted = "\"";
  for (const char c : value) {
    quoted += c == '"' ? std::string("\"\"") : std::string(1, c);
  }
  return quoted + "\"";
}

std::string safe_name(std::string topic) {
  for (char& c : topic) {
    if (c == '/' || c == ' ') {
      c = '_';
    }
  }
  return topic.empty() ? std::string("topic") : topic;
}

struct CsvFile {
  std::ofstream out;
  std::vector<std::string> columns;
};

}  // namespace

int bag_export(const Args& args) {
  const std::string format = args.get("--format", "jsonl");
  const std::string output = args.get("-o", args.get("--output"));
  if (format == "ros2") {
    std::fprintf(stderr, "ROS 2 bag(ros2 bag play 용) 변환은 ROS 환경의 bridges/ros2 가 만드는 srf_bag_to_ros2 를 쓴다:\n"
                         "  srf_bag_to_ros2 FILE.mcap... -o OUT_BAG_DIR [--topics a,b]\n");
    return 2;
  }
  if (args.positional().empty() || output.empty() || (format != "jsonl" && format != "csv" && format != "foxglove")) {
    std::fprintf(stderr,
                 "usage: srf bag export FILE... --format jsonl|csv|foxglove -o OUT [--topics a,b]\n"
                 "  jsonl     OUT = 파일 (한 줄에 메시지 하나)\n"
                 "  csv       OUT = 폴더 (토픽마다 CSV)\n"
                 "  foxglove  OUT = MCAP 파일 (JSON 메시지, Foxglove에서 그래프)\n");
    return 2;
  }
  const auto topics = split_commas(args.get("--topics"));
  const std::set<std::string> filter(topics.begin(), topics.end());

  std::ofstream jsonl;
  std::map<std::string, CsvFile> csv;
  std::unique_ptr<srf::bag::Writer> foxglove;
  std::map<std::string, std::uint16_t> foxglove_channels;
  if (format == "jsonl") {
    jsonl.open(output);
  } else if (format == "csv") {
    std::filesystem::create_directories(output);
  } else {
    foxglove = std::make_unique<srf::bag::Writer>(output);
  }

  std::uint64_t written = 0;
  std::map<std::string, std::uint64_t> skipped;  // to_json이 없는 타입
  std::string json;
  for (const auto& path : args.positional()) {
    srf::bag::Reader reader(path);
    srf::bag::Message message;
    while (reader.next(message)) {
      const auto& channel = *message.channel;
      if (!filter.empty() && filter.count(channel.topic) == 0) {
        continue;
      }
      const auto* codec = srf::net::find_topic_type(channel.type);
      if (codec == nullptr || codec->to_json == nullptr || channel.message_encoding != "srf") {
        ++skipped[channel.type];
        continue;
      }
      const auto decoded = codec->decode(message.data.data(), message.data.size());
      if (!decoded) {
        ++skipped[channel.type];
        continue;
      }
      json.clear();
      codec->to_json(json, decoded.get());
      const double time = static_cast<double>(message.log_time) * 1e-9;
      if (format == "jsonl") {
        char stamp[32];
        std::snprintf(stamp, sizeof(stamp), "%.9f", time);
        jsonl << "{\"time\":" << stamp << ",\"topic\":\"" << channel.topic << "\",\"type\":\"" << channel.type
              << "\",\"data\":" << json << "}\n";
      } else if (format == "csv") {
        auto [file, created] = csv.try_emplace(channel.topic);
        const auto fields = Flattener(json).run();
        if (created) {
          file->second.out.open(std::filesystem::path(output) / (safe_name(channel.topic) + ".csv"));
          file->second.out << "time";
          for (const auto& [name, value] : fields) {
            (void)value;
            file->second.columns.push_back(name);
            file->second.out << "," << csv_cell(name);
          }
          file->second.out << "\n";
        }
        std::map<std::string, std::string> row(fields.begin(), fields.end());
        char stamp[32];
        std::snprintf(stamp, sizeof(stamp), "%.9f", time);
        file->second.out << stamp;
        for (const auto& column : file->second.columns) {
          const auto cell = row.find(column);
          file->second.out << "," << (cell == row.end() ? std::string{} : csv_cell(cell->second));
        }
        file->second.out << "\n";
      } else {
        auto channel_id = foxglove_channels.find(channel.topic);
        if (channel_id == foxglove_channels.end()) {
          const std::string schema = "{\"type\":\"object\",\"title\":\"" + channel.type + "\"}";
          channel_id = foxglove_channels
                           .emplace(channel.topic, foxglove->add_channel(channel.topic, channel.type, channel.metadata,
                                                                         "json", "jsonschema", schema))
                           .first;
        }
        foxglove->write(channel_id->second, message.log_time, message.publish_time,
                        reinterpret_cast<const std::uint8_t*>(json.data()), json.size());
      }
      ++written;
    }
  }
  if (foxglove) {
    foxglove->close();
  }
  std::printf("exported %llu messages → %s (%s)\n", static_cast<unsigned long long>(written), output.c_str(),
              format.c_str());
  for (const auto& [type, count] : skipped) {
    std::printf("  skipped %llu × %s (JSON 변환이 없는 타입)\n", static_cast<unsigned long long>(count), type.c_str());
  }
  return 0;
}

}  // namespace srf::cli
