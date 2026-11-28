// 같은 프로세스 안에서 SRF 앱 + Ros2Bridge + 별도 ROS 2 노드로 양방향 전달을 확인한다.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <geometry_msgs/msg/twist.hpp>
#include <nav_msgs/msg/occupancy_grid.hpp>
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/laser_scan.hpp>
#include <tf2_msgs/msg/tf_message.hpp>

#include "srf/app.hpp"
#include "srf/bridges/ros2/ros2_bridge.hpp"
#include "test_framework.hpp"

using namespace std::chrono_literals;

namespace {

// 테스트용 ROS 2 노드. 자기 실행기 스레드에서 돈다. App(브리지)보다 먼저 소멸해야 한다.
struct RosPeer {
  RosPeer() : node(std::make_shared<rclcpp::Node>("srf_bridge_test_peer")) {
    executor.add_node(node);
    thread = std::thread([this] { executor.spin(); });
  }
  ~RosPeer() {
    executor.cancel();
    thread.join();
  }
  rclcpp::Node::SharedPtr node;
  rclcpp::executors::SingleThreadedExecutor executor;
  std::thread thread;
};

bool wait_until(const std::function<bool()>& done, std::chrono::milliseconds timeout,
                const std::function<void()>& tick = {}) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (std::chrono::steady_clock::now() < deadline) {
    if (tick) {
      tick();
    }
    if (done()) {
      return true;
    }
    std::this_thread::sleep_for(50ms);
  }
  return done();
}

struct MapNode : srf::Node {
  explicit MapNode(srf::Context& context) : Node(context, "map_node") {
    srf::msgs::OccupancyGrid map;
    map.header = {12.25, "map"};
    map.info.resolution = 0.05;
    map.info.width = 2;
    map.info.height = 1;
    map.data = {0, 100};
    publish("map", map, srf::QOS_LATCHED);  // 브리지가 먼저 시작하므로 이것도 ROS로 간다
  }
};

srf::App make_app() {
  return srf::App(
      [](srf::Context& context) {
        std::vector<std::unique_ptr<srf::Node>> nodes;
        nodes.push_back(std::make_unique<MapNode>(context));
        return nodes;
      },
      {}, srf::extensions(std::make_unique<srf::ros2::Ros2Bridge>()));
}

}  // namespace

SRF_TEST(ros2_bridge_srf_to_ros_scan_and_latched_map) {
  srf::App app = make_app();
  std::atomic<int> scans{0};
  std::atomic<bool> map_ok{false};
  std::atomic<bool> stamp_ok{false};
  {
    RosPeer peer;
    auto scan_sub = peer.node->create_subscription<sensor_msgs::msg::LaserScan>(
        "/scan", rclcpp::SensorDataQoS(), [&](const sensor_msgs::msg::LaserScan& scan) {
          if (scan.ranges.size() == 3 && scan.header.frame_id == "base_scan") {
            stamp_ok = scan.header.stamp.sec == 3 && scan.header.stamp.nanosec == 500000000u;
            ++scans;
          }
        });
    auto map_sub = peer.node->create_subscription<nav_msgs::msg::OccupancyGrid>(
        "/map", rclcpp::QoS(1).reliable().transient_local(), [&](const nav_msgs::msg::OccupancyGrid& map) {
          map_ok = map.info.width == 2 && map.data.size() == 2 && map.data[1] == 100 &&
                   map.header.stamp.sec == 12 && map.header.stamp.nanosec == 250000000u;
        });
    srf::msgs::LaserScan scan;
    scan.header = {3.5, "base_scan"};
    scan.ranges = {1.0F, 2.0F, 3.0F};
    CHECK(wait_until([&] { return scans.load() > 0; }, 5s,
                     [&] { app.context().topics().publish("scan", scan, srf::QOS_SENSOR_DATA); }));
    CHECK(stamp_ok.load());
    CHECK(wait_until([&] { return map_ok.load(); }, 5s));
  }
}

