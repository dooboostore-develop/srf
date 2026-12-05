#pragma once

#include <array>
#include <string>

#include <mujoco/mujoco.h>

namespace srf::simulator {

// 3D 자세 (월드): 위치 + 쿼터니언 (w, x, y, z)
struct Pose3D {
  double x = 0.0, y = 0.0, z = 0.0;
  std::array<double, 4> q{1.0, 0.0, 0.0, 0.0};
  [[nodiscard]] double yaw() const;
};

// 충돌 형상 묶음 (geom group). 라이다·카메라가 고를 때 쓴다.
enum PhysicsGroup : int {
  kEnvironmentGroup = 0,  // 바닥·벽·물체
  kRobotGroup = 1,        // 로봇 몸 (라이다가 자기 몸을 보지 않게)
  kLowGroup = 2,          // 라이다보다 낮아 라이다가 지나치는 것 (회수통 입구 턱 등 lidar_visible=false 벽)
};
// 충돌 짝: 로봇끼리는 부딪히지 않는다 (자기 충돌은 팔 계획이 피한다). 로봇 ↔ 환경, 환경 ↔ 환경은 부딪힌다.
constexpr int kRobotContype = 2, kRobotConaffinity = 1;
constexpr int kEnvironmentContype = 1, kEnvironmentConaffinity = 3;

// MuJoCo 강체 물리 (접촉·마찰·관절·모터). 모델은 MuJoCo 의 mjSpec 으로 짓는다:
//   로봇·물체·벽이 각자 spec() 에 자기 몸을 붙이고 (mjs_* API), 다음 step 전에 컴파일된다.
//   몸을 더하거나 빼면 다시 컴파일하고, 이미 있던 관절(이름이 같은)의 자세·속도·모터 명령을 옮긴다.
class Physics {
 public:
  explicit Physics(double timestep = 0.002);
  ~Physics();
  Physics(const Physics&) = delete;
  Physics& operator=(const Physics&) = delete;

  [[nodiscard]] mjSpec* spec() { return spec_; }
  [[nodiscard]] mjsBody* world_body();
  void changed() { dirty_ = true; }  // spec 을 고쳤다 → 다음 step 전에 다시 컴파일
  bool compile(std::string& error);  // 바뀐 것이 있으면 지금 컴파일 (실패하면 error, 모델은 그대로)

  void step(double dt);  // timestep 단위로 나눠 dt 만큼 진행

  [[nodiscard]] const mjModel* model() const { return model_; }
  [[nodiscard]] mjData* data() { return data_; }
  [[nodiscard]] const mjData* data() const { return data_; }

  [[nodiscard]] int body(const std::string& name) const;  // 이름 → id (없으면 -1)
  [[nodiscard]] int joint(const std::string& name) const;
  [[nodiscard]] int actuator(const std::string& name) const;
  [[nodiscard]] Pose3D body_pose(int id) const;
  // freejoint 로 떠 있는 몸을 그 자세에 놓는다 (속도 0) — 장면 편집
  void place(const std::string& body, const Pose3D& pose);
  // 광선: from 에서 dir 쪽 첫 형상까지 거리 (없으면 +inf). groups[i] = 1 이면 그 group 을 본다
  [[nodiscard]] double ray(const std::array<double, 3>& from, const std::array<double, 3>& dir,
                           const std::array<unsigned char, 6>& groups) const;

 private:
  mjSpec* spec_ = nullptr;
  mjModel* model_ = nullptr;
  mjData* data_ = nullptr;
  double timestep_;
  double carry_ = 0.0;  // dt 가 timestep 으로 나눠떨어지지 않은 나머지
  bool dirty_ = true;
};

}  // namespace srf::simulator
