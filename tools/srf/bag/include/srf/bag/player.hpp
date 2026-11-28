#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "srf/extension.hpp"

namespace srf::bag {

struct PlayerOptions {
  std::string path;
  std::vector<std::string> paths;            // 여러 파일(나눠 녹화한 run1_0.mcap, run1_1.mcap ...)을 한 시간축으로. 있으면 path 대신
  std::vector<std::string> topics;           // 비우면 전부
  std::map<std::string, std::string> remap;  // 파일의 토픽 이름 → 발행할 이름
  double rate = 1.0;                         // 2.0 = 2배속
  double start_offset = 0.0;                 // 처음 몇 초를 건너뛴다
  bool loop = false;
  bool as_fast_as_possible = false;          // 시각 간격을 지키지 않고 바로바로 (결정적 재현·테스트용)
  bool drive_clock = false;                  // Context가 SimulatedTimeSource면 기록된 시각으로 시계를 맞춘다
  std::function<bool()> start_when;          // 이 조건이 참이 될 때까지 기다렸다 시작 (예: 피어 연결)
  bool quiet = false;
};

// MCAP 파일을 읽어 원래 시각 간격과 QoS로 토픽에 다시 발행한다.
// 노드를 다 만든 뒤(ready) 시작하므로 구독자가 첫 메시지부터 받는다.
//
//   srf::App app(create_nodes, options, srf::extensions(std::make_unique<srf::bag::Player>(opts)));
//   app_player->wait_finished();
class Player final : public srf::Extension {
 public:
  explicit Player(PlayerOptions options);
  ~Player() override;

  void start(Context& context) override;
  void ready() override;
  void shutdown() override;

  [[nodiscard]] bool finished() const { return finished_.load(); }
  bool wait_finished(double timeout_seconds = -1.0);  // 끝까지 재생했으면 true
  [[nodiscard]] std::uint64_t played() const { return played_.load(); }

 private:
  void run();

  PlayerOptions options_;
  Context* context_ = nullptr;
  std::thread thread_;
  std::atomic<bool> stopping_{false};
  std::atomic<bool> finished_{false};
  std::atomic<std::uint64_t> played_{0};
  std::mutex mutex_;
  std::condition_variable cv_;
};

}  // namespace srf::bag
