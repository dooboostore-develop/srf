// srf bag(MCAP, SRF 인코딩) → ROS 2 bag(rosbag2, MCAP, CDR). 만든 폴더는 `ros2 bag play/info` 로 그대로 쓴다.
//   srf_bag_to_ros2 run1.mcap [run1_1.mcap ...] -o out_bag [--topics scan,odom]     # ROS 2 bag 폴더로 변환
//   srf_bag_to_ros2 run1.mcap --play [--rate 2] [--loop] [--topics scan,odom]       # 변환 없이 ROS 2 토픽으로 바로 재생
// 브리지가 잇는 타입(ros2_bridge.cpp 의 table)만 바꾼다. 나머지(Image 등)는 건너뛰고 개수를 알린다.
#include <rclcpp/node.hpp>
#include <rclcpp/publisher.hpp>
#include <rclcpp/qos.hpp>
#include <rclcpp/rclcpp.hpp>
#include <rclcpp/serialization.hpp>
#include <rclcpp/serialized_message.hpp>
#include <rclcpp/time.hpp>
#include <rosbag2_cpp/writer.hpp>
#include <rosbag2_storage/storage_options.hpp>
#include <rosbag2_storage/topic_metadata.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "convert.hpp"
#include "srf/bag/mcap.hpp"
#include "srf/net/topic_codec.hpp"

namespace {

struct Converter {
  std::string ros_type;  // 예: "sensor_msgs/msg/LaserScan"
  std::function<std::shared_ptr<rclcpp::SerializedMessage>(const void*)> to_cdr;
  // 재생용: 이 토픽의 publisher 를 만들고, SRF 메시지를 받아 변환해 발행하는 함수를 돌려준다
  std::function<std::function<void(const void*)>(rclcpp::Node&, const std::string&, const rclcpp::QoS&)> make_publisher;
};

// SRF 타입 S → ROS 타입 R 한 줄 (ros2_bridge.cpp 의 entry<S, R>() 와 같은 짝)
template <class S, class R>
std::pair<std::string, Converter> entry() {
  return {std::string(srf::msgs::message_type_name<S>()),
          Converter{rosidl_generator_traits::name<R>(), [](const void* message) {
                      R out;
                      srf::ros2::detail::convert(*static_cast<const S*>(message), out);
                      auto cdr = std::make_shared<rclcpp::SerializedMessage>();
                      rclcpp::Serialization<R>().serialize_message(&out, cdr.get());
                      return cdr;
                    },
                    [](rclcpp::Node& node, const std::string& topic, const rclcpp::QoS& qos) {
                      auto publisher = node.create_publisher<R>(topic, qos);
                      return std::function<void(const void*)>([publisher](const void* message) {
                        R out;
                        srf::ros2::detail::convert(*static_cast<const S*>(message), out);
                        publisher->publish(out);
                      });
                    }}};
}

const std::map<std::string, Converter>& table() {
  using namespace srf;
  static const std::map<std::string, Converter> types{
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

rclcpp::QoS qos_of(const srf::bag::Channel& channel) {
  rclcpp::QoS qos(10);
  const auto durability = channel.metadata.find("srf.qos.durability");
  if (durability != channel.metadata.end() && durability->second == "transient_local") {
    qos.transient_local();  // map · tf_static 처럼 늦게 붙은 쪽도 받아야 하는 토픽
  }
  return qos;
}

// 변환 없이 ROS 2 토픽으로 바로 재생한다 (원래 시각 간격 ÷ rate). 메모리에 다 올리지 않고 읽으면서 낸다.
int play_to_ros2(const std::vector<std::string>& inputs, const std::set<std::string>& filter, double rate, bool loop,
                 int argc, char** argv) {
  rclcpp::init(argc, argv);
  auto node = std::make_shared<rclcpp::Node>("srf_bag_play");
  std::map<std::string, std::function<void(const void*)>> publishers;
  std::uint64_t played = 0;
  do {
    std::uint64_t first = 0;
    bool have_first = false;
    const auto started = std::chrono::steady_clock::now();
    for (const auto& path : inputs) {
      srf::bag::Reader reader(path);
      srf::bag::Message message;
      while (rclcpp::ok() && reader.next(message)) {
        const auto& channel = *message.channel;
        if (!filter.empty() && filter.count(channel.topic) == 0) continue;
        const auto found = table().find(channel.type);
        const auto* codec = srf::net::find_topic_type(channel.type);
        if (found == table().end() || codec == nullptr || channel.message_encoding != "srf") continue;
        const auto decoded = codec->decode(message.data.data(), message.data.size());
        if (!decoded) continue;
        if (!have_first) {
          first = message.log_time;
          have_first = true;
        }
        std::this_thread::sleep_until(
            started + std::chrono::nanoseconds(static_cast<std::int64_t>(static_cast<double>(message.log_time - first) / rate)));
        auto& publish = publishers[channel.topic];
        if (!publish) publish = found->second.make_publisher(*node, "/" + channel.topic, qos_of(channel));
        publish(decoded.get());
        ++played;
      }
    }
  } while (loop && rclcpp::ok());
  std::printf("%llu 개 메시지를 %zu 토픽으로 재생했다\n", static_cast<unsigned long long>(played), publishers.size());
  rclcpp::shutdown();
  return played > 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> inputs;
  std::string output;
  std::set<std::string> filter;
  bool play = false, loop = false;
  double rate = 1.0;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--play") {
      play = true;
    } else if (arg == "--loop") {
      loop = true;
    } else if (arg == "--rate" && i + 1 < argc) {
      rate = std::atof(argv[++i]);
    } else if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
      output = argv[++i];
    } else if (arg == "--topics" && i + 1 < argc) {
      std::string list = argv[++i];
      for (std::size_t from = 0; from <= list.size();) {
        const auto comma = list.find(',', from);
        const auto end = comma == std::string::npos ? list.size() : comma;
        if (end > from) filter.insert(list.substr(from, end - from));
        from = end + 1;
      }
    } else {
      inputs.push_back(arg);
    }
  }
  if (inputs.empty() || (output.empty() && !play) || !(rate > 0.0)) {
    std::fprintf(stderr,
                 "usage: srf_bag_to_ros2 FILE.mcap... -o OUT_BAG_DIR [--topics a,b]\n"
                 "       srf_bag_to_ros2 FILE.mcap... --play [--rate R] [--loop] [--topics a,b]\n");
    return 2;
  }
  if (play) return play_to_ros2(inputs, filter, rate, loop, argc, argv);

