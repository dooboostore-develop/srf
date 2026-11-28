#include "srf/bag/mcap.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace srf::bag {

namespace {

constexpr std::uint8_t kMagic[8] = {0x89, 'M', 'C', 'A', 'P', 0x30, '\r', '\n'};

constexpr std::uint8_t kHeader = 0x01;
constexpr std::uint8_t kFooter = 0x02;
constexpr std::uint8_t kSchema = 0x03;
constexpr std::uint8_t kChannel = 0x04;
constexpr std::uint8_t kMessage = 0x05;
constexpr std::uint8_t kChunk = 0x06;
constexpr std::uint8_t kStatistics = 0x0B;
constexpr std::uint8_t kDataEnd = 0x0F;

// ---- little-endian 쓰기 ----
void put_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
  out.push_back(static_cast<std::uint8_t>(value));
  out.push_back(static_cast<std::uint8_t>(value >> 8));
}
void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
  }
}
void put_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
  for (int i = 0; i < 8; ++i) {
    out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
  }
}
void put_string(std::vector<std::uint8_t>& out, const std::string& value) {
  put_u32(out, static_cast<std::uint32_t>(value.size()));
  out.insert(out.end(), value.begin(), value.end());
}
void put_map(std::vector<std::uint8_t>& out, const Metadata& map) {
  std::vector<std::uint8_t> entries;
  for (const auto& [key, value] : map) {
    put_string(entries, key);
    put_string(entries, value);
  }
  put_u32(out, static_cast<std::uint32_t>(entries.size()));
  out.insert(out.end(), entries.begin(), entries.end());
}

// ---- little-endian 읽기 ----
struct Cursor {
  const std::uint8_t* data;
  std::size_t size;
  std::size_t at = 0;
  bool ok = true;

  bool need(std::size_t n) {
    if (!ok || n > size - at) {
      ok = false;
    }
    return ok;
  }
  std::uint64_t uint(int bytes) {
    if (!need(static_cast<std::size_t>(bytes))) {
      return 0;
    }
    std::uint64_t value = 0;
    for (int i = 0; i < bytes; ++i) {
      value |= static_cast<std::uint64_t>(data[at + static_cast<std::size_t>(i)]) << (8 * i);
    }
    at += static_cast<std::size_t>(bytes);
    return value;
  }
  std::string string() {
    const auto length = static_cast<std::size_t>(uint(4));
    if (!need(length)) {
      return {};
    }
    std::string value(reinterpret_cast<const char*>(data + at), length);
    at += length;
    return value;
  }
  Metadata map() {
    const auto length = static_cast<std::size_t>(uint(4));
    Metadata result;
    if (!need(length)) {
      return result;
    }
    const std::size_t end = at + length;
    while (ok && at < end) {
      std::string key = string();
      result[std::move(key)] = string();
    }
    return result;
  }
};

}  // namespace

// ---------------------------------------------------------------------------
// Writer
// ---------------------------------------------------------------------------

Writer::Writer(const std::string& path) : file_(std::fopen(path.c_str(), "wb")) {
  if (file_ == nullptr) {
    throw std::runtime_error("bag: 파일을 열 수 없다: " + path);
  }
  std::setvbuf(file_, nullptr, _IOFBF, 1 << 20);  // 1 MiB 버퍼: 작은 메시지를 모아 쓴다
  raw(kMagic, sizeof(kMagic));
  std::vector<std::uint8_t> header;
  put_string(header, "srf");             // profile
  put_string(header, "srf-bag/0.1");     // library
  record(kHeader, header);
}

Writer::~Writer() { close(); }

void Writer::raw(const void* data, std::size_t size) {
  if (std::fwrite(data, 1, size, file_) != size) {
    throw std::runtime_error("bag: 파일 쓰기 실패");
  }
  offset_ += size;
}

