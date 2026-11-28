#include "srf/bag/recorder.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <cstdio>
#include <map>
#include <set>
#include <utility>

#include "srf/bag/mcap.hpp"
#include "srf/context.hpp"
#include "srf/log/log.hpp"
#include "srf/net/topic_codec.hpp"

namespace srf::bag {

Recorder::Recorder(RecorderOptions options)
    : options_(std::move(options)), filter_(options_.topics.begin(), options_.topics.end()) {}

Recorder::~Recorder() { shutdown(); }

void Recorder::start(Context& context) {
  context_ = &context;
  files_.push_back(file_path(0));
  writer_ = std::make_unique<Writer>(files_.back(), options_.compress ? Compression::Zstd : Compression::None);
  thread_ = std::thread([this] { run(); });
  hook_id_ = context.topics().add_publish_hook(
      [this](const std::string& topic, std::type_index type, const std::shared_ptr<const void>& message, QoS qos) {
        on_publish(topic, type, message, qos);
      });
  if (!options_.quiet) {
    system_log(LogLevel::Info, "srf.bag", "recording → %s (%s%s%s)", files_.back().c_str(),
               filter_.empty() ? "all topics" : (std::to_string(filter_.size()) + " topics").c_str(),
               options_.compress ? ", zstd" : "",
               options_.max_bytes > 0 || options_.max_duration > 0.0 ? ", split" : "");
  }
}

// 발행한 스레드에서 동기로 불린다: 포인터만 큐에 넣고 바로 돌아간다.
void Recorder::on_publish(const std::string& topic, std::type_index type, const std::shared_ptr<const void>& message,
                          QoS qos) {
  if (!filter_.empty() && filter_.count(topic) == 0) {
    return;
  }
  const net::TopicType* codec = net::find_topic_type(type);
  if (codec == nullptr) {
    unsupported_.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  const double now = context_->now();
  const auto time_ns = static_cast<std::uint64_t>(std::llround(std::max(0.0, now) * 1e9));
  bool wake = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopping_) {
      return;
    }
    if (queue_.size() >= options_.max_queue) {
      dropped_.fetch_add(1, std::memory_order_relaxed);
      return;
    }
    wake = queue_.empty();  // 기록 스레드는 깨면 쌓인 것을 한 번에 가져간다: 비어 있을 때만 깨운다
    queue_.push_back(Item{topic, codec, message, qos, time_ns});
  }
  if (wake) {
    cv_.notify_one();
  }
}

std::string Recorder::file_path(std::size_t index) const {
  if (options_.max_bytes == 0 && options_.max_duration <= 0.0) {
    return options_.path;
  }
  // run1.mcap → run1_0.mcap, run1_1.mcap ... (rosbag2와 같은 규칙)
  const std::filesystem::path path(options_.path);
  const std::string extension = path.has_extension() ? path.extension().string() : std::string(".mcap");
  return (path.parent_path() / (path.stem().string() + "_" + std::to_string(index) + extension)).string();
}

void Recorder::run() {
  using Key = std::pair<std::string, const net::TopicType*>;
  struct Latched {
    std::size_t depth = 1;
    Metadata metadata;
    std::deque<std::pair<std::uint64_t, std::vector<std::uint8_t>>> messages;  // (시각, 바이트)
  };
  std::map<Key, std::uint16_t> channels;
  std::map<Key, Latched> latched;  // 파일을 나눌 때 새 파일 앞에 다시 쓴다
  std::uint64_t file_start = 0;
  bool file_has_message = false;
  std::uint64_t closed_bytes = 0;
  net::RpcWriter buffer;
  std::deque<Item> batch;
  const auto rotate = [&] {
    closed_bytes += writer_->bytes();
    writer_->close();
    std::string next;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      files_.push_back(file_path(files_.size()));
      next = files_.back();
    }
    writer_ = std::make_unique<Writer>(next, options_.compress ? Compression::Zstd : Compression::None);
    channels.clear();
    file_has_message = false;
    for (const auto& [key, cache] : latched) {
      const auto channel = writer_->add_channel(key.first, std::string(key.second->name), cache.metadata);
      channels.emplace(key, channel);
      for (const auto& [time, bytes] : cache.messages) {
        writer_->write(channel, time, time, bytes.data(), bytes.size());
      }
    }
    if (!options_.quiet) {
      system_log(LogLevel::Info, "srf.bag", "split → %s", next.c_str());
    }
  };
  for (;;) {
    {
      std::unique_lock<std::mutex> lock(mutex_);
      cv_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
      if (queue_.empty() && stopping_) {
        return;
      }
      batch.swap(queue_);
    }
    for (auto& item : batch) {
      const auto key = std::make_pair(item.topic, item.codec);
      auto channel = channels.find(key);
      if (channel == channels.end()) {
        Metadata metadata{
            {"srf.kind", std::to_string(static_cast<int>(item.codec->kind))},
            {"srf.qos.depth", item.qos.depth ? std::to_string(*item.qos.depth) : "keep_all"},
            {"srf.qos.durability", item.qos.latched() ? "transient_local" : "volatile"},
        };
        channel = channels.emplace(key, writer_->add_channel(item.topic, std::string(item.codec->name), metadata)).first;
        if (item.qos.latched()) {
          latched[key] = Latched{std::min<std::size_t>(item.qos.depth.value_or(1), 100), metadata, {}};
        }
      }
      buffer.data.clear();
      item.codec->encode(buffer, item.message.get());
      if (!file_has_message) {
        file_start = item.time_ns;
        file_has_message = true;
      }
      writer_->write(channel->second, item.time_ns, item.time_ns, buffer.data.data(), buffer.data.size());
      recorded_.fetch_add(1, std::memory_order_relaxed);
      if (const auto cache = latched.find(key); cache != latched.end()) {
        cache->second.messages.emplace_back(item.time_ns, buffer.data);
        while (cache->second.messages.size() > cache->second.depth) {
          cache->second.messages.pop_front();
        }
      }
      const bool too_big = options_.max_bytes > 0 && writer_->bytes() >= options_.max_bytes;
      const bool too_long = options_.max_duration > 0.0 &&
                            static_cast<double>(item.time_ns - file_start) * 1e-9 >= options_.max_duration;
      if (too_big || too_long) {
        rotate();
      }
    }
    bytes_.store(closed_bytes + writer_->bytes(), std::memory_order_relaxed);
    batch.clear();
  }
}

void Recorder::shutdown() {
  if (context_ == nullptr) {
    return;
  }
  context_->topics().remove_publish_hook(hook_id_);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stopping_ = true;
  }
  cv_.notify_one();
  if (thread_.joinable()) {
    thread_.join();  // 쌓인 것을 다 쓰고 끝난다
  }
  const std::uint64_t before = writer_->bytes();
  writer_->close();
  bytes_.store(bytes_.load() - std::min(bytes_.load(), before) + writer_->bytes(), std::memory_order_relaxed);
  if (!options_.quiet) {
    const Stats s = stats();
    system_log(LogLevel::Info, "srf.bag", "closed %s: %llu messages, %.1f MB, %zu file(s), dropped %llu, unsupported %llu",
               options_.path.c_str(), static_cast<unsigned long long>(s.recorded), static_cast<double>(s.bytes) / 1e6,
               s.files, static_cast<unsigned long long>(s.dropped), static_cast<unsigned long long>(s.unsupported));
  }
  context_ = nullptr;
}

Recorder::Stats Recorder::stats() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return Stats{recorded_.load(), dropped_.load(), unsupported_.load(), bytes_.load(), files_.size()};
}

std::vector<std::string> Recorder::files() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return files_;
}

}  // namespace srf::bag
