#pragma once

// MCAP 파일 쓰기/읽기 (https://mcap.dev/spec). 의존성 없이 SRF bag에 필요한 레코드만 다룬다:
// Header, Schema, Channel, Message, DataEnd, Statistics, Footer. 청크/압축은 쓰지 않는다.
// 메시지 본문은 SRF 바이너리(topic_codec)이고 message_encoding은 "srf"다.

#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace srf::bag {

using Metadata = std::map<std::string, std::string>;

class Writer {
 public:
  explicit Writer(const std::string& path);  // 열지 못하면 std::runtime_error
  ~Writer();

  Writer(const Writer&) = delete;
  Writer& operator=(const Writer&) = delete;

  // 토픽 + 타입 하나 = 채널 하나. 같은 타입의 스키마는 한 번만 쓴다.
  std::uint16_t add_channel(const std::string& topic, const std::string& type, const Metadata& metadata);
  void write(std::uint16_t channel, std::uint64_t log_time_ns, std::uint64_t publish_time_ns, const std::uint8_t* data,
             std::size_t size);
  void close();  // Summary + Footer를 쓴다. 소멸자도 부른다.

  [[nodiscard]] std::uint64_t message_count() const { return message_count_; }
  [[nodiscard]] std::uint64_t bytes() const { return offset_; }

 private:
  struct Schema {
    std::uint16_t id;
    std::string name;
  };
  struct Channel {
    std::uint16_t id;
    std::uint16_t schema_id;
    std::string topic;
    Metadata metadata;
    std::uint64_t count = 0;
  };

  void record(std::uint8_t opcode, const std::vector<std::uint8_t>& body);
  void raw(const void* data, std::size_t size);
  std::vector<std::uint8_t> schema_body(const Schema& schema) const;
  std::vector<std::uint8_t> channel_body(const Channel& channel) const;

  std::FILE* file_ = nullptr;
  std::uint64_t offset_ = 0;
  std::map<std::string, Schema> schemas_;  // type → schema
  std::vector<Channel> channels_;
  std::uint64_t message_count_ = 0;
  std::uint64_t start_time_ = 0;
  std::uint64_t end_time_ = 0;
  std::vector<std::uint8_t> scratch_;
};

struct Channel {
  std::uint16_t id = 0;
  std::string topic;
  std::string type;              // 스키마 이름 (예: "sensor_msgs/LaserScan")
  std::string message_encoding;  // SRF가 쓴 파일이면 "srf"
  Metadata metadata;
};

struct Message {
  const Channel* channel = nullptr;
  std::uint32_t sequence = 0;
  std::uint64_t log_time = 0;  // ns
  std::uint64_t publish_time = 0;
  std::vector<std::uint8_t> data;
};

// 앞에서부터 차례로 읽는다. 청크(압축) 파일은 지원하지 않는다 (SRF는 청크를 쓰지 않는다).
class Reader {
 public:
  explicit Reader(const std::string& path);  // MCAP이 아니면 std::runtime_error
  ~Reader();

  Reader(const Reader&) = delete;
  Reader& operator=(const Reader&) = delete;

  bool next(Message& message);  // 끝이면 false
  void rewind();
  [[nodiscard]] const std::map<std::uint16_t, Channel>& channels() const { return channels_; }
  [[nodiscard]] bool skipped_chunks() const { return skipped_chunks_; }

 private:
  std::FILE* file_ = nullptr;
  std::map<std::uint16_t, std::string> schemas_;  // id → name
  std::map<std::uint16_t, Channel> channels_;
  std::vector<std::uint8_t> body_;
  bool skipped_chunks_ = false;
};

}  // namespace srf::bag
