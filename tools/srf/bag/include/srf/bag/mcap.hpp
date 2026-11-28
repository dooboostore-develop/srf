#pragma once

// MCAP 파일 쓰기/읽기 (https://mcap.dev/spec). SRF bag에 필요한 레코드만 다룬다:
// Header, Schema, Channel, Message, Chunk, DataEnd, Statistics, Footer.
// 압축(zstd 청크)은 libzstd가 있을 때만 쓴다 (zstd_available()). 없으면 청크 없이 쓴다.
// 메시지 본문은 SRF 바이너리(topic_codec)이고 message_encoding은 "srf"다.

#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace srf::bag {

using Metadata = std::map<std::string, std::string>;

enum class Compression { None, Zstd };

// 이 빌드가 zstd 압축을 쓰고 읽을 수 있는지 (libzstd를 찾았는지).
[[nodiscard]] bool zstd_available();

class Writer {
 public:
  // 열지 못하거나, zstd를 요청했는데 이 빌드에 없으면 std::runtime_error.
  explicit Writer(const std::string& path, Compression compression = Compression::None,
                  std::size_t chunk_size = 1 << 20);
  ~Writer();

  Writer(const Writer&) = delete;
  Writer& operator=(const Writer&) = delete;

  // 토픽 + 타입 하나 = 채널 하나. 같은 타입의 스키마는 한 번만 쓴다.
  // 기본 인코딩은 SRF 바이너리("srf"). export는 "json" + "jsonschema"로 쓴다 (Foxglove 등에서 열림).
  std::uint16_t add_channel(const std::string& topic, const std::string& type, const Metadata& metadata,
                            const std::string& message_encoding = "srf", const std::string& schema_encoding = "srf",
                            const std::string& schema_data = {});
  void write(std::uint16_t channel, std::uint64_t log_time_ns, std::uint64_t publish_time_ns, const std::uint8_t* data,
             std::size_t size);
  void close();  // Summary + Footer를 쓴다. 소멸자도 부른다.

  [[nodiscard]] std::uint64_t message_count() const { return message_count_; }
  [[nodiscard]] std::uint64_t bytes() const { return offset_; }

 private:
  struct Schema {
    std::uint16_t id;
    std::string name;
    std::string encoding;
    std::string data;
  };
  struct Channel {
    std::uint16_t id;
    std::uint16_t schema_id;
    std::string topic;
    Metadata metadata;
    std::string message_encoding;
    std::uint64_t count = 0;
  };

  void record(std::uint8_t opcode, const std::vector<std::uint8_t>& body);
  void raw(const void* data, std::size_t size);
  void emit(std::uint8_t opcode, const std::uint8_t* head, std::size_t head_size, const std::uint8_t* data,
            std::size_t data_size);  // 청크 모드면 청크 버퍼로, 아니면 파일로
  void flush_chunk();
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
  Compression compression_;
  std::size_t chunk_size_;
  std::vector<std::uint8_t> chunk_;  // 압축 전 레코드
  std::uint64_t chunk_start_ = 0;
  std::uint64_t chunk_end_ = 0;
  bool chunk_has_message_ = false;
  std::uint32_t chunk_count_ = 0;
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

// 앞에서부터 차례로 읽는다. 압축 안 된 청크와 zstd 청크를 읽는다 (zstd는 이 빌드에 있을 때만).
class Reader {
 public:
  explicit Reader(const std::string& path);  // MCAP이 아니면 std::runtime_error
  ~Reader();

  Reader(const Reader&) = delete;
  Reader& operator=(const Reader&) = delete;

  bool next(Message& message);  // 끝이면 false
  void rewind();
  [[nodiscard]] const std::map<std::uint16_t, Channel>& channels() const { return channels_; }
  [[nodiscard]] bool skipped_chunks() const { return skipped_chunks_; }  // 풀 수 없는 압축 청크를 건너뛰었다

 private:
  // 레코드 하나를 처리한다. 메시지면 message를 채우고 true.
  bool handle(std::uint8_t opcode, const std::uint8_t* data, std::size_t size, Message& message);
  void open_chunk(const std::uint8_t* data, std::size_t size);

  std::FILE* file_ = nullptr;
  std::map<std::uint16_t, std::string> schemas_;  // id → name
  std::map<std::uint16_t, Channel> channels_;
  std::vector<std::uint8_t> body_;
  std::vector<std::uint8_t> chunk_;  // 풀어 둔 청크의 레코드들
  std::size_t chunk_at_ = 0;
  bool skipped_chunks_ = false;
};

}  // namespace srf::bag
