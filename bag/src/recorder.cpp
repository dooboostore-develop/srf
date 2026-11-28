#include "srf/bag/recorder.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <utility>

#include "srf/bag/mcap.hpp"
#include "srf/context.hpp"
#include "srf/net/topic_codec.hpp"

namespace srf::bag {

Recorder::Recorder(RecorderOptions options)
    : options_(std::move(options)), filter_(options_.topics.begin(), options_.topics.end()) {}

Recorder::~Recorder() { shutdown(); }

void Recorder::start(Context& context) {
  context_ = &context;
  writer_ = std::make_unique<Writer>(options_.path);
  thread_ = std::thread([this] { run(); });
  hook_id_ = context.topics().add_publish_hook(
      [this](const std::string& topic, std::type_index type, const std::shared_ptr<const void>& message, QoS qos) {
        on_publish(topic, type, message, qos);
      });
  if (!options_.quiet) {
    std::printf("[srf.bag] recording → %s (%s)\n", options_.path.c_str(),
                filter_.empty() ? "all topics" : (std::to_string(filter_.size()) + " topics").c_str());
    std::fflush(stdout);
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

void Recorder::run() {
  std::map<std::pair<std::string, const net::TopicType*>, std::uint16_t> channels;
  net::RpcWriter buffer;
  std::deque<Item> batch;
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
      }
      buffer.data.clear();
      item.codec->encode(buffer, item.message.get());
      writer_->write(channel->second, item.time_ns, item.time_ns, buffer.data.data(), buffer.data.size());
      recorded_.fetch_add(1, std::memory_order_relaxed);
    }
    bytes_.store(writer_->bytes(), std::memory_order_relaxed);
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
  writer_->close();
  bytes_.store(writer_->bytes(), std::memory_order_relaxed);
  if (!options_.quiet) {
    const Stats s = stats();
    std::printf("[srf.bag] closed %s: %llu messages, %.1f MB, dropped %llu, unsupported %llu\n", options_.path.c_str(),
                static_cast<unsigned long long>(s.recorded), static_cast<double>(s.bytes) / 1e6,
                static_cast<unsigned long long>(s.dropped), static_cast<unsigned long long>(s.unsupported));
    std::fflush(stdout);
  }
  context_ = nullptr;
}

Recorder::Stats Recorder::stats() const {
  return Stats{recorded_.load(), dropped_.load(), unsupported_.load(), bytes_.load()};
}

}  // namespace srf::bag