SRF_TEST(ros2_bridge_ros_to_srf_cmd_vel) {
  srf::App app = make_app();
  std::atomic<bool> got{false};
  std::atomic<double> linear{0.0};
  auto subscription = app.context().topics().subscribe<srf::msgs::Twist>(
      "cmd_vel",
      [&](const srf::msgs::Twist& twist) {
        linear = twist.linear.x;
        got = true;
      },
      srf::QOS_COMMAND);
  {
    RosPeer peer;
    auto publisher = peer.node->create_publisher<geometry_msgs::msg::Twist>("/cmd_vel", 10);
    geometry_msgs::msg::Twist twist;
    twist.linear.x = 0.21;
    CHECK(wait_until([&] { return got.load(); }, 5s, [&] { publisher->publish(twist); }));
    CHECK_NEAR(0.21, linear.load(), 1e-12);
  }
  subscription.cancel();
}

SRF_TEST(ros2_bridge_tf_both_directions_without_echo) {
  srf::App app = make_app();
  std::mutex mutex;
  std::vector<std::string> srf_children;
  std::vector<std::string> ros_children;
  auto srf_sub = app.context().topics().subscribe<srf::msgs::TFMessage>(
      "tf",
      [&](const srf::msgs::TFMessage& message) {
        std::lock_guard<std::mutex> lock(mutex);
        for (const auto& transform : message.transforms) {
          srf_children.push_back(transform.child_frame_id);
        }
      },
      srf::QOS_TF);
  const auto count = [&](const std::vector<std::string>& items, const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex);
    return static_cast<int>(std::count(items.begin(), items.end(), name));
  };
  {
    RosPeer peer;
    auto ros_sub = peer.node->create_subscription<tf2_msgs::msg::TFMessage>(
        "/tf", rclcpp::QoS(100), [&](const tf2_msgs::msg::TFMessage& message) {
          std::lock_guard<std::mutex> lock(mutex);
          for (const auto& transform : message.transforms) {
            ros_children.push_back(transform.child_frame_id);
          }
        });
    auto ros_pub = peer.node->create_publisher<tf2_msgs::msg::TFMessage>("/tf", rclcpp::QoS(100));

    // 디스커버리가 끝날 때까지 SRF → ROS로 한 번씩 보내 본다 (연결 확인용 프레임).
    srf::msgs::TFMessage probe{{srf::msgs::TransformStamped{{1.0, "odom"}, "probe", {}}}};
    CHECK(wait_until([&] { return count(ros_children, "probe") > 0; }, 5s,
                     [&] { app.context().topics().publish("tf", probe, srf::QOS_TF); }));
    std::this_thread::sleep_for(300ms);  // ROS 구독/발행 매칭도 끝나게

    // SRF → ROS: 한 번 보내면 ROS에 한 번 가고, SRF로 되돌아오지 않는다 (SRF 쪽은 자기 발행 1번만).
    srf::msgs::TFMessage from_srf{{srf::msgs::TransformStamped{{2.0, "odom"}, "srf_child", {}}}};
    app.context().topics().publish("tf", from_srf, srf::QOS_TF);
    CHECK(wait_until([&] { return count(ros_children, "srf_child") == 1; }, 3s));

    // ROS → SRF: 한 번 보내면 SRF에 한 번 가고, ROS로 되돌아오지 않는다 (ROS 쪽은 자기 발행 1번만).
    tf2_msgs::msg::TFMessage from_ros;
    from_ros.transforms.resize(1);
    from_ros.transforms[0].header.frame_id = "map";
    from_ros.transforms[0].child_frame_id = "ros_child";
    from_ros.transforms[0].transform.rotation.w = 1.0;
    ros_pub->publish(from_ros);
    CHECK(wait_until([&] { return count(srf_children, "ros_child") == 1; }, 3s));

    std::this_thread::sleep_for(500ms);  // 메아리가 있다면 이 사이에 도착한다
    CHECK_EQ(1, count(srf_children, "srf_child"));
    CHECK_EQ(1, count(ros_children, "srf_child"));
    CHECK_EQ(1, count(srf_children, "ros_child"));
    CHECK_EQ(1, count(ros_children, "ros_child"));
  }
  srf_sub.cancel();
}