void Writer::record(std::uint8_t opcode, const std::vector<std::uint8_t>& body) {
  std::uint8_t prefix[9];
  prefix[0] = opcode;
  const std::uint64_t length = body.size();
  for (int i = 0; i < 8; ++i) {
    prefix[1 + i] = static_cast<std::uint8_t>(length >> (8 * i));
  }
  raw(prefix, sizeof(prefix));
  raw(body.data(), body.size());
}

std::vector<std::uint8_t> Writer::schema_body(const Schema& schema) const {
  std::vector<std::uint8_t> body;
  put_u16(body, schema.id);
  put_string(body, schema.name);
  put_string(body, "srf");  // schema encoding: SRF 타입 이름이 곧 스키마다
  put_u32(body, 0);         // schema data (비어 있음)
  return body;
}

std::vector<std::uint8_t> Writer::channel_body(const Channel& channel) const {
  std::vector<std::uint8_t> body;
  put_u16(body, channel.id);
  put_u16(body, channel.schema_id);
  put_string(body, channel.topic);
  put_string(body, "srf");  // message encoding
  put_map(body, channel.metadata);
  return body;
}

std::uint16_t Writer::add_channel(const std::string& topic, const std::string& type, const Metadata& metadata) {
  auto schema = schemas_.find(type);
  if (schema == schemas_.end()) {
    const Schema created{static_cast<std::uint16_t>(schemas_.size() + 1), type};  // 0은 "스키마 없음"
    schema = schemas_.emplace(type, created).first;
    record(kSchema, schema_body(created));
  }
  Channel channel{static_cast<std::uint16_t>(channels_.size()), schema->second.id, topic, metadata};
  record(kChannel, channel_body(channel));
  channels_.push_back(std::move(channel));
  return channels_.back().id;
}

void Writer::write(std::uint16_t channel, std::uint64_t log_time_ns, std::uint64_t publish_time_ns,
                   const std::uint8_t* data, std::size_t size) {
  Channel& target = channels_.at(channel);
  scratch_.clear();
  put_u16(scratch_, channel);
  put_u32(scratch_, static_cast<std::uint32_t>(target.count));
  put_u64(scratch_, log_time_ns);
  put_u64(scratch_, publish_time_ns);
  std::uint8_t prefix[9];
  prefix[0] = kMessage;
  const std::uint64_t length = scratch_.size() + size;
  for (int i = 0; i < 8; ++i) {
    prefix[1 + i] = static_cast<std::uint8_t>(length >> (8 * i));
  }
  raw(prefix, sizeof(prefix));
  raw(scratch_.data(), scratch_.size());
  raw(data, size);  // 본문은 복사하지 않고 바로 쓴다
  ++target.count;
  if (message_count_ == 0 || log_time_ns < start_time_) {
    start_time_ = log_time_ns;
  }
  end_time_ = std::max(end_time_, log_time_ns);
  ++message_count_;
}

void Writer::close() {
  if (file_ == nullptr) {
    return;
  }
  record(kDataEnd, std::vector<std::uint8_t>(4, 0));  // data_section_crc = 0 (계산 안 함)
  const std::uint64_t summary_start = offset_;
  for (const auto& [type, schema] : schemas_) {
    (void)type;
    record(kSchema, schema_body(schema));
  }
  for (const auto& channel : channels_) {
    record(kChannel, channel_body(channel));
  }
  std::vector<std::uint8_t> statistics;
  put_u64(statistics, message_count_);
  put_u16(statistics, static_cast<std::uint16_t>(schemas_.size()));
  put_u32(statistics, static_cast<std::uint32_t>(channels_.size()));
  put_u32(statistics, 0);  // attachments
  put_u32(statistics, 0);  // metadata
  put_u32(statistics, 0);  // chunks
  put_u64(statistics, start_time_);
  put_u64(statistics, end_time_);
  std::vector<std::uint8_t> counts;
  for (const auto& channel : channels_) {
    put_u16(counts, channel.id);
    put_u64(counts, channel.count);
  }
  put_u32(statistics, static_cast<std::uint32_t>(counts.size()));
  statistics.insert(statistics.end(), counts.begin(), counts.end());
  record(kStatistics, statistics);
  std::vector<std::uint8_t> footer;
  put_u64(footer, summary_start);
  put_u64(footer, 0);  // summary_offset_start: 없음
  put_u32(footer, 0);  // summary_crc: 계산 안 함
  record(kFooter, footer);
  raw(kMagic, sizeof(kMagic));
  std::fclose(file_);
  file_ = nullptr;
}

