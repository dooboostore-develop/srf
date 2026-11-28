#pragma once

// srf 명령 공용: 인자 해석, --robot, 피어 연결, 원격 토픽 목록.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "srf/app.hpp"
#include "srf/net/topic_codec.hpp"

namespace srf::cli {

using Clock = std::chrono::steady_clock;
extern std::atomic<bool> g_stop;  // Ctrl+C

struct Args {
  std::vector<std::string> positional;
  std::map<std::string, std::string> options;
  std::set<std::string> flags;

  [[nodiscard]] std::string get(const std::string& key, const std::string& fallback = {}) const {
    const auto found = options.find(key);
    return found == options.end() ? fallback : found->second;
  }
};

Args parse(int argc, char** argv, int from);
std::string robot_address(const Args& args);  // --robot (auto = 자동 발견), 없으면 SRF_ROBOT, 없으면 127.0.0.1:9000
std::vector<std::string> split_commas(const std::string& text);
// 로봇에 붙는 Context 설정. --token(없으면 SRF_TOKEN)이 있으면 토큰 인증을 건다.
srf::Context::Options peer_options(const Args& args, const std::string& name);
bool wait_connected(srf::Context& context, const std::string& robot, double seconds = 5.0);
std::map<std::string, std::string> remote_topics(srf::Context& context);  // 토픽 → 타입 (최신으로 다시 요청)
const srf::net::TopicType* resolve(srf::Context& context, const std::string& topic);  // 원격 토픽의 코덱
std::string human_bytes(double bytes);
std::uint64_t parse_size(const std::string& text);    // "500M", "1G", "64K", "1000" → 바이트
double parse_duration(const std::string& text);       // "30", "10m", "1h", "90s" → 초

// 하위 명령 (각 파일: bag/*.cpp, topic/*.cpp)
int bag_record(const Args& args);
int bag_play(const Args& args);
int bag_info(const Args& args);
int bag_export(const Args& args);
int bag_report(const Args& args);
int topic_list(const Args& args);
int topic_hz(const Args& args);
int topic_echo(const Args& args);
int discover_command(const Args& args);

}  // namespace srf::cli
