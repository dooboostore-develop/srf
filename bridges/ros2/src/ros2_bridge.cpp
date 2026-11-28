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
#include <rclcpp_action/rclcpp_action.hpp>
#include <rmw/types.h>

#include "convert.hpp"
#include "srf/action.hpp"
#include "srf/context.hpp"
#include "srf/service.hpp"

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

  struct ServiceLink {
    srf::ServiceServer srf_service;
    rclcpp::ServiceBase::SharedPtr ros_service;
    rclcpp::ClientBase::SharedPtr ros_client;
  };
  using MakeService = std::function<ServiceLink(Impl&, const ServiceRoute&, const std::string& ros_name)>;
  using MakeAction = std::function<std::shared_ptr<void>(Impl&, const ActionRoute&, const std::string& ros_name)>;

  std::chrono::duration<double> timeout() const { return std::chrono::duration<double>(options.call_timeout); }

  // SRF 서비스(요청 SReq, 응답 SRes) ↔ ROS 서비스 Srv. 응답에 success/message가 있다고 본다 (std_srvs).
  template <class SReq, class SRes, class Srv>
  static std::pair<std::string, MakeService> service_entry(std::string type) {
    return {std::move(type), [](Impl& self, const ServiceRoute& route, const std::string& ros_name) {
              ServiceLink link;
              Context& context = *self.context;
              const auto wait = self.timeout();
              if (route.direction == Direction::RosToSrf) {
                link.ros_service = self.node->create_service<Srv>(
                    ros_name,
                    [&context, name = route.name](const std::shared_ptr<typename Srv::Request> request,
                                                 std::shared_ptr<typename Srv::Response> response) {
                      SReq srf_request;
                      detail::convert(*request, srf_request);
                      try {
                        const SRes srf_response = context.services().call<SReq, SRes>(name, srf_request);
                        detail::convert(srf_response, *response);
                      } catch (const std::exception& error) {
                        response->success = false;
                        response->message = std::string("srf: ") + error.what();
                      }
                    },
                    rclcpp::ServicesQoS(), self.group);
              } else {
                auto client = self.node->create_client<Srv>(ros_name, rclcpp::ServicesQoS(), self.group);
                link.ros_client = client;
                link.srf_service = context.services().create_service<SReq, SRes>(
                    route.name, [client, wait, ros_name](const SReq& srf_request) {
                      if (!client->wait_for_service(std::chrono::duration_cast<std::chrono::nanoseconds>(wait))) {
                        throw std::runtime_error("ROS 서비스 '" + ros_name + "'가 없다");
                      }
                      auto request = std::make_shared<typename Srv::Request>();
                      detail::convert(srf_request, *request);
                      auto future = client->async_send_request(request);
                      if (future.wait_for(wait) != std::future_status::ready) {
                        throw std::runtime_error("ROS 서비스 '" + ros_name + "' 응답 timeout");
                      }
                      SRes srf_response;
                      detail::convert(*future.get(), srf_response);
                      return srf_response;
                    });
              }
              return link;
            }};
  }

  static const std::unordered_map<std::string, MakeService>& service_table() {
    static const std::unordered_map<std::string, MakeService> types{
        service_entry<msgs::SetBoolRequest, msgs::SetBoolResponse, std_srvs::srv::SetBool>("std_srvs/SetBool"),
        service_entry<msgs::TriggerRequest, msgs::TriggerResponse, std_srvs::srv::Trigger>("std_srvs/Trigger"),
    };
    return types;
  }

  // SRF 액션(Goal/Feedback/Result) ↔ ROS 액션 A. Result의 status를 ROS 결과 상태로 옮긴다.
  template <class SGoal, class SFeedback, class SResult, class A>
  static std::pair<std::string, MakeAction> action_entry(std::string type) {
    return {std::move(type), [](Impl& self, const ActionRoute& route, const std::string& ros_name) -> std::shared_ptr<void> {
              Context& context = *self.context;
              const auto wait = self.timeout();
              if (route.direction == Direction::RosToSrf) {
                using Handle = rclcpp_action::ServerGoalHandle<A>;
                auto srf_client = std::make_shared<srf::ActionClient<SGoal, SFeedback, SResult>>(context, route.name);
                auto server = rclcpp_action::create_server<A>(
                    self.node, ros_name,
                    [](const rclcpp_action::GoalUUID&, std::shared_ptr<const typename A::Goal>) {
                      return rclcpp_action::GoalResponse::ACCEPT_AND_EXECUTE;
                    },
                    [](std::shared_ptr<Handle>) { return rclcpp_action::CancelResponse::ACCEPT; },
                    [&self, srf_client](std::shared_ptr<Handle> handle) {
                      // 실행은 별도 스레드에서 (ROS 실행기를 막지 않는다). shutdown이 기다린다.
                      std::lock_guard<std::mutex> lock(self.workers_mutex);
                      self.workers.emplace_back([&self, srf_client, handle] {
                        auto result = std::make_shared<typename A::Result>();
                        SGoal goal;
                        detail::convert(*handle->get_goal(), goal);
                        std::shared_ptr<srf::ClientGoalHandle<SGoal, SFeedback, SResult>> srf_handle;
                        try {
                          srf_handle = srf_client->send_goal(goal, [handle](const SFeedback& feedback) {
                            auto ros_feedback = std::make_shared<typename A::Feedback>();
                            detail::convert(feedback, *ros_feedback);
                            handle->publish_feedback(ros_feedback);
                          });
                        } catch (const std::exception&) {
                          handle->abort(result);
                          return;
                        }
                        if (!srf_handle->accepted()) {
                          handle->abort(result);
                          return;
                        }
                        bool cancel_sent = false;
                        srf::ActionResult outcome{srf::GoalStatus::Accepted, std::any{}};
                        while (!self.stopping.load()) {
                          outcome = srf_handle->result(0.05);
                          if (outcome.status != srf::GoalStatus::Accepted) {
                            break;
                          }
                          if (handle->is_canceling() && !cancel_sent) {
                            cancel_sent = srf_handle->cancel();
                          }
                        }
                        if (outcome.result.has_value()) {
                          if (const auto* value = std::any_cast<SResult>(&outcome.result)) {
                            detail::convert(*value, *result);
                          }
                        }
                        if (outcome.status == srf::GoalStatus::Succeeded) {
                          handle->succeed(result);
                        } else if (outcome.status == srf::GoalStatus::Canceled && handle->is_canceling()) {
                          handle->canceled(result);
                        } else {
                          handle->abort(result);
                        }
                      });
                    },
                    rcl_action_server_get_default_options(), self.group);
                return std::make_shared<std::pair<decltype(server), decltype(srf_client)>>(server, srf_client);
              }
              auto client = rclcpp_action::create_client<A>(self.node, ros_name, self.group);
              auto srf_server = std::make_shared<srf::ActionServer<SGoal, SFeedback, SResult>>(
                  context, route.name, [&self, client, wait, ros_name](srf::ServerGoalHandle<SGoal, SFeedback>& srf_handle) {
                    SResult srf_result;
                    if (!client->wait_for_action_server(std::chrono::duration_cast<std::chrono::nanoseconds>(wait))) {
                      throw std::runtime_error("ROS 액션 서버 '" + ros_name + "'가 없다");
                    }
                    typename A::Goal goal;
                    detail::convert(srf_handle.goal(), goal);
                    typename rclcpp_action::Client<A>::SendGoalOptions send_options;
                    send_options.feedback_callback = [&srf_handle](auto, const std::shared_ptr<const typename A::Feedback> feedback) {
                      SFeedback srf_feedback;
                      detail::convert(*feedback, srf_feedback);
                      srf_handle.publish_feedback(srf_feedback);
                    };
                    auto goal_future = client->async_send_goal(goal, send_options);
                    if (goal_future.wait_for(wait) != std::future_status::ready || !goal_future.get()) {
                      throw std::runtime_error("ROS 액션 '" + ros_name + "'이 goal을 받지 않았다");
                    }
                    auto goal_handle = goal_future.get();
                    auto result_future = client->async_get_result(goal_handle);
                    bool cancel_sent = false;
                    while (result_future.wait_for(std::chrono::milliseconds(50)) != std::future_status::ready) {
                      if (self.stopping.load()) {
                        throw std::runtime_error("bridge 종료");
                      }
                      if (srf_handle.is_cancel_requested() && !cancel_sent) {
                        client->async_cancel_goal(goal_handle);
                        cancel_sent = true;
                      }
                    }
                    const auto wrapped = result_future.get();
                    if (wrapped.result) {
                      detail::convert(*wrapped.result, srf_result);
                    }
                    if (wrapped.code != rclcpp_action::ResultCode::SUCCEEDED) {
                      throw std::runtime_error("ROS 액션 결과: " + std::to_string(static_cast<int>(wrapped.code)));
                    }
                    return srf_result;
                  });
              return std::make_shared<std::pair<decltype(client), decltype(srf_server)>>(client, srf_server);
            }};
  }

  static const std::unordered_map<std::string, MakeAction>& action_table() {
    static const std::unordered_map<std::string, MakeAction> types{
#ifdef SRF_ROS2_HAS_NAV2
        action_entry<msgs::nav2::NavigateToPoseGoal, msgs::nav2::NavigateToPoseFeedback, msgs::nav2::NavigateToPoseResult,
                     nav2_msgs::action::NavigateToPose>("nav2_msgs/NavigateToPose"),
#endif
    };
    return types;
  }

  template <class Route>
  std::string ros_name_for(const Route& route) const {
    if (!route.ros_name.empty()) {
      return route.ros_name;
    }
    std::string prefix = options.ros_namespace;
    while (!prefix.empty() && prefix.back() == '/') {
      prefix.pop_back();
    }
    if (!prefix.empty() && prefix.front() != '/') {
      prefix.insert(prefix.begin(), '/');
    }
    return prefix + "/" + route.name;
  }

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
    for (const auto& route : options.services) {
      if (service_table().find(route.type) == service_table().end() || route.direction == Direction::Both) {
        throw std::invalid_argument("srf ros2 bridge: 서비스 '" + route.name + "'의 타입 '" + route.type +
                                    "' 또는 방향(RosToSrf/SrfToRos)이 맞지 않다");
      }
    }
    for (const auto& route : options.actions) {
      if (action_table().find(route.type) == action_table().end() || route.direction == Direction::Both) {
        throw std::invalid_argument("srf ros2 bridge: 액션 '" + route.name + "'의 타입 '" + route.type +
                                    "' 또는 방향이 맞지 않다 (nav2_msgs 없이 빌드했나?)");
      }
    }
    if (!rclcpp::ok()) {
      // 종료는 App이 맡는다: rclcpp가 SIGINT 핸들러를 설치하지 않게 한다.
      rclcpp::init(0, nullptr, rclcpp::InitOptions(), rclcpp::SignalHandlerOptions::None);
      owns_rclcpp = true;
    }
    node = std::make_shared<rclcpp::Node>(options.node_name);
    group = node->create_callback_group(rclcpp::CallbackGroupType::Reentrant);
    for (const auto& route : options.topics) {
      links.push_back(table().at(route.type)(*this, route, ros_topic_for(route)));
    }
    for (const auto& route : options.services) {
      services.push_back(service_table().at(route.type)(*this, route, ros_name_for(route)));
    }
    for (const auto& route : options.actions) {
      actions.push_back(action_table().at(route.type)(*this, route, ros_name_for(route)));
    }
    // 서비스·액션 콜백은 다른 쪽 응답을 기다리며 막힐 수 있다: 스레드 여러 개로 돌린다.
    executor = std::make_shared<rclcpp::executors::MultiThreadedExecutor>(rclcpp::ExecutorOptions(), 4);
    executor->add_node(node);
    spin_thread = std::thread([this] { executor->spin(); });
  }

  void shutdown() {
    if (context == nullptr) {
      return;
    }
    // SRF 쪽을 먼저 끊어 더 이상 ROS로 내보내지 않게 한 뒤 ROS 실행기를 멈춘다.
    stopping = true;
    for (auto& link : links) {
      if (link.srf_subscription) {
        link.srf_subscription->cancel();
      }
    }
    for (auto& service : services) {
      service.srf_service.destroy();
    }
    {
      std::vector<std::thread> running;
      {
        std::lock_guard<std::mutex> lock(workers_mutex);
        running.swap(workers);
      }
      for (auto& worker : running) {
        worker.join();
      }
    }
    if (executor) {
      executor->cancel();
    }
    if (spin_thread.joinable()) {
      spin_thread.join();
    }
    links.clear();
    actions.clear();
    services.clear();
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
  std::shared_ptr<rclcpp::Executor> executor;
  rclcpp::CallbackGroup::SharedPtr group;
  std::vector<ServiceLink> services;
  std::vector<std::shared_ptr<void>> actions;
  std::mutex workers_mutex;
  std::vector<std::thread> workers;  // ROS→SRF 액션 실행 스레드
  std::atomic<bool> stopping{false};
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

std::vector<std::string> Ros2Bridge::supported_services() {
  std::vector<std::string> names;
  for (const auto& [name, make] : Impl::service_table()) {
    (void)make;
    names.push_back(name);
  }
  return names;
}

std::vector<std::string> Ros2Bridge::supported_actions() {
  std::vector<std::string> names;
  for (const auto& [name, make] : Impl::action_table()) {
    (void)make;
    names.push_back(name);
  }
  return names;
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
