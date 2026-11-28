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

// ---------------------------------------------------------------------------
// 서비스 · 액션
// ---------------------------------------------------------------------------

#include <std_srvs/srv/set_bool.hpp>
#include <std_srvs/srv/trigger.hpp>

#include "srf/action.hpp"

namespace {

srf::App make_app_with(srf::ros2::Ros2BridgeOptions options, srf::App::NodeCreate create) {
  options.topics.clear();
  return srf::App(std::move(create), {}, srf::extensions(std::make_unique<srf::ros2::Ros2Bridge>(std::move(options))));
}

}  // namespace

SRF_TEST(ros2_bridge_services_both_directions) {
  srf::ros2::Ros2BridgeOptions options;
  options.services = {
      {"enable", "std_srvs/SetBool", srf::ros2::Direction::RosToSrf, {}},
      {"ros_trigger", "std_srvs/Trigger", srf::ros2::Direction::SrfToRos, {}},
  };
  srf::App app = make_app_with(options, [](srf::Context& context) {
    std::vector<std::unique_ptr<srf::Node>> nodes;
    auto node = std::make_unique<srf::Node>(context, "srf_services");
    node->create_service<srf::msgs::SetBoolRequest, srf::msgs::SetBoolResponse>(
        "enable", [](const srf::msgs::SetBoolRequest& request) {
          return srf::msgs::SetBoolResponse{request.data, "handled by srf"};
        });
    nodes.push_back(std::move(node));
    return nodes;
  });
  RosPeer peer;
  // ROS → SRF
  auto client = peer.node->create_client<std_srvs::srv::SetBool>("/enable");
  CHECK(client->wait_for_service(5s));
  auto request = std::make_shared<std_srvs::srv::SetBool::Request>();
  request->data = true;
  auto future = client->async_send_request(request);
  CHECK(future.wait_for(5s) == std::future_status::ready);
  const auto response = future.get();
  CHECK(response->success);
  CHECK_EQ(std::string("handled by srf"), response->message);
  // SRF → ROS
  auto service = peer.node->create_service<std_srvs::srv::Trigger>(
      "/ros_trigger", [](const std::shared_ptr<std_srvs::srv::Trigger::Request>,
                         std::shared_ptr<std_srvs::srv::Trigger::Response> res) {
        res->success = true;
        res->message = "handled by ros";
      });
  const auto srf_response =
      app.context().services().call<srf::msgs::TriggerRequest, srf::msgs::TriggerResponse>("ros_trigger", {});
  CHECK(srf_response.success);
  CHECK_EQ(std::string("handled by ros"), srf_response.message);
}

#ifdef SRF_ROS2_HAS_NAV2
#include <nav2_msgs/action/navigate_to_pose.hpp>
#include <rclcpp_action/rclcpp_action.hpp>

#include "srf/msgs/nav2_msgs.hpp"

using Nav = nav2_msgs::action::NavigateToPose;
using SrfNav = srf::ActionServer<srf::msgs::nav2::NavigateToPoseGoal, srf::msgs::nav2::NavigateToPoseFeedback,
                                 srf::msgs::nav2::NavigateToPoseResult>;

