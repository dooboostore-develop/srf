#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "srf/app.hpp"
#include "srf/bag/mcap.hpp"
#include "srf/bag/player.hpp"
#include "srf/bag/recorder.hpp"
#include "srf/time/time.hpp"
#include "test_framework.hpp"

namespace {

std::string temp_path(const std::string& name) {
  return (std::filesystem::temp_directory_path() / ("srf_bag_test_" + name)).string();
}

// 생성 중에 latched map을 내고, 타이머 대신 직접 scan을 10번 낸다.
struct SensorNode : srf::Node {
  explicit SensorNode(srf::Context& context) : Node(context, "sensor") {
    srf::msgs::OccupancyGrid map;
    map.header = {0.5, "map"};
    map.info.width = 2;
    map.info.height = 1;
    map.data = {0, 100};
    publish("map", map, srf::QOS_LATCHED);
  }
};

}  // namespace

SRF_TEST(bag_mcap_roundtrip) {
  const std::string path = temp_path("roundtrip.mcap");
  {
    srf::bag::Writer writer(path);
    const auto a = writer.add_channel("scan", "sensor_msgs/LaserScan", {{"k", "v"}});
    const auto b = writer.add_channel("odom", "nav_msgs/Odometry", {});
    const std::uint8_t one[] = {1, 2, 3};
    const std::uint8_t two[] = {9};
    writer.write(a, 100, 100, one, sizeof(one));
    writer.write(b, 200, 200, two, sizeof(two));
    writer.write(a, 300, 300, one, sizeof(one));
    CHECK_EQ(3u, writer.message_count());
  }
  srf::bag::Reader reader(path);
  srf::bag::Message message;
  std::vector<std::string> topics;
  std::vector<std::uint64_t> times;
  while (reader.next(message)) {
    topics.push_back(message.channel->topic);
    times.push_back(message.log_time);
  }
  CHECK_EQ(3u, topics.size());
  CHECK_EQ(std::string("scan"), topics[0]);
  CHECK_EQ(std::string("odom"), topics[1]);
  CHECK_EQ(300u, times[2]);
  CHECK_EQ(std::string("sensor_msgs/LaserScan"), reader.channels().at(0).type);
  CHECK_EQ(std::string("v"), reader.channels().at(0).metadata.at("k"));
  std::filesystem::remove(path);
}

SRF_TEST(bag_record_then_play_in_process) {
  const std::string path = temp_path("record_play.mcap");
  {
    srf::bag::RecorderOptions options;
    options.path = path;
    options.topics = {"scan", "map"};  // parameter_events 등은 빼고 센다
    options.quiet = true;
    auto recorder = std::make_unique<srf::bag::Recorder>(options);
    auto* recorder_ptr = recorder.get();
    srf::App app(
        [](srf::Context& context) {
          std::vector<std::unique_ptr<srf::Node>> nodes;
          nodes.push_back(std::make_unique<SensorNode>(context));
          return nodes;
        },
        {}, srf::extensions(std::move(recorder)));
    for (int i = 0; i < 10; ++i) {
      srf::msgs::LaserScan scan;
      scan.header = {1.0 + i, "base_scan"};
      scan.ranges = {static_cast<float>(i)};
      app.context().topics().publish("scan", scan, srf::QOS_SENSOR_DATA);
    }
    app.shutdown();
    CHECK_EQ(11u, recorder_ptr->stats().recorded);  // map + scan 10
    CHECK_EQ(0u, recorder_ptr->stats().dropped);
  }

  std::vector<float> ranges;
  std::vector<std::string> late_maps;
  srf::bag::PlayerOptions options;
  options.path = path;
  options.as_fast_as_possible = true;
  options.quiet = true;
  auto player = std::make_unique<srf::bag::Player>(options);
  auto* player_ptr = player.get();
  srf::App app(
      [&](srf::Context& context) {
        std::vector<std::unique_ptr<srf::Node>> nodes;
        auto node = std::make_unique<srf::Node>(context, "listener");
        node->subscribe<srf::msgs::LaserScan>(
            "scan", [&](const srf::msgs::LaserScan& scan) { ranges.push_back(scan.ranges.at(0)); }, srf::QOS_KEEP_ALL);
        nodes.push_back(std::move(node));
        return nodes;
      },
      {}, srf::extensions(std::move(player)));
  CHECK(player_ptr->wait_finished(5.0));
  CHECK_EQ(10u, ranges.size());
  for (std::size_t i = 0; i < ranges.size(); ++i) {
    CHECK_NEAR(static_cast<double>(i), ranges[i], 1e-6);  // 순서 그대로
  }
  // 재생된 map은 원래 QoS(latched)로 발행되어, 재생이 끝난 뒤 구독해도 받는다.
  app.context().topics().subscribe<srf::msgs::OccupancyGrid>(
      "map", [&](const srf::msgs::OccupancyGrid& map) { late_maps.push_back(map.header.frame_id); }, srf::QOS_LATCHED);
  CHECK_EQ(1u, late_maps.size());
  std::filesystem::remove(path);
}

