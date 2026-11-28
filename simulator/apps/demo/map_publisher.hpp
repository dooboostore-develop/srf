#pragma once

#include <string>
#include <vector>

#include "srf/node.hpp"
#include "srf/simulator/world.hpp"
#include "srf/tf/tf_ros.hpp"

namespace srf::simulator {

// MazeWorld의 벽을 nav_msgs/OccupancyGrid로 만들어 map 토픽(latch)에 낸다.
// 데모에서는 SLAM 대신 지도를 미리 알고 있다고 보고 map -> odom 정적 TF도 낸다.
class MapPublisher final : public srf::Node {
 public:
  MapPublisher(srf::Context& context, const std::vector<srf::simulator::Wall>& walls, std::string name = "MapPublisher");

 private:
  void publish_map(const std::vector<srf::simulator::Wall>& walls);

  srf::StaticTransformBroadcaster static_tf_;
};

}  // namespace srf::simulator
