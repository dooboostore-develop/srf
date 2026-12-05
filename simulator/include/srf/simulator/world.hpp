#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "srf/msgs.hpp"
#include "srf/simulator/physics.hpp"

namespace srf::simulator {

// 벽 상자 (반폭/반높이). yaw 로 돌릴 수 있다 (0 = 월드 축에 평행, half_x 가 yaw 방향).
struct Wall {
  double center_x = 0.0;
  double center_y = 0.0;
  double half_x = 0.0;
  double half_y = 0.0;
  double height = 0.25;  // 바닥에서 벽 윗면까지 (시각/충돌 높이)
  bool lidar_visible = true;  // false 면 라이다 레이캐스트가 지나친다 (라이다보다 낮은 턱 등: 충돌·그림에는 쓴다)
  double yaw = 0.0;           // 상자 회전 (rad, z 축)
};

class World;

class WorldObject {
 public:
  virtual ~WorldObject() = default;

  msgs::Pose2D pose;
  double radius = 0.0;    // 충돌 판정용 원 반지름 (0이면 충돌하지 않는다)
  double height = 0.0;    // 바닥에서 윗면까지 (센서 높이보다 낮으면 센서가 못 본다)
  double z = 0.0;         // 바닥 기준 아래면 높이 (들었을 때만 변한다)
  double mass = 1.0;
  double friction = 0.3;
  bool is_static = false;  // 월드 지형: 움직이지 않는다
  bool movable = false;    // 월드 물리가 움직인다 (로봇은 false: 스스로 움직인다)
  bool graspable = false;  // 매니퓰레이터가 집을 수 있는 물체
  bool held = false;       // 로봇 그리퍼가 들고 있다 (충돌/벽 밀림 제외)
  bool on_robot = false;   // 로봇 상판에 실려 로봇과 함께 움직인다
  std::pair<double, double> velocity{0.0, 0.0};
  // 화면 표시 힌트. sides가 0이면 스냅샷에 넣지 않는다.
  int sides = 32;
  std::array<double, 3> color{0.75, 0.78, 0.84};
  World* world = nullptr;
  // 3D 물리 (World::enable_physics) 의 몸 이름. 비어 있으면 물리가 없는 물체다.
  //   물리가 있으면 step 마다 sync() 가 몸 자세를 pose·z·orientation 으로 옮긴다
  std::string body;
  std::array<double, 4> orientation{1.0, 0.0, 0.0, 0.0};  // 3D 자세 쿼터니언 (w, x, y, z)

  // 물리 몸 자세 → pose (x, y, yaw) · z (몸 원점 높이) · orientation. 물체마다 원점 뜻이 다르면 덮어쓴다
  virtual void sync(const Physics& physics);

  virtual void tick(double time, double dt) {
    (void)time;
    (void)dt;
  }

  [[nodiscard]] virtual std::string kind() const { return "object"; }
};

// 월드: 벽과 객체를 들고, 레이/원 충돌을 푼다. srf 토픽과 무관하다.
class World {
 public:
  explicit World(double gravity = 9.81, double ground_friction = 0.3);
  virtual ~World() = default;

  World(const World&) = delete;
  World& operator=(const World&) = delete;

  // 3D 물리를 켠다 (바닥 평면을 넣는다). 켠 뒤 add_wall 은 물리에도 고정 상자를 넣는다.
  //   켠 월드의 step: 물체 tick (모터 명령) → 물리 진행 → 물체 sync. 2D 원 충돌(resolve_*)은 쓰지 않는다
  Physics& enable_physics(double timestep = 0.002);
  [[nodiscard]] Physics* physics() { return physics_.get(); }
  [[nodiscard]] const Physics* physics() const { return physics_.get(); }

  void add_wall(const Wall& wall);
  void truncate_walls(std::size_t count) { if (walls_.size() > count) walls_.resize(count); }  // 앞에서 count 개만 남긴다 (움직이는 장애물을 다시 놓을 때)
  WorldObject* add(std::unique_ptr<WorldObject> object, std::optional<msgs::Pose2D> pose = std::nullopt);

  void step(double dt);
  // step 끝 (물체 sync 뒤) 에 부른다 — 월드가 물리 결과로 자기 상태를 고칠 때 (접촉 집계 등)
  virtual void after_step() {}

  [[nodiscard]] double time() const { return time_; }
  [[nodiscard]] double gravity() const { return gravity_; }
  [[nodiscard]] double ground_friction() const { return ground_friction_; }
  [[nodiscard]] const std::vector<Wall>& walls() const { return walls_; }
  [[nodiscard]] const std::vector<std::unique_ptr<WorldObject>>& objects() const { return objects_; }
  [[nodiscard]] std::vector<std::unique_ptr<WorldObject>>& objects() { return objects_; }

  [[nodiscard]] double ray_distance(double x, double y, double angle, double height = 0.0) const;
  void ray_distances(double x, double y, const std::vector<double>& angles, double height,
                     std::vector<float>& out) const;
  [[nodiscard]] std::pair<double, double> push_out(double x, double y, double radius) const;

 private:
  void add_wall_body(const Wall& wall);
  void resolve_objects(double dt);
  void resolve_walls();
  double friction_with_ground(const WorldObject& object) const;

  double gravity_;
  double ground_friction_;
  double time_ = 0.0;
  std::vector<Wall> walls_;
  std::vector<std::unique_ptr<WorldObject>> objects_;
  std::unique_ptr<Physics> physics_;
};

// 원과 상자/원의 충돌. (도형에서 원 쪽 단위 법선 nx, ny, 깊이)
struct Push {
  double nx = 0.0;
  double ny = 0.0;
  double depth = 0.0;
};

[[nodiscard]] std::optional<Push> circle_vs_box(const Wall& box, double x, double y, double radius);
[[nodiscard]] std::optional<Push> circle_vs_circle(double cx, double cy, double cr, double x, double y, double radius);
[[nodiscard]] double ray_hit_box(const Wall& box, double x, double y, double dx, double dy);
[[nodiscard]] double ray_hit_circle(double cx, double cy, double radius, double x, double y, double dx, double dy);

}  // namespace srf::simulator
