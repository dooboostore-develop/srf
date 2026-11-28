#include "srf/bag/player.hpp"

#include <chrono>
#include <cstdio>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>

#include "srf/bag/mcap.hpp"
#include "srf/context.hpp"
#include "srf/log/log.hpp"
#include "srf/net/topic_codec.hpp"
#include "srf/time/time.hpp"

namespace srf::bag {

namespace {

QoS qos_from(const Metadata& metadata) {
  QoS qos = QOS_DEFAULT;
  if (const auto depth = metadata.find("srf.qos.depth"); depth != metadata.end()) {
    qos.depth = depth->second == "keep_all" ? std::nullopt : std::optional<std::size_t>(std::stoul(depth->second));
  }
  if (const auto durability = metadata.find("srf.qos.durability"); durability != metadata.end()) {
    qos.durability = durability->second == "transient_local" ? Durability::TransientLocal : Durability::Volatile;
  }
  return qos;
}

}  // namespace

Player::Player(PlayerOptions options) : options_(std::move(options)) {}

Player::~Player() { shutdown(); }

void Player::start(Context& context) {
  context_ = &context;
  if (options_.paths.empty()) {
    options_.paths.push_back(options_.path);
  }
  for (const auto& path : options_.paths) {
    Reader probe(path);  // 파일이 없거나 MCAP이 아니면 여기서 바로 실패한다
    (void)probe;
  }
}

void Player::ready() {
  thread_ = std::thread([this] { run(); });
}

void Player::run() {
  using Clock = std::chrono::steady_clock;
  const std::set<std::string> filter(options_.topics.begin(), options_.topics.end());
  auto* clock = options_.drive_clock ? dynamic_cast<SimulatedTimeSource*>(&context_->time_source()) : nullptr;
  if (options_.drive_clock && clock == nullptr) {
    system_log(LogLevel::Warn, "srf.bag", "drive_clock: Context가 SimulatedTimeSource가 아니라 시계를 맞추지 않는다");
  }
  while (options_.start_when && !options_.start_when() && !stopping_.load()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  try {
    do {
      std::optional<std::uint64_t> first;  // 파일을 넘어가도 시간축은 하나다
      const auto wall_start = Clock::now();
      for (const auto& path : options_.paths) {
      if (stopping_.load()) {
        break;
      }
      Reader reader(path);
      Message message;
      while (!stopping_.load() && reader.next(message)) {
        const Channel& channel = *message.channel;
        if (!filter.empty() && filter.count(channel.topic) == 0) {
          continue;
        }
        if (!first) {
          first = message.log_time;
        }
        const double offset = static_cast<double>(message.log_time - *first) * 1e-9;
        if (offset < options_.start_offset) {
          continue;
        }
        const net::TopicType* codec = net::find_topic_type(channel.type);
        if (codec == nullptr || channel.message_encoding != "srf") {
          continue;
        }
        if (!options_.as_fast_as_possible) {
          const double wait = (offset - options_.start_offset) / options_.rate;
          std::unique_lock<std::mutex> lock(mutex_);
          cv_.wait_until(lock, wall_start + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(wait)),
                         [this] { return stopping_.load(); });
          if (stopping_.load()) {
            break;
          }
        }
        auto decoded = codec->decode(message.data.data(), message.data.size());
        if (!decoded) {
          continue;
        }
        if (clock != nullptr) {
          clock->set(static_cast<double>(message.log_time) * 1e-9);
        }
        const auto remapped = options_.remap.find(channel.topic);
        const std::string& topic = remapped == options_.remap.end() ? channel.topic : remapped->second;
        codec->publish(context_->topics(), topic, std::move(decoded), qos_from(channel.metadata));
        played_.fetch_add(1, std::memory_order_relaxed);
      }
      }
    } while (options_.loop && !stopping_.load());
  } catch (const std::exception& error) {
    system_log(LogLevel::Error, "srf.bag", "play failed: %s", error.what());
  }
  finished_.store(!stopping_.load());
  cv_.notify_all();
  if (!options_.quiet && finished_.load()) {
    system_log(LogLevel::Info, "srf.bag", "played %zu file(s): %llu messages", options_.paths.size(),
               static_cast<unsigned long long>(played_.load()));
  }
}

bool Player::wait_finished(double timeout_seconds) {
  std::unique_lock<std::mutex> lock(mutex_);
  const auto done = [this] { return finished_.load() || stopping_.load(); };
  if (timeout_seconds < 0.0) {
    cv_.wait(lock, done);
  } else {
    cv_.wait_for(lock, std::chrono::duration<double>(timeout_seconds), done);
  }
  return finished_.load();
}

void Player::shutdown() {
  stopping_.store(true);
  cv_.notify_all();
  if (thread_.joinable()) {
    thread_.join();
  }
  context_ = nullptr;
}

}  // namespace srf::bag