SRF_TEST(ros2_bridge_navigate_action_ros_to_srf) {
  // rviz2의 2D Goal Pose처럼 ROS 액션 클라이언트가 goal을 보내면 SRF 내비게이션이 처리한다.
  srf::ros2::Ros2BridgeOptions options;
  options.actions = {{"navigate_to_pose", "nav2_msgs/NavigateToPose", srf::ros2::Direction::RosToSrf, {}}};
  std::atomic<double> goal_x{0.0};
  srf::App app = make_app_with(options, [](srf::Context&) { return std::vector<std::unique_ptr<srf::Node>>{}; });
  SrfNav navigator(app.context(), "navigate_to_pose",
                   [&](srf::ServerGoalHandle<srf::msgs::nav2::NavigateToPoseGoal, srf::msgs::nav2::NavigateToPoseFeedback>& h) {
                     goal_x = h.goal().pose.pose.position.x;
                     srf::msgs::nav2::NavigateToPoseFeedback feedback;
                     feedback.distance_remaining = 0.5;
                     h.publish_feedback(feedback);
                     std::this_thread::sleep_for(100ms);
                     srf::msgs::nav2::NavigateToPoseResult result;
                     result.error_msg = "arrived";
                     return result;
                   });
  RosPeer peer;
  auto client = rclcpp_action::create_client<Nav>(peer.node, "/navigate_to_pose");
  CHECK(client->wait_for_action_server(5s));
  std::atomic<float> feedback_remaining{-1.0F};
  rclcpp_action::Client<Nav>::SendGoalOptions send;
  send.feedback_callback = [&](auto, const std::shared_ptr<const Nav::Feedback> fb) { feedback_remaining = fb->distance_remaining; };
  Nav::Goal goal;
  goal.pose.header.frame_id = "map";
  goal.pose.pose.position.x = 1.25;
  auto goal_future = client->async_send_goal(goal, send);
  CHECK(goal_future.wait_for(5s) == std::future_status::ready);
  auto goal_handle = goal_future.get();
  CHECK(goal_handle != nullptr);
  auto result_future = client->async_get_result(goal_handle);
  CHECK(result_future.wait_for(5s) == std::future_status::ready);
  const auto wrapped = result_future.get();
  CHECK(wrapped.code == rclcpp_action::ResultCode::SUCCEEDED);
  CHECK_EQ(std::string("arrived"), wrapped.result->error_msg);
  CHECK_NEAR(1.25, goal_x.load(), 1e-9);
  CHECK_NEAR(0.5, feedback_remaining.load(), 1e-6);
}

SRF_TEST(ros2_bridge_navigate_action_srf_to_ros) {
  // SRF가 보낸 goal을 ROS nav2(여기서는 테스트용 액션 서버)가 처리한다.
  srf::ros2::Ros2BridgeOptions options;
  options.actions = {{"ros_navigate", "nav2_msgs/NavigateToPose", srf::ros2::Direction::SrfToRos, {}}};
  srf::App app = make_app_with(options, [](srf::Context&) { return std::vector<std::unique_ptr<srf::Node>>{}; });
  RosPeer peer;
  using Handle = rclcpp_action::ServerGoalHandle<Nav>;
  std::vector<std::thread> workers;
  std::mutex workers_mutex;
  auto server = rclcpp_action::create_server<Nav>(
      peer.node, "/ros_navigate",
      [](const rclcpp_action::GoalUUID&, std::shared_ptr<const Nav::Goal>) { return rclcpp_action::GoalResponse::ACCEPT_AND_EXECUTE; },
      [](std::shared_ptr<Handle>) { return rclcpp_action::CancelResponse::ACCEPT; },
      [&](std::shared_ptr<Handle> handle) {
        std::lock_guard<std::mutex> lock(workers_mutex);
        workers.emplace_back([handle] {
          auto feedback = std::make_shared<Nav::Feedback>();
          feedback->distance_remaining = 2.0F;
          handle->publish_feedback(feedback);
          std::this_thread::sleep_for(100ms);
          auto result = std::make_shared<Nav::Result>();
          result->error_msg = "ros done x=" + std::to_string(handle->get_goal()->pose.pose.position.x);
          handle->succeed(result);
        });
      });
  srf::ActionClient<srf::msgs::nav2::NavigateToPoseGoal, srf::msgs::nav2::NavigateToPoseFeedback,
                    srf::msgs::nav2::NavigateToPoseResult>
      client(app.context(), "ros_navigate");
  std::atomic<double> remaining{-1.0};
  srf::msgs::nav2::NavigateToPoseGoal goal;
  goal.pose.pose.position.x = 3.0;
  auto handle = client.send_goal(goal, [&](const srf::msgs::nav2::NavigateToPoseFeedback& fb) { remaining = fb.distance_remaining; });
  CHECK(handle->accepted());
  const auto outcome = handle->result(10.0);
  CHECK(outcome.status == srf::GoalStatus::Succeeded);
  const auto* result = std::any_cast<srf::msgs::nav2::NavigateToPoseResult>(&outcome.result);
  CHECK(result != nullptr && result->error_msg.find("ros done x=3") == 0);
  CHECK_NEAR(2.0, remaining.load(), 1e-6);
  client.shutdown();
  for (auto& worker : workers) {
    worker.join();
  }
}
#endif
