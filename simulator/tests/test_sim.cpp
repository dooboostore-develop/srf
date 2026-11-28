#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "srf/context.hpp"
#include "srf/tf/math.hpp"
#include "srf/nodes/diff_drive_odometry.hpp"
#include "srf/nodes/ekf.hpp"
#include "srf/simulator/simulator.hpp"
#include "srf/simulator/worlds/maze_world.hpp"
#include "srf/simulator/runner.hpp"
#include "srf/simulator/robots/turtlebot/turtlebot.hpp"
#include "srf/tf/tf_ros.hpp"
#include "srf/time/time.hpp"

#include "test_framework.hpp"

namespace {

class Bridge final : public srf::Node {
 public:
  Bridge(srf::Context& context, srf::simulator::TurtleBot& robot)
      : Node(context, "TestBridge"), robot_(robot) {
    robot_.set_scan_callback([this](const srf::msgs::LaserScan& scan) {
      publish("scan", scan, srf::QOS_SENSOR_DATA);
    });
    robot_.set_imu_callback([this](const srf::msgs::Imu& imu) {
      publish("imu", imu, srf::QOS_SENSOR_DATA);
    });
    timer_ = create_timer(0.05, [this] {
      const auto positions = robot_.joint_positions();
      srf::msgs::JointState state;
      state.header.stamp = now();
      for (const auto& [name, position] : positions) {
        state.name.push_back(name);
        state.position.push_back(position);
      }
      publish(srf::JOINT_STATES_TOPIC_NAME, std::move(state));
    });
  }

 private:
  srf::simulator::TurtleBot& robot_;
  srf::Timer timer_;
};

class Recorder final : public srf::Node {
 public:
  explicit Recorder(srf::Context& context) : Node(context, "Recorder") {
    subscribe<srf::msgs::Odometry>("odom", [this](const srf::msgs::Odometry& message) {
      std::lock_guard<std::mutex> lock(mutex_);
      odom = message;
    });
    subscribe<srf::msgs::Odometry>("odometry/filtered", [this](const srf::msgs::Odometry& message) {
      std::lock_guard<std::mutex> lock(mutex_);
      filtered = message;
    });
    subscribe<srf::msgs::LaserScan>("scan", [this](const srf::msgs::LaserScan& message) {
      std::lock_guard<std::mutex> lock(mutex_);
      scan = message;
    });
    subscribe<srf::msgs::Imu>("imu", [this](const srf::msgs::Imu& message) {
      std::lock_guard<std::mutex> lock(mutex_);
      imu = message;
    });
  }

  std::optional<srf::msgs::Odometry> odom;
  std::optional<srf::msgs::Odometry> filtered;
  std::optional<srf::msgs::LaserScan> scan;
  std::optional<srf::msgs::Imu> imu;

 private:
  std::mutex mutex_;
};

}  // namespace

SRF_TEST(world_rays_and_straight_motion) {
  srf::simulator::MazeWorld world(0);
  auto robot_holder = std::make_unique<srf::simulator::TurtleBot>();
  // (0.28, 0)의 노란 graspable 퍽을 피해 (0, 0.5)에서 +x로 출발한다.
  auto* actual = static_cast<srf::simulator::TurtleBot*>(
      world.add(std::move(robot_holder), srf::msgs::Pose2D{0.0, 0.5, 0.0}));
  const double ahead = world.ray_distance(0.0, 0.5, 0.0);
  CHECK(std::isfinite(ahead));
  CHECK(ahead > 0.5);
  CHECK(ahead < 2.3);
  actual->set_command(srf::msgs::Twist{{0.2, 0.0, 0.0}, {0.0, 0.0, 0.0}});
  for (int i = 0; i < 120; ++i) {
    world.step(1.0 / 60.0);  // 2초
  }
  CHECK_NEAR(0.4, actual->pose.x, 0.02);
  CHECK_NEAR(0.5, actual->pose.y, 0.02);
  CHECK_NEAR(0.0, actual->pose.theta, 0.02);
}

