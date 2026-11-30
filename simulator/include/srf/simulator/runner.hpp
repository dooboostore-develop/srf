#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "srf/simulator/world.hpp"

namespace srf::simulator {

// 월드를 고정 간격(step_hz)으로 실시간에 맞춰 돌린다. 월드는 이 스레드만 만진다.
// 스텝이 끝날 때마다 listener(world)를 부른다 (시뮬레이션 스레드).
class SimulationRunner {
 public:
  explicit SimulationRunner(World& world, double step_hz = 60.0);
  ~SimulationRunner();

  SimulationRunner(const SimulationRunner&) = delete;
  SimulationRunner& operator=(const SimulationRunner&) = delete;

  [[nodiscard]] double dt() const { return dt_; }
  // 배속: 1.0 = 실시간, 2.0 = 두 배, 0 = 일시정지. 월드 스텝 간격(dt)은 그대로 두고
  // 실시간 페이싱만 바꾼다. 엔진 타이머는 SimulatedTimeSource 를 쓰므로 같이 빨라진다.
  void set_speed(double speed);
  [[nodiscard]] double speed() const { return speed_.load(std::memory_order_relaxed); }
  void add_listener(std::function<void(World&)> listener);
  // 다른 스레드(UI 등)에서 월드 변경을 예약한다. 다음 스텝에서 시뮬레이션 스레드가 실행한다.
  void post(std::function<void(World&)> task);
  void step_once();
  void start();
  void stop();

 private:
  void loop();

  World& world_;
  double dt_;
  std::vector<std::function<void(World&)>> listeners_;
  std::vector<std::function<void(World&)>> posted_;
  std::atomic<double> speed_{1.0};
  std::thread thread_;
  std::mutex mutex_;
  std::condition_variable wake_;
  bool stop_ = false;
  bool running_ = false;
};

}  // namespace srf::simulator