  rosbag2_cpp::Writer writer;
  rosbag2_storage::StorageOptions storage;
  storage.uri = output;  // 이미 있으면 rosbag2 가 거부한다 (덮어쓰지 않는다)
  storage.storage_id = "mcap";
  writer.open(storage);

  std::set<std::string> created;
  std::map<std::string, std::uint64_t> skipped;  // SRF 타입 → 건너뛴 수
  std::uint64_t written = 0;
  for (const auto& path : inputs) {
    srf::bag::Reader reader(path);
    srf::bag::Message message;
    while (reader.next(message)) {
      const auto& channel = *message.channel;
      if (!filter.empty() && filter.count(channel.topic) == 0) continue;
      const auto found = table().find(channel.type);
      const auto* codec = srf::net::find_topic_type(channel.type);
      if (found == table().end() || codec == nullptr || channel.message_encoding != "srf") {
        ++skipped[channel.type];
        continue;
      }
      const auto decoded = codec->decode(message.data.data(), message.data.size());
      if (!decoded) {
        ++skipped[channel.type];
        continue;
      }
      const std::string topic = "/" + channel.topic;  // 브리지 기본 이름 (네임스페이스 없음)
      if (created.insert(topic).second) {
        rosbag2_storage::TopicMetadata meta;
        meta.name = topic;
        meta.type = found->second.ros_type;
        meta.serialization_format = "cdr";
        const auto durability = channel.metadata.find("srf.qos.durability");
        rclcpp::QoS qos(10);
        if (durability != channel.metadata.end() && durability->second == "transient_local") {
          qos.transient_local();  // map · tf_static 처럼 늦게 붙은 쪽도 받아야 하는 토픽
        }
        meta.offered_qos_profiles = {qos};
        writer.create_topic(meta);
      }
      writer.write(found->second.to_cdr(decoded.get()), topic, found->second.ros_type,
                   rclcpp::Time(static_cast<int64_t>(message.log_time), RCL_SYSTEM_TIME));
      ++written;
    }
  }
  writer.close();

  std::printf("%llu 개 메시지 → %s (%zu 토픽)\n", static_cast<unsigned long long>(written), output.c_str(), created.size());
  for (const auto& [type, count] : skipped) {
    std::printf("  건너뜀 %s: %llu (브리지가 잇지 않는 타입)\n", type.c_str(), static_cast<unsigned long long>(count));
  }
  return written > 0 ? 0 : 1;
}
