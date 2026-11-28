// topics: 로봇의 토픽 목록. 고른 토픽 하나만 구독해서 주기·크기·내용(JSON)을 보여 준다.
// (전부 구독하지 않는다 — 카메라·지도 같은 큰 토픽이 링크를 채우지 않게)
#include <ftxui/component/component.hpp>
#include <ftxui/dom/elements.hpp>

#include <chrono>
#include <deque>
#include <mutex>

#include "srf/context.hpp"
#include "srf/net/topic_codec.hpp"
#include "srf/viz_tui/plugins.hpp"

namespace srf::viz_tui {

namespace {

using Clock = std::chrono::steady_clock;

std::string human_bytes(std::size_t bytes) {
  char text[32];
  if (bytes >= 1'000'000) {
    std::snprintf(text, sizeof(text), "%.1f MB", static_cast<double>(bytes) / 1e6);
  } else if (bytes >= 1'000) {
    std::snprintf(text, sizeof(text), "%.1f KB", static_cast<double>(bytes) / 1e3);
  } else {
    std::snprintf(text, sizeof(text), "%zu B", bytes);
  }
  return text;
}

// 구독 콜백(다른 스레드)과 화면이 같이 본다. 토픽을 바꾸면 새로 만든다 (이전 콜백이 섞이지 않게).
struct Watch {
  std::mutex mutex;
  std::deque<Clock::time_point> arrivals;  // 최근 2초
  std::uint64_t count = 0;
  std::size_t bytes = 0;
  std::string json;
  Clock::time_point sampled{};
};

class TopicsTab final : public ftxui::ComponentBase {
 public:
  explicit TopicsTab(TuiHost& host) : host_(host) {
    menu_ = ftxui::Menu(&names_, &selected_);
    Add(menu_);
  }

  void stop() {
    if (subscription_) {
      subscription_->cancel();
      subscription_.reset();
    }
  }

  ftxui::Element OnRender() override {
    using namespace ftxui;
    refresh_topics();
    follow_selection();
    auto list = vbox({text(" 토픽 (" + std::to_string(names_.size()) + ")") | bold, separator(),
                      menu_->Render() | vscroll_indicator | frame | flex}) |
                size(WIDTH, EQUAL, 36);
    return hbox({list, separator(), detail() | flex});
  }

 private:
  // 목록이 비면 Menu가 selected_를 -1로 둔다.
  std::string selected_name() const {
    return selected_ >= 0 && selected_ < static_cast<int>(names_.size()) ? names_[selected_] : std::string{};
  }

  void refresh_topics() {
    auto* network = host_.context().peer_network();
    if (network == nullptr) {
      return;
    }
    const auto now = Clock::now();
    if (now - requested_ > std::chrono::seconds(2)) {
      network->request_remote_topics();
      requested_ = now;
    }
    types_ = network->remote_topics();
    std::vector<std::string> names;
    for (const auto& [topic, type] : types_) {
      names.push_back(topic);
    }
    if (names != names_) {
      const std::string current = selected_name();
      names_ = std::move(names);
      selected_ = 0;
      for (std::size_t i = 0; i < names_.size(); ++i) {
        if (names_[i] == current) {
          selected_ = static_cast<int>(i);
        }
      }
    }
  }

  void follow_selection() {
    const std::string topic = selected_name();
    if (topic == watching_) {
      return;
    }
    stop();
    watching_ = topic;
    watch_ = std::make_shared<Watch>();
    codec_ = topic.empty() ? nullptr : srf::net::find_topic_type(types_[topic]);
    if (codec_ == nullptr) {
      return;
    }
    subscription_ = codec_->subscribe(
        host_.context().topics(), topic,
        [watch = watch_, codec = codec_](const void* message) {
          const auto now = Clock::now();
          std::lock_guard<std::mutex> lock(watch->mutex);
          watch->arrivals.push_back(now);
          while (now - watch->arrivals.front() > std::chrono::seconds(2)) {
            watch->arrivals.pop_front();
          }
          ++watch->count;
          // 크기·내용은 초당 10번까지만 만든다 (빠르고 큰 토픽에서도 가볍게).
          if (now - watch->sampled < std::chrono::milliseconds(100)) {
            return;
          }
          watch->sampled = now;
          srf::net::RpcWriter writer;
          codec->encode(writer, message);
          watch->bytes = writer.data.size();
          watch->json.clear();
          if (codec->to_json != nullptr) {
            codec->to_json(watch->json, message);
          }
        },
        QOS_DEFAULT);
  }