// ---------------------------------------------------------------------------
// Reader
// ---------------------------------------------------------------------------

Reader::Reader(const std::string& path) : file_(std::fopen(path.c_str(), "rb")) {
  if (file_ == nullptr) {
    throw std::runtime_error("bag: 파일을 열 수 없다: " + path);
  }
  std::setvbuf(file_, nullptr, _IOFBF, 1 << 20);
  rewind();
}

Reader::~Reader() {
  if (file_ != nullptr) {
    std::fclose(file_);
  }
}

void Reader::rewind() {
  std::fseek(file_, 0, SEEK_SET);
  std::uint8_t magic[8];
  if (std::fread(magic, 1, sizeof(magic), file_) != sizeof(magic) || std::memcmp(magic, kMagic, sizeof(magic)) != 0) {
    throw std::runtime_error("bag: MCAP 파일이 아니다");
  }
}

bool Reader::next(Message& message) {
  for (;;) {
    std::uint8_t prefix[9];
    if (std::fread(prefix, 1, sizeof(prefix), file_) != sizeof(prefix)) {
      return false;  // 파일이 잘렸다 (녹화 중 강제 종료): 읽은 데까지 쓴다
    }
    std::uint64_t length = 0;
    for (int i = 0; i < 8; ++i) {
      length |= static_cast<std::uint64_t>(prefix[1 + i]) << (8 * i);
    }
    const std::uint8_t opcode = prefix[0];
    if (opcode == kDataEnd || opcode == kFooter) {
      return false;
    }
    if (opcode != kSchema && opcode != kChannel && opcode != kMessage) {
      skipped_chunks_ = skipped_chunks_ || opcode == kChunk;
      if (std::fseek(file_, static_cast<long>(length), SEEK_CUR) != 0) {
        return false;
      }
      continue;
    }
    body_.resize(static_cast<std::size_t>(length));
    if (std::fread(body_.data(), 1, body_.size(), file_) != body_.size()) {
      return false;
    }
    Cursor cursor{body_.data(), body_.size()};
    if (opcode == kSchema) {
      const auto id = static_cast<std::uint16_t>(cursor.uint(2));
      schemas_[id] = cursor.string();
      continue;
    }
    if (opcode == kChannel) {
      Channel channel;
      channel.id = static_cast<std::uint16_t>(cursor.uint(2));
      const auto schema_id = static_cast<std::uint16_t>(cursor.uint(2));
      channel.topic = cursor.string();
      channel.message_encoding = cursor.string();
      channel.metadata = cursor.map();
      if (const auto schema = schemas_.find(schema_id); schema != schemas_.end()) {
        channel.type = schema->second;
      }
      if (cursor.ok) {
        channels_[channel.id] = std::move(channel);
      }
      continue;
    }
    const auto channel_id = static_cast<std::uint16_t>(cursor.uint(2));
    message.sequence = static_cast<std::uint32_t>(cursor.uint(4));
    message.log_time = cursor.uint(8);
    message.publish_time = cursor.uint(8);
    const auto channel = channels_.find(channel_id);
    if (!cursor.ok || channel == channels_.end()) {
      continue;
    }
    message.channel = &channel->second;
    message.data.assign(body_.begin() + static_cast<std::ptrdiff_t>(cursor.at), body_.end());
    return true;
  }
}

}  // namespace srf::bag
