#pragma once

// SRF 메시지 ↔ ROS 2 메시지 필드 변환. 양방향 모두 convert(from, to) 한 이름으로 둔다.
// 템플릿(vector)이 원소 변환을 찾을 수 있도록 원소 변환을 먼저 선언하고 템플릿을 그 뒤에 둔다.

#include <cmath>
#include <cstdint>
#include <type_traits>
#include <vector>

#include <builtin_interfaces/msg/time.hpp>
#include <geometry_msgs/msg/pose_stamped.hpp>
#include <geometry_msgs/msg/pose_with_covariance_stamped.hpp>
#include <geometry_msgs/msg/transform_stamped.hpp>
#include <geometry_msgs/msg/twist.hpp>
#include <nav_msgs/msg/occupancy_grid.hpp>
#include <nav_msgs/msg/odometry.hpp>
#include <nav_msgs/msg/path.hpp>
#include <sensor_msgs/msg/imu.hpp>
#include <sensor_msgs/msg/joint_state.hpp>
#include <sensor_msgs/msg/laser_scan.hpp>
#include <std_msgs/msg/bool.hpp>
#include <std_msgs/msg/header.hpp>
#include <std_msgs/msg/string.hpp>
#include <std_srvs/srv/set_bool.hpp>
#include <std_srvs/srv/trigger.hpp>
#ifdef SRF_ROS2_HAS_NAV2
#include <nav2_msgs/action/navigate_to_pose.hpp>
#include "srf/msgs/nav2_msgs.hpp"
#endif
#include <tf2_msgs/msg/tf_message.hpp>

#include "srf/msgs.hpp"