SRF_TEST(simulation_publishes_scan_imu_odom_and_filtered) {
  auto time_source = std::make_shared<srf::SimulatedTimeSource>();
  srf::Context::Options options;
  options.time_source = time_source;
  srf::Context context(options);

  srf::simulator::MazeWorld world(0, 7);
  auto robot_holder = std::make_unique<srf::simulator::TurtleBot>(true, 7);
  auto* robot = static_cast<srf::simulator::TurtleBot*>(world.add(std::move(robot_holder)));

  Bridge bridge(context, *robot);
  srf::nodes::DiffDriveOdometry odometry(context, "odom_node", {{"publish_tf", false}});
  srf::nodes::Ekf ekf(context, "ekf",
                        {{"odom0", std::string("odom")},
                         {"odom0_config", [] {
                            std::vector<bool> config(15, false);
                            config[6] = true;
                            config[11] = true;
                            return config;
                          }()},
                         {"imu0", std::string("imu")},
                         {"imu0_config", [] {
                            std::vector<bool> config(15, false);
                            config[11] = true;
                            return config;
                          }()},
                         {"publish_tf", true}});
  Recorder recorder(context);

  robot->set_command(srf::msgs::Twist{{0.15, 0.0, 0.0}, {0.0, 0.0, 0.4}});
  for (int i = 0; i < 300; ++i) {  // 5초
    world.step(1.0 / 60.0);
    time_source->set(world.time());
  }

  CHECK(recorder.odom.has_value());
  CHECK(recorder.filtered.has_value());
  CHECK(recorder.scan.has_value());
  CHECK(recorder.imu.has_value());
  if (recorder.scan) {
    CHECK_EQ(360u, recorder.scan->ranges.size());
    bool finite = false;
    for (float range : recorder.scan->ranges) {
      finite = finite || std::isfinite(range);
    }
    CHECK(finite);
  }
  if (recorder.odom && recorder.filtered) {
    const double odom_error = std::hypot(recorder.odom->pose.pose.position.x - robot->pose.x,
                                         recorder.odom->pose.pose.position.y - robot->pose.y);
    const double filtered_error = std::hypot(recorder.filtered->pose.pose.position.x - robot->pose.x,
                                             recorder.filtered->pose.pose.position.y - robot->pose.y);
    CHECK(odom_error < 2.0);
    CHECK(filtered_error < 1.5);
    CHECK_EQ(0u, odometry.jumps());
  }
  time_source->set(world.time() + 0.01);
  context.shutdown();
}

SRF_TEST(simulation_runner_steps_world) {
  srf::simulator::MazeWorld world(0, 3);
  srf::simulator::SimulationRunner runner(world, 120.0);
  int steps = 0;
  runner.add_listener([&](srf::simulator::World&) { ++steps; });
  runner.step_once();
  CHECK_EQ(1, steps);
  CHECK_NEAR(1.0 / 120.0, world.time(), 1e-12);
  runner.start();
  while (steps < 5) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  runner.stop();
  CHECK(steps >= 5);
}

SRF_TEST(simulation_runner_post_runs_on_step_thread) {
  srf::simulator::World world;
  auto object = std::make_unique<srf::simulator::WorldObject>();
  object->radius = 0.02;
  object->height = 0.12;
  object->movable = true;
  auto* puck = world.add(std::move(object), srf::msgs::Pose2D{0.28, 0.0, 0.0});
  srf::simulator::SimulationRunner runner(world, 120.0);
  runner.post([](srf::simulator::World& current) {
    current.objects().front()->pose.x = 1.25;
  });
  runner.step_once();
  CHECK_NEAR(1.25, puck->pose.x, 1e-12);
}

SRF_TEST(simulator_uses_injected_world_and_robot) {
  srf::Context context;
  srf::simulator::MazeWorld world(0, 42);
  auto robot_holder = std::make_unique<srf::simulator::TurtleBot>(false, 42);
  auto* robot = static_cast<srf::simulator::TurtleBot*>(world.add(std::move(robot_holder)));
  srf::simulator::Simulator simulator(context, world, *robot,
                                        srf::simulator::SimulatorOptions{100.0});
  robot->set_command(srf::msgs::Twist{{0.16, 0.0, 0.0}, {0.0, 0.0, 0.28}});
  CHECK_NEAR(0.16, simulator.robot().state().command.linear.x, 1e-9);
  CHECK_NEAR(0.28, simulator.robot().state().command.angular.z, 1e-9);
  simulator.runner().step_once();
  const auto snapshot = simulator.snapshots().latest();
  CHECK(snapshot != nullptr);
  if (snapshot) {
    CHECK_NEAR(world.time(), snapshot->time, 1e-12);
    CHECK_NEAR(robot->pose.x, snapshot->robot_pose.x, 1e-12);
  }
  context.shutdown();
}