  ftxui::Element detail() {
    using namespace ftxui;
    if (watching_.empty()) {
      return text(" 토픽이 없다 — 로봇에 연결됐는지 확인") | dim;
    }
    const std::string type = types_[watching_];
    if (codec_ == nullptr) {
      return vbox({text(" " + watching_) | bold, text(" " + type) | dim,
                   text(" 이 타입은 원격으로 받을 수 없다 (register_topic_type으로 등록)") | color(Color::Yellow)});
    }
    std::lock_guard<std::mutex> lock(watch_->mutex);
    const auto now = Clock::now();
    double hz = 0.0;
    if (watch_->arrivals.size() >= 2 && now - watch_->arrivals.back() < std::chrono::seconds(2)) {
      const double span = std::chrono::duration<double>(watch_->arrivals.back() - watch_->arrivals.front()).count();
      hz = span > 0.0 ? static_cast<double>(watch_->arrivals.size() - 1) / span : 0.0;
    }
    char stats[96];
    std::snprintf(stats, sizeof(stats), " %.1f Hz · %s · %llu개", hz, human_bytes(watch_->bytes).c_str(),
                  static_cast<unsigned long long>(watch_->count));
    Elements body;
    if (watch_->count == 0) {
      body.push_back(text(" 메시지를 기다리는 중...") | dim);
    } else if (codec_->to_json == nullptr) {
      body.push_back(text(" (이 타입은 JSON 변환이 없다 — 주기·크기만)") | dim);
    } else {
      for (auto& line : pretty_json(watch_->json, 400)) {
        body.push_back(text(" " + line));
      }
    }
    return vbox({hbox({text(" " + watching_) | bold, text("  " + type) | dim}), text(stats) | color(Color::Cyan),
                 separator(), vbox(std::move(body)) | yframe | flex});
  }

  TuiHost& host_;
  ftxui::Component menu_;
  std::vector<std::string> names_;
  int selected_ = 0;
  std::map<std::string, std::string> types_;
  Clock::time_point requested_{};
  std::string watching_;
  const srf::net::TopicType* codec_ = nullptr;
  std::shared_ptr<Watch> watch_ = std::make_shared<Watch>();
  std::shared_ptr<srf::detail::SubscriptionBase> subscription_;
};

class TopicsPlugin final : public TuiPlugin {
 public:
  TopicsPlugin() : TuiPlugin({"topics", "토픽"}) {}
  void initialize(TuiHost& host) override {
    tab_ = std::make_shared<TopicsTab>(host);
    host.add_tab("토픽", tab_);
  }
  void shutdown() override { tab_->stop(); }

 private:
  std::shared_ptr<TopicsTab> tab_;
};

}  // namespace

std::vector<std::string> pretty_json(const std::string& json, std::size_t max_lines) {
  std::vector<std::string> lines;
  std::string line;
  int depth = 0;
  const auto newline = [&] {
    if (line.find_first_not_of(' ') != std::string::npos) {
      lines.push_back(line);
    }
    line.assign(static_cast<std::size_t>(std::max(depth, 0)) * 2, ' ');
  };
  for (std::size_t i = 0; i < json.size() && lines.size() < max_lines; ++i) {
    const char c = json[i];
    switch (c) {
      case '"': {  // 문자열은 그대로 (이스케이프 포함)
        const std::size_t start = i++;
        while (i < json.size() && json[i] != '"') {
          i += json[i] == '\\' ? 2 : 1;
        }
        line += json.substr(start, i - start + 1);
        break;
      }
      case '[': {
        // ponytail: 문자열 안의 ']'는 보지 않는다. 우리 to_json의 배열 원소(숫자·이름)에는 없다.
        const std::size_t end = json.find(']', i);
        const std::size_t nested = json.find_first_of("{[", i + 1);
        if (end != std::string::npos && (nested == std::string::npos || nested > end)) {
          std::string items;
          for (std::size_t k = i; k <= end; ++k) {
            items += json[k];
            if (json[k] == ',') {
              items += ' ';
            }
          }
          if (items.size() > 240) {
            items = items.substr(0, 240) + "...]";
          }
          line += items;
          i = end;
        } else {
          line += c;
          ++depth;
          newline();
        }
        break;
      }
      case '{':
        line += c;
        ++depth;
        newline();
        break;
      case '}':
      case ']':
        --depth;
        newline();
        line += c;
        break;
      case ',':
        line += c;
        newline();
        break;
      case ':':
        line += ": ";
        break;
      default:
        line += c;
    }
  }
  if (line.find_first_not_of(' ') != std::string::npos && lines.size() < max_lines) {
    lines.push_back(line);
  }
  return lines;
}

std::unique_ptr<ITuiPlugin> make_topics_plugin() { return std::make_unique<TopicsPlugin>(); }

}  // namespace srf::viz_tui
