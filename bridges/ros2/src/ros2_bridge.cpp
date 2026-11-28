#include "srf/bridges/ros2/ros2_bridge.hpp"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include <rclcpp/rclcpp.hpp>
#include <rmw/types.h>

#include "convert.hpp"
#include "srf/context.hpp"

namespace srf::ros2 {

namespace {

// 브리지가 ROS에서 받아 SRF에 넣은 메시지. SRF 콜백에서 같은 객체가 오면 ROS로 되돌리지 않는다.
// 콜백이 도는 동안 메시지는 살아 있으므로, 같은 주소에 살아 있는 weak_ptr가 있으면 바로 그 객체다.
class OwnMessages {
 public:
  void remember(const std::shared_ptr<const void>& message) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (items_.size() > 256) {
      std::erase_if(items_, [](const auto& item) { return item.second.expired(); });
    }
    items_[message.get()] = message;
  }

  bool contains(const void* message) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = items_.find(message);
    return found != items_.end() && !found->second.expired();
  }

 private:
  std::mutex mutex_;
  std::unordered_map<const void*, std::weak_ptr<const void>> items_;
};

rclcpp::QoS to_ros_qos(const TopicRoute& route) {
  rclcpp::QoS qos = route.qos.depth ? rclcpp::QoS(rclcpp::KeepLast(*route.qos.depth)) : rclcpp::QoS(rclcpp::KeepAll());
  if (route.qos.latched()) {
    qos.transient_local();
  } else {
    qos.durability_volatile();
  }
  if (route.reliability == Reliability::BestEffort) {
    qos.best_effort();
  } else {
    qos.reliable();
  }
  return qos;
}

bool same_gid(const rmw_gid_t& a, const rmw_gid_t& b) {
  return std::equal(std::begin(a.data), std::end(a.data), std::begin(b.data));
}

}  // namespace

struct Ros2Bridge::Impl {
  // 경로 하나. 방향에 따라 SRF 구독 + ROS 발행, ROS 구독 + SRF 발행을 든다.
  struct Link {
    std::shared_ptr<srf::detail::SubscriptionBase> srf_subscription;
    std::shared_ptr<rclcpp::PublisherBase> ros_publisher;
    std::shared_ptr<rclcpp::SubscriptionBase> ros_subscription;
  };

  using MakeLink = std::function<Link(Impl&, const TopicRoute&, const std::string& ros_topic)>;

  explicit Impl(Ros2BridgeOptions options_value) : options(std::move(options_value)) {}

  // SRF 메시지 S ↔ ROS 메시지 R 한 쌍 = 표 한 줄.
  template <class S, class R>
  static std::pair<std::string, MakeLink> entry() {
    return {std::string(msgs::message_type_name<S>()), [](Impl& self, const TopicRoute& route, const std::string& ros_topic) {
              Link link;
              const rclcpp::QoS qos = to_ros_qos(route);
              Context& context = *self.context;
              if (route.direction != Direction::RosToSrf) {
                auto publisher = self.node->create_publisher<R>(ros_topic, qos);
                link.ros_publisher = publisher;
                link.srf_subscription =
                    context.topics()
                        .subscribe<S>(
                            route.topic,
                            [&self, publisher](const S& message) {
                              if (self.own.contains(&message)) {
                                return;  // ROS에서 받아 넣은 메시지: 되돌려 보내지 않는다
                              }
                              R out;
                              detail::convert(message, out);
                              publisher->publish(out);
                            },
                            route.qos)
                        .base();
              }
              if (route.direction != Direction::SrfToRos) {
                std::shared_ptr<rclcpp::PublisherBase> own_publisher = link.ros_publisher;
                const std::string srf_topic = route.topic;
                const QoS srf_qos = route.qos;
                link.ros_subscription = self.node->create_subscription<R>(
                    ros_topic, qos,
                    [&self, &context, own_publisher, srf_topic, srf_qos](const R& message,
                                                                        const rclcpp::MessageInfo& info) {
                      if (own_publisher && same_gid(info.get_rmw_message_info().publisher_gid, own_publisher->get_gid())) {
                        return;  // 브리지가 SRF에서 받아 낸 메시지: 되돌려 보내지 않는다
                      }
                      auto converted = std::make_shared<S>();
                      detail::convert(message, *converted);
                      std::shared_ptr<const S> shared = std::move(converted);
                      self.own.remember(shared);
                      context.topics().publish<S>(srf_topic, shared, srf_qos);
                    });
              }
              return link;
            }};
  }

  static const std::unordered_map<std::string, MakeLink>& table() {
    static const std::unordered_map<std::string, MakeLink> types{
        entry<msgs::TFMessage, tf2_msgs::msg::TFMessage>(),
        entry<msgs::LaserScan, sensor_msgs::msg::LaserScan>(),
        entry<msgs::Odometry, nav_msgs::msg::Odometry>(),
        entry<msgs::Imu, sensor_msgs::msg::Imu>(),
        entry<msgs::JointState, sensor_msgs::msg::JointState>(),
        entry<msgs::OccupancyGrid, nav_msgs::msg::OccupancyGrid>(),
        entry<msgs::Twist, geometry_msgs::msg::Twist>(),
        entry<msgs::Path, nav_msgs::msg::Path>(),
        entry<msgs::PoseStamped, geometry_msgs::msg::PoseStamped>(),
        entry<msgs::PoseWithCovarianceStamped, geometry_msgs::msg::PoseWithCovarianceStamped>(),
        entry<msgs::String, std_msgs::msg::String>(),
        entry<msgs::Bool, std_msgs::msg::Bool>(),
    };
    return types;
  }

