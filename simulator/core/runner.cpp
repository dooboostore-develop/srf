#include "srf/simulator/runner.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <vector>

namespace srf::simulator {

SimulationRunner::SimulationRunner(World& world, double step_hz) : world_(world), dt_(1.0 / step_hz) {
  if (!(step_hz > 0.0)) {
    throw std::invalid_argument("step_hz는 0보다 커야 한다");
  }
}

SimulationRunner::~SimulationRunner() { stop(); }

void SimulationRunner::add_listener(std::function<void(World&)> listener) {
  if (listener) {
    listeners_.push_back(std::move(listener));
  }
}

void SimulationRunner::post(std::function<void(World&)> task) {
  if (!task) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  posted_.push_back(std::move(task));
}

void SimulationRunner::set_speed(double speed) {
  constexpr double kMaxSpeed = 200.0;  // 화면 배속 상한 (recycling_view 150·200) 과 같게
  if (!std::isfinite(speed) || speed < 0.0) {
    speed = 0.0;
  }
  speed = std::min(speed, kMaxSpeed);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    speed_.store(speed, std::memory_order_relaxed);
  }
  wake_.notify_all();  // 자고 있으면 새 배속으로 바로 다시 계산한다
}

void SimulationRunner::step_once() {
  std::vector<std::function<void(World&)>> tasks;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    tasks.swap(posted_);
  }
  for (auto& task : tasks) {
    task(world_);
  }
  world_.step(dt_);
  for (auto& listener : listeners_) {
    listener(world_);
  }
}

void SimulationRunner::start() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_) {
      return;
    }
    stop_ = false;
    running_ = true;
  }
  thread_ = std::thread([this] { loop(); });
}

void SimulationRunner::stop() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!running_) {
      return;
    }
    stop_ = true;
  }
  wake_.notify_all();
  if (thread_.joinable() && thread_.get_id() != std::this_thread::get_id()) {
    thread_.join();
  }
  std::lock_guard<std::mutex> lock(mutex_);
  running_ = false;
}

void SimulationRunner::loop() {
  using Clock = std::chrono::steady_clock;
  auto next = Clock::now();
  std::unique_lock<std::mutex> lock(mutex_);
  while (!stop_) {
    const double speed = speed_.load(std::memory_order_relaxed);
    if (speed <= 0.0) {
      // 일시정지: 월드를 멈추고, 배속이 0 이 아니게 바뀔 때까지 기다린다.
      next = Clock::now();
      wake_.wait(lock, [this, speed] {
        return stop_ || speed_.load(std::memory_order_relaxed) != speed;
      });
      continue;
    }
    lock.unlock();
    step_once();
    next += std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(dt_ / speed));
    lock.lock();
    if (stop_) {
      break;
    }
    wake_.wait_until(lock, next, [this, speed] {
      return stop_ || speed_.load(std::memory_order_relaxed) != speed;
    });
    if (stop_) {
      break;
    }
    if (speed_.load(std::memory_order_relaxed) != speed) {
      next = Clock::now();  // 배속이 바뀌었다: 새 주기로 다시 맞춘다
    } else if (Clock::now() - next > std::chrono::milliseconds(250)) {
      next = Clock::now();  // 너무 밀렸다: 따라잡지 않고 버린다
    }
  }
}

}  // namespace srf::simulator