namespace srf::ros2::detail {

namespace rm = ::geometry_msgs::msg;

// ---- 시간: SRF는 double 초, ROS 2는 {sec, nanosec} ----
inline builtin_interfaces::msg::Time to_ros_time(double seconds) {
  builtin_interfaces::msg::Time time;
  const double whole = std::floor(seconds);
  auto nanosec = static_cast<std::int64_t>(std::llround((seconds - whole) * 1e9));
  auto sec = static_cast<std::int64_t>(whole);
  if (nanosec >= 1000000000) {
    nanosec -= 1000000000;
    ++sec;
  }
  time.sec = static_cast<std::int32_t>(sec);
  time.nanosec = static_cast<std::uint32_t>(nanosec);
  return time;
}

inline double from_ros_time(const builtin_interfaces::msg::Time& time) {
  return static_cast<double>(time.sec) + static_cast<double>(time.nanosec) * 1e-9;
}

// ---- 원소 변환 선언 (정의는 아래) ----
void convert(const msgs::Header& in, std_msgs::msg::Header& out);
void convert(const std_msgs::msg::Header& in, msgs::Header& out);
void convert(const msgs::Vector3& in, rm::Vector3& out);
void convert(const rm::Vector3& in, msgs::Vector3& out);
void convert(const msgs::Point& in, rm::Point& out);
void convert(const rm::Point& in, msgs::Point& out);
void convert(const msgs::Quaternion& in, rm::Quaternion& out);
void convert(const rm::Quaternion& in, msgs::Quaternion& out);
void convert(const msgs::Pose& in, rm::Pose& out);
void convert(const rm::Pose& in, msgs::Pose& out);
void convert(const msgs::Twist& in, rm::Twist& out);
void convert(const rm::Twist& in, msgs::Twist& out);
void convert(const msgs::TransformStamped& in, rm::TransformStamped& out);
void convert(const rm::TransformStamped& in, msgs::TransformStamped& out);
void convert(const msgs::PoseStamped& in, rm::PoseStamped& out);
void convert(const rm::PoseStamped& in, msgs::PoseStamped& out);

// 같은 타입(숫자, 문자열, 고정 배열)은 그대로 복사한다.
template <class T>
void convert(const T& in, T& out) {
  out = in;
}

// 원소 타입이 다른 vector는 원소마다 변환한다 (같은 타입은 위 복사가 맡는다).
template <class A, class B>
  requires(!std::is_same_v<A, B>)
void convert(const std::vector<A>& in, std::vector<B>& out) {
  out.resize(in.size());
  for (std::size_t i = 0; i < in.size(); ++i) {
    convert(in[i], out[i]);
  }
}

// ---- 정의 ----
inline void convert(const msgs::Header& in, std_msgs::msg::Header& out) {
  out.stamp = to_ros_time(in.stamp);
  out.frame_id = in.frame_id;
}
inline void convert(const std_msgs::msg::Header& in, msgs::Header& out) {
  out.stamp = from_ros_time(in.stamp);
  out.frame_id = in.frame_id;
}
inline void convert(const msgs::Vector3& in, rm::Vector3& out) {
  out.x = in.x;
  out.y = in.y;
  out.z = in.z;
}
inline void convert(const rm::Vector3& in, msgs::Vector3& out) { out = {in.x, in.y, in.z}; }
inline void convert(const msgs::Point& in, rm::Point& out) {
  out.x = in.x;
  out.y = in.y;
  out.z = in.z;
}
inline void convert(const rm::Point& in, msgs::Point& out) { out = {in.x, in.y, in.z}; }
inline void convert(const msgs::Quaternion& in, rm::Quaternion& out) {
  out.x = in.x;
  out.y = in.y;
  out.z = in.z;
  out.w = in.w;
}
inline void convert(const rm::Quaternion& in, msgs::Quaternion& out) { out = {in.x, in.y, in.z, in.w}; }
inline void convert(const msgs::Pose& in, rm::Pose& out) {
  convert(in.position, out.position);
  convert(in.orientation, out.orientation);
}
inline void convert(const rm::Pose& in, msgs::Pose& out) {
  convert(in.position, out.position);
  convert(in.orientation, out.orientation);
}
inline void convert(const msgs::Twist& in, rm::Twist& out) {
  convert(in.linear, out.linear);
  convert(in.angular, out.angular);
}
inline void convert(const rm::Twist& in, msgs::Twist& out) {
  convert(in.linear, out.linear);
  convert(in.angular, out.angular);
}
inline void convert(const msgs::TransformStamped& in, rm::TransformStamped& out) {
  convert(in.header, out.header);
  out.child_frame_id = in.child_frame_id;
  convert(in.transform.translation, out.transform.translation);
  convert(in.transform.rotation, out.transform.rotation);
}
inline void convert(const rm::TransformStamped& in, msgs::TransformStamped& out) {
  convert(in.header, out.header);
  out.child_frame_id = in.child_frame_id;
  convert(in.transform.translation, out.transform.translation);
  convert(in.transform.rotation, out.transform.rotation);
}
inline void convert(const msgs::PoseStamped& in, rm::PoseStamped& out) {
  convert(in.header, out.header);
  convert(in.pose, out.pose);
}
inline void convert(const rm::PoseStamped& in, msgs::PoseStamped& out) {
  convert(in.header, out.header);
  convert(in.pose, out.pose);
}

// ---- 토픽 메시지 ----
inline void convert(const msgs::TFMessage& in, tf2_msgs::msg::TFMessage& out) { convert(in.transforms, out.transforms); }
inline void convert(const tf2_msgs::msg::TFMessage& in, msgs::TFMessage& out) { convert(in.transforms, out.transforms); }

inline void convert(const msgs::LaserScan& in, sensor_msgs::msg::LaserScan& out) {
  convert(in.header, out.header);
  out.angle_min = static_cast<float>(in.angle_min);
  out.angle_max = static_cast<float>(in.angle_max);
  out.angle_increment = static_cast<float>(in.angle_increment);
  out.range_min = static_cast<float>(in.range_min);
  out.range_max = static_cast<float>(in.range_max);
  out.ranges = in.ranges;
  out.intensities = in.intensities;
}
inline void convert(const sensor_msgs::msg::LaserScan& in, msgs::LaserScan& out) {
  convert(in.header, out.header);
  out.angle_min = in.angle_min;
  out.angle_max = in.angle_max;
  out.angle_increment = in.angle_increment;
  out.range_min = in.range_min;
  out.range_max = in.range_max;
  out.ranges = in.ranges;
  out.intensities = in.intensities;
}

inline void convert(const msgs::Odometry& in, nav_msgs::msg::Odometry& out) {
  convert(in.header, out.header);
  out.child_frame_id = in.child_frame_id;
  convert(in.pose.pose, out.pose.pose);
  out.pose.covariance = in.pose.covariance;
  convert(in.twist.twist, out.twist.twist);
  out.twist.covariance = in.twist.covariance;
}
inline void convert(const nav_msgs::msg::Odometry& in, msgs::Odometry& out) {
  convert(in.header, out.header);
  out.child_frame_id = in.child_frame_id;
  convert(in.pose.pose, out.pose.pose);
  out.pose.covariance = in.pose.covariance;
  convert(in.twist.twist, out.twist.twist);
  out.twist.covariance = in.twist.covariance;
}

inline void convert(const msgs::Imu& in, sensor_msgs::msg::Imu& out) {
  convert(in.header, out.header);
  convert(in.orientation, out.orientation);
  out.orientation_covariance = in.orientation_covariance;
  convert(in.angular_velocity, out.angular_velocity);
  out.angular_velocity_covariance = in.angular_velocity_covariance;
  convert(in.linear_acceleration, out.linear_acceleration);
  out.linear_acceleration_covariance = in.linear_acceleration_covariance;
}
inline void convert(const sensor_msgs::msg::Imu& in, msgs::Imu& out) {
  convert(in.header, out.header);
  convert(in.orientation, out.orientation);
  out.orientation_covariance = in.orientation_covariance;
  convert(in.angular_velocity, out.angular_velocity);
  out.angular_velocity_covariance = in.angular_velocity_covariance;
  convert(in.linear_acceleration, out.linear_acceleration);
  out.linear_acceleration_covariance = in.linear_acceleration_covariance;
}

inline void convert(const msgs::JointState& in, sensor_msgs::msg::JointState& out) {
  convert(in.header, out.header);
  out.name = in.name;
  out.position = in.position;
  out.velocity = in.velocity;
  out.effort = in.effort;
}
inline void convert(const sensor_msgs::msg::JointState& in, msgs::JointState& out) {
  convert(in.header, out.header);
  out.name = in.name;
  out.position = in.position;
  out.velocity = in.velocity;
  out.effort = in.effort;
}

inline void convert(const msgs::OccupancyGrid& in, nav_msgs::msg::OccupancyGrid& out) {
  convert(in.header, out.header);
  out.info.map_load_time = to_ros_time(in.info.map_load_time);
  out.info.resolution = static_cast<float>(in.info.resolution);
  out.info.width = in.info.width;
  out.info.height = in.info.height;
  convert(in.info.origin, out.info.origin);
  out.data = in.data;
}
inline void convert(const nav_msgs::msg::OccupancyGrid& in, msgs::OccupancyGrid& out) {
  convert(in.header, out.header);
  out.info.map_load_time = from_ros_time(in.info.map_load_time);
  out.info.resolution = in.info.resolution;
  out.info.width = in.info.width;
  out.info.height = in.info.height;
  convert(in.info.origin, out.info.origin);
  out.data = in.data;
}

inline void convert(const msgs::Path& in, nav_msgs::msg::Path& out) {
  convert(in.header, out.header);
  convert(in.poses, out.poses);
}
inline void convert(const nav_msgs::msg::Path& in, msgs::Path& out) {
  convert(in.header, out.header);
  convert(in.poses, out.poses);
}

inline void convert(const msgs::PoseWithCovarianceStamped& in, rm::PoseWithCovarianceStamped& out) {
  convert(in.header, out.header);
  convert(in.pose.pose, out.pose.pose);
  out.pose.covariance = in.pose.covariance;
}
inline void convert(const rm::PoseWithCovarianceStamped& in, msgs::PoseWithCovarianceStamped& out) {
  convert(in.header, out.header);
  convert(in.pose.pose, out.pose.pose);
  out.pose.covariance = in.pose.covariance;
}

inline void convert(const msgs::String& in, std_msgs::msg::String& out) { out.data = in.data; }
inline void convert(const std_msgs::msg::String& in, msgs::String& out) { out.data = in.data; }
inline void convert(const msgs::Bool& in, std_msgs::msg::Bool& out) { out.data = in.data; }
inline void convert(const std_msgs::msg::Bool& in, msgs::Bool& out) { out.data = in.data; }

// ---- 서비스 ----
inline void convert(const std_srvs::srv::SetBool::Request& in, msgs::SetBoolRequest& out) { out.data = in.data; }
inline void convert(const msgs::SetBoolRequest& in, std_srvs::srv::SetBool::Request& out) { out.data = in.data; }
inline void convert(const msgs::SetBoolResponse& in, std_srvs::srv::SetBool::Response& out) {
  out.success = in.success;
  out.message = in.message;
}
inline void convert(const std_srvs::srv::SetBool::Response& in, msgs::SetBoolResponse& out) {
  out.success = in.success;
  out.message = in.message;
}
inline void convert(const std_srvs::srv::Trigger::Request&, msgs::TriggerRequest&) {}
inline void convert(const msgs::TriggerRequest&, std_srvs::srv::Trigger::Request&) {}
inline void convert(const msgs::TriggerResponse& in, std_srvs::srv::Trigger::Response& out) {
  out.success = in.success;
  out.message = in.message;
}
inline void convert(const std_srvs::srv::Trigger::Response& in, msgs::TriggerResponse& out) {
  out.success = in.success;
  out.message = in.message;
}

#ifdef SRF_ROS2_HAS_NAV2
// ---- nav2_msgs/NavigateToPose ----
using NavigateToPose = nav2_msgs::action::NavigateToPose;

inline builtin_interfaces::msg::Duration to_ros_duration(double seconds) {
  const auto time = to_ros_time(seconds);
  builtin_interfaces::msg::Duration duration;
  duration.sec = time.sec;
  duration.nanosec = time.nanosec;
  return duration;
}
inline double from_ros_duration(const builtin_interfaces::msg::Duration& d) {
  return static_cast<double>(d.sec) + static_cast<double>(d.nanosec) * 1e-9;
}

inline void convert(const NavigateToPose::Goal& in, msgs::nav2::NavigateToPoseGoal& out) {
  convert(in.pose, out.pose);
  out.behavior_tree = in.behavior_tree;
}
inline void convert(const msgs::nav2::NavigateToPoseGoal& in, NavigateToPose::Goal& out) {
  convert(in.pose, out.pose);
  out.behavior_tree = in.behavior_tree;
}
inline void convert(const msgs::nav2::NavigateToPoseFeedback& in, NavigateToPose::Feedback& out) {
  convert(in.current_pose, out.current_pose);
  out.navigation_time = to_ros_duration(in.navigation_time);
  out.number_of_recoveries = static_cast<decltype(out.number_of_recoveries)>(in.number_of_recoveries);
  out.distance_remaining = static_cast<float>(in.distance_remaining);
}
inline void convert(const NavigateToPose::Feedback& in, msgs::nav2::NavigateToPoseFeedback& out) {
  convert(in.current_pose, out.current_pose);
  out.navigation_time = from_ros_duration(in.navigation_time);
  out.number_of_recoveries = in.number_of_recoveries;
  out.distance_remaining = in.distance_remaining;
}
inline void convert(const msgs::nav2::NavigateToPoseResult& in, NavigateToPose::Result& out) {
  out.error_code = static_cast<decltype(out.error_code)>(in.error_code);
  out.error_msg = in.error_msg;
}
inline void convert(const NavigateToPose::Result& in, msgs::nav2::NavigateToPoseResult& out) {
  out.error_code = in.error_code;
  out.error_msg = in.error_msg;
}
#endif

}  // namespace srf::ros2::detail