  std::string ros_topic_for(const TopicRoute& route) const {
    if (!route.ros_topic.empty()) {
      return route.ros_topic;
    }
    std::string prefix = options.ros_namespace;
    while (!prefix.empty() && prefix.back() == '/') {
      prefix.pop_back();
    }
    if (!prefix.empty() && prefix.front() != '/') {
      prefix.insert(prefix.begin(), '/');
    }
    return prefix + "/" + route.topic;
  }

  void start(Context& context_value) {
    context = &context_value;
    // 경로를 먼저 검사해 ROS를 건드리기 전에 설정 오류를 알린다.
    for (const auto& route : options.topics) {
      if (table().find(route.type) == table().end()) {
        throw std::invalid_argument("srf ros2 bridge: '" + route.topic + "'의 타입 '" + route.type +
                                    "'은 변환표에 없다");
      }
    }
    if (!rclcpp::ok()) {
      // 종료는 App이 맡는다: rclcpp가 SIGINT 핸들러를 설치하지 않게 한다.
      rclcpp::init(0, nullptr, rclcpp::InitOptions(), rclcpp::SignalHandlerOptions::None);
      owns_rclcpp = true;
    }
    node = std::make_shared<rclcpp::Node>(options.node_name);
    for (const auto& route : options.topics) {
      links.push_back(table().at(route.type)(*this, route, ros_topic_for(route)));
    }
    executor = std::make_shared<rclcpp::executors::SingleThreadedExecutor>();
    executor->add_node(node);
    spin_thread = std::thread([this] { executor->spin(); });
  }

  void shutdown() {
    if (context == nullptr) {
      return;
    }
    // SRF 쪽을 먼저 끊어 더 이상 ROS로 내보내지 않게 한 뒤 ROS 실행기를 멈춘다.
    for (auto& link : links) {
      if (link.srf_subscription) {
        link.srf_subscription->cancel();
      }
    }
    if (executor) {
      executor->cancel();
    }
    if (spin_thread.joinable()) {
      spin_thread.join();
    }
    links.clear();
    executor.reset();
    node.reset();
    if (owns_rclcpp) {
      rclcpp::shutdown();
      owns_rclcpp = false;
    }
    context = nullptr;
  }

  Ros2BridgeOptions options;
  Context* context = nullptr;
  OwnMessages own;
  rclcpp::Node::SharedPtr node;
  std::shared_ptr<rclcpp::executors::SingleThreadedExecutor> executor;
  std::thread spin_thread;
  std::vector<Link> links;
  bool owns_rclcpp = false;
};

std::vector<TopicRoute> default_topics() {
  return {
      {"tf", "tf2_msgs/TFMessage", Direction::Both, QOS_TF, Reliability::Reliable, {}},
      {"tf_static", "tf2_msgs/TFMessage", Direction::Both, QOS_TF_STATIC, Reliability::Reliable, {}},
      {"scan", "sensor_msgs/LaserScan", Direction::SrfToRos, QOS_SENSOR_DATA, Reliability::BestEffort, {}},
      {"odom", "nav_msgs/Odometry", Direction::SrfToRos, QOS_DEFAULT, Reliability::Reliable, {}},
      {"imu", "sensor_msgs/Imu", Direction::SrfToRos, QOS_SENSOR_DATA, Reliability::BestEffort, {}},
      {"joint_states", "sensor_msgs/JointState", Direction::SrfToRos, QOS_DEFAULT, Reliability::Reliable, {}},
      {"map", "nav_msgs/OccupancyGrid", Direction::SrfToRos, QOS_LATCHED, Reliability::Reliable, {}},
      // BEST_EFFORT 구독은 RELIABLE/BEST_EFFORT 발행자 모두와 맞는다 (teleop 도구마다 다르다).
      {"cmd_vel", "geometry_msgs/Twist", Direction::RosToSrf, QOS_COMMAND, Reliability::BestEffort, {}},
  };
}

std::vector<std::string> Ros2Bridge::supported_types() {
  std::vector<std::string> names;
  for (const auto& [name, make] : Impl::table()) {
    (void)make;
    names.push_back(name);
  }
  return names;
}

Ros2Bridge::Ros2Bridge(Ros2BridgeOptions options) : impl_(std::make_unique<Impl>(std::move(options))) {}

Ros2Bridge::~Ros2Bridge() { shutdown(); }

void Ros2Bridge::start(Context& context) { impl_->start(context); }

void Ros2Bridge::shutdown() { impl_->shutdown(); }

}  // namespace srf::ros2