SRF_TEST(bag_play_drives_simulated_clock) {
  const std::string path = temp_path("clock.mcap");
  {
    auto clock = std::make_shared<srf::SimulatedTimeSource>(100.0);
    srf::Context::Options context_options;
    context_options.time_source = clock;
    srf::bag::RecorderOptions options;
    options.path = path;
    options.quiet = true;
    srf::App app(nullptr, context_options, srf::extensions(std::make_unique<srf::bag::Recorder>(options)));
    for (int i = 0; i < 3; ++i) {
      clock->set(100.0 + i);
      app.context().topics().publish("tick", srf::msgs::String{std::to_string(i)});
    }
  }
  auto clock = std::make_shared<srf::SimulatedTimeSource>(0.0);
  srf::Context::Options context_options;
  context_options.time_source = clock;
  std::vector<double> seen;
  srf::bag::PlayerOptions options;
  options.path = path;
  options.as_fast_as_possible = true;
  options.drive_clock = true;
  options.quiet = true;
  auto player = std::make_unique<srf::bag::Player>(options);
  auto* player_ptr = player.get();
  srf::App app(
      [&](srf::Context& context) {
        std::vector<std::unique_ptr<srf::Node>> nodes;
        auto node = std::make_unique<srf::Node>(context, "clock_listener");
        node->subscribe<srf::msgs::String>("tick", [&, raw = node.get()](const srf::msgs::String&) { seen.push_back(raw->now()); },
                                           srf::QOS_KEEP_ALL);
        nodes.push_back(std::move(node));
        return nodes;
      },
      context_options, srf::extensions(std::move(player)));
  CHECK(player_ptr->wait_finished(5.0));
  CHECK_EQ(3u, seen.size());
  CHECK_NEAR(100.0, seen[0], 1e-6);  // 노드의 now()가 기록된 시각을 따른다
  CHECK_NEAR(102.0, seen[2], 1e-6);
  std::filesystem::remove(path);
}

SRF_TEST(bag_reader_survives_truncated_file) {
  // 녹화 중 전원이 꺼져 Summary/Footer가 없는 파일도 읽은 데까지는 읽는다.
  const std::string path = temp_path("truncated.mcap");
  {
    srf::bag::Writer writer(path);
    const auto channel = writer.add_channel("scan", "sensor_msgs/LaserScan", {});
    const std::uint8_t data[] = {1, 2, 3, 4};
    for (int i = 0; i < 5; ++i) {
      writer.write(channel, static_cast<std::uint64_t>(i), static_cast<std::uint64_t>(i), data, sizeof(data));
    }
  }
  const auto size = std::filesystem::file_size(path);
  std::filesystem::resize_file(path, size - 120);  // Summary/Footer와 마지막 메시지 일부를 잘라 낸다
  srf::bag::Reader reader(path);
  srf::bag::Message message;
  int count = 0;
  while (reader.next(message)) {
    ++count;
  }
  CHECK(count >= 3);
  std::filesystem::remove(path);
}

SRF_TEST(bag_split_files_repeat_latched_and_compress) {
  const std::string base = temp_path("split.mcap");
  srf::bag::RecorderOptions options;
  options.path = base;
  options.max_duration = 1.0;  // 기록 시각 1초마다 새 파일
  options.compress = srf::bag::zstd_available();
  options.quiet = true;
  auto clock = std::make_shared<srf::SimulatedTimeSource>(0.0);
  srf::Context::Options context_options;
  context_options.time_source = clock;
  std::vector<std::string> files;
  {
    auto recorder = std::make_unique<srf::bag::Recorder>(options);
    auto* recorder_ptr = recorder.get();
    srf::App app(nullptr, context_options, srf::extensions(std::move(recorder)));
    srf::msgs::OccupancyGrid map;
    map.info.width = 1;
    map.info.height = 1;
    map.data = {100};
    app.context().topics().publish("map", map, srf::QOS_LATCHED);
    for (int i = 0; i < 30; ++i) {  // 0.0 ~ 2.9초
      clock->set(0.1 * i);
      app.context().topics().publish("scan", srf::msgs::LaserScan{});
    }
    app.shutdown();
    files = recorder_ptr->files();
  }
  CHECK_EQ(3u, files.size());  // run_0, run_1, run_2
  CHECK(files[1].find("split_1.mcap") != std::string::npos);
  // 나중 파일에도 map(latched)이 맨 앞에 다시 들어 있다.
  for (const auto& file : files) {
    srf::bag::Reader reader(file);
    srf::bag::Message message;
    CHECK(reader.next(message));
    CHECK_EQ(std::string("map"), message.channel->topic);
    CHECK(!reader.skipped_chunks());
  }
  // 여러 파일을 한 시간축으로 재생한다.
  int scans = 0;
  int maps = 0;
  srf::bag::PlayerOptions play;
  play.paths = files;
  play.as_fast_as_possible = true;
  play.quiet = true;
  auto player = std::make_unique<srf::bag::Player>(play);
  auto* player_ptr = player.get();
  srf::App app(
      [&](srf::Context& context) {
        std::vector<std::unique_ptr<srf::Node>> nodes;
        auto node = std::make_unique<srf::Node>(context, "split_listener");
        node->subscribe<srf::msgs::LaserScan>("scan", [&](const srf::msgs::LaserScan&) { ++scans; }, srf::QOS_KEEP_ALL);
        node->subscribe<srf::msgs::OccupancyGrid>("map", [&](const srf::msgs::OccupancyGrid&) { ++maps; }, srf::QOS_KEEP_ALL);
        nodes.push_back(std::move(node));
        return nodes;
      },
      {}, srf::extensions(std::move(player)));
  CHECK(player_ptr->wait_finished(5.0));
  CHECK_EQ(30, scans);
  CHECK_EQ(3, maps);  // 파일마다 하나씩
  for (const auto& file : files) {
    std::filesystem::remove(file);
  }
}
