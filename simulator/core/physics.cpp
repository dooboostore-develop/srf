#include "srf/simulator/physics.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

namespace srf::simulator {

double Pose3D::yaw() const {
  const double w = q[0], x = q[1], y = q[2], z = q[3];
  return std::atan2(2.0 * (w * z + x * y), 1.0 - 2.0 * (y * y + z * z));
}

namespace {
// MuJoCo 치명 오류는 기본으로 "Press Enter" 를 띄우고 프로세스를 끝낸다 → 예외로 바꿔 시뮬레이터가 멈추지 않게
[[noreturn]] void throw_error(const char* message) { throw std::runtime_error(std::string("MuJoCo: ") + message); }
}  // namespace

Physics::Physics(double timestep) : timestep_(timestep) {
  mju_user_error = throw_error;
  spec_ = mj_makeSpec();
  if (spec_ == nullptr) throw std::runtime_error("MuJoCo: spec 을 만들지 못했다");
  spec_->option.timestep = timestep;
  spec_->compiler.degree = 0;  // 각도는 라디안 (URDF·srf 가 다 라디안이다 — 기본값 도(°)로 읽으면 관절 한계가 1/57 이 된다)
  spec_->option.integrator = mjINT_IMPLICITFAST;  // 위치 모터(높은 강성)도 안정하게
  spec_->option.cone = mjCONE_ELLIPTIC;  // 쥐기: 타원 마찰 원뿔 + 높은 impratio 가 미끄러짐을 덜 흘린다
  spec_->option.impratio = 10.0;
  spec_->option.noslip_iterations = 3;
  spec_->memory = 256u << 20;  // 접촉·제약 메모리 (물품이 많이 겹쳐도 넘치지 않게)  // 쥔 물체가 마찰 안에서 미끄러져 흘러내리지 않게 (MuJoCo 쥐기 권장)
  mjs_setString(spec_->modelname, "srf");
}

Physics::~Physics() {
  if (data_ != nullptr) mj_deleteData(data_);
  if (model_ != nullptr) mj_deleteModel(model_);
  if (spec_ != nullptr) mj_deleteSpec(spec_);
}

mjsBody* Physics::world_body() { return mjs_findBody(spec_, "world"); }

bool Physics::compile(std::string& error) {
  if (!dirty_ && model_ != nullptr) return true;
  mjModel* model = mj_compile(spec_, nullptr);
  if (model == nullptr) {
    error = mjs_getError(spec_);
    return false;
  }
  mjData* data = mj_makeData(model);
  if (model_ != nullptr) {
    // 있던 관절 (같은 이름) 의 자세·속도, 모터 명령, 시각을 새 모델로 옮긴다 — 몸을 더하고 빼도 나머지는 그대로 간다
    data->time = data_->time;
    for (int j = 0; j < model->njnt; ++j) {
      const char* name = mj_id2name(model, mjOBJ_JOINT, j);
      const int old = name != nullptr ? mj_name2id(model_, mjOBJ_JOINT, name) : -1;
      if (old < 0 || model_->jnt_type[old] != model->jnt_type[j]) continue;
      const int nq = model->jnt_type[j] == mjJNT_FREE ? 7 : model->jnt_type[j] == mjJNT_BALL ? 4 : 1;
      const int nv = model->jnt_type[j] == mjJNT_FREE ? 6 : model->jnt_type[j] == mjJNT_BALL ? 3 : 1;
      for (int k = 0; k < nq; ++k) data->qpos[model->jnt_qposadr[j] + k] = data_->qpos[model_->jnt_qposadr[old] + k];
      for (int k = 0; k < nv; ++k) data->qvel[model->jnt_dofadr[j] + k] = data_->qvel[model_->jnt_dofadr[old] + k];
    }
    for (int a = 0; a < model->nu; ++a) {
      const char* name = mj_id2name(model, mjOBJ_ACTUATOR, a);
      if (const int old = name != nullptr ? mj_name2id(model_, mjOBJ_ACTUATOR, name) : -1; old >= 0) data->ctrl[a] = data_->ctrl[old];
    }
    mj_deleteData(data_);
    mj_deleteModel(model_);
  }
  model_ = model;
  data_ = data;
  mj_forward(model_, data_);
  dirty_ = false;
  return true;
}

void Physics::step(double dt) {
  if (dirty_) {
    std::string error;
    if (!compile(error)) throw std::runtime_error("MuJoCo 컴파일: " + error);
  }
  if (model_ == nullptr) return;
  carry_ += dt;
  while (carry_ >= timestep_ * 0.5) {
    mj_step(model_, data_);
    carry_ -= timestep_;
  }
}

int Physics::body(const std::string& name) const { return model_ ? mj_name2id(model_, mjOBJ_BODY, name.c_str()) : -1; }
int Physics::joint(const std::string& name) const { return model_ ? mj_name2id(model_, mjOBJ_JOINT, name.c_str()) : -1; }
int Physics::actuator(const std::string& name) const {
  return model_ ? mj_name2id(model_, mjOBJ_ACTUATOR, name.c_str()) : -1;
}

Pose3D Physics::body_pose(int id) const {
  Pose3D pose;
  if (data_ == nullptr || id < 0 || id >= model_->nbody) return pose;
  pose.x = data_->xpos[3 * id];
  pose.y = data_->xpos[3 * id + 1];
  pose.z = data_->xpos[3 * id + 2];
  for (int k = 0; k < 4; ++k) pose.q[static_cast<std::size_t>(k)] = data_->xquat[4 * id + k];
  return pose;
}

void Physics::place(const std::string& name, const Pose3D& pose) {
  const int id = body(name);
  if (id < 0) return;
  const int joint_id = model_->body_jntadr[id];
  if (joint_id < 0 || model_->jnt_type[joint_id] != mjJNT_FREE) return;
  mjtNum* q = data_->qpos + model_->jnt_qposadr[joint_id];
  q[0] = pose.x;
  q[1] = pose.y;
  q[2] = pose.z;
  for (int k = 0; k < 4; ++k) q[3 + k] = pose.q[static_cast<std::size_t>(k)];
  mjtNum* v = data_->qvel + model_->jnt_dofadr[joint_id];
  for (int k = 0; k < 6; ++k) v[k] = 0.0;
  mj_forward(model_, data_);
}

double Physics::ray(const std::array<double, 3>& from, const std::array<double, 3>& dir,
                    const std::array<unsigned char, 6>& groups) const {
  if (model_ == nullptr) return std::numeric_limits<double>::infinity();
  int geom = -1;
  const mjtNum distance = mj_ray(model_, data_, from.data(), dir.data(), groups.data(), 1, -1, &geom);
  return distance < 0.0 ? std::numeric_limits<double>::infinity() : distance;
}

}  // namespace srf::simulator
