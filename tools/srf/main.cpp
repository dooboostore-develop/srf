// srf — SRF 명령줄 도구. 실행 파일은 하나이고, 하위 명령은 폴더별로 나뉜다.
//   bag/   srf bag record | play | info
//   topic/ srf topic list | hz | echo
// 로봇(SRF 앱)에 PeerNetwork 피어로 붙는다. 로봇 쪽 코드는 바꿀 필요가 없다.
#include <csignal>

#include "common.hpp"

namespace {

using namespace srf::cli;

const char* kUsage =
    "usage: srf <command> ...\n"
    "\n"
    "  bag record [-a | TOPIC...] -o FILE                  로봇의 토픽을 MCAP 파일에 녹화\n"
    "        [--duration 10m] [--compress] [--max-size 500M] [--max-duration 10m]\n"
    "  bag play FILE... [--rate R] [--loop] [--topics a,b] [--start-offset SEC]\n"
    "                                                      원래 시각 간격·QoS로 로봇에 재생 (여러 파일은 이어서)\n"
    "  bag info FILE...                                    토픽·타입·개수·Hz·크기·끊긴 구간·로그 수\n"
    "  bag export FILE... --format jsonl|csv|foxglove -o OUT [--topics a,b]\n"
    "                                                      분석 도구로 내보내기\n"
    "  bag report FILE... [-o report.html]                 요약 보고서 (HTML 한 장)\n"
    "  topic list                                             로봇의 토픽과 타입\n"
    "  topic hz TOPIC                                         수신 주기\n"
    "  topic echo TOPIC                                       메시지 출력 (rosout은 로그 형식)\n"
    "  service call NAME [TEXT]                               String 요청·응답 서비스 호출 (예: prompt/submit)\n"
    "\n"
    "  discover [--seconds N]                              같은 네트워크의 SRF 앱 찾기\n"
    "\n"
    "공통: --robot HOST:PORT  (auto = 자동 발견, 기본: 환경 변수 SRF_ROBOT, 없으면 127.0.0.1:9000)\n"
    "      --token TOKEN      로봇이 토큰 인증을 걸었을 때 (기본: 환경 변수 SRF_TOKEN)\n"
    "      --timeout SEC      서비스 응답 기다리는 시간 (기본 5초, LLM 처럼 느린 서비스는 늘린다)\n";

}  // namespace

int main(int argc, char** argv) {
  std::signal(SIGINT, [](int) { g_stop = true; });
  std::signal(SIGTERM, [](int) { g_stop = true; });
  if (argc >= 2 && std::string(argv[1]) == "discover") {
    return discover_command(srf::Args(std::vector<std::string>(argv + 2, argv + argc), kFlags, argv[0]));
  }
  if (argc < 3) {
    std::fputs(kUsage, argc >= 2 && (std::string(argv[1]) == "-h" || std::string(argv[1]) == "--help") ? stdout : stderr);
    return argc >= 2 ? 0 : 2;
  }
  const std::string group = argv[1];
  const std::string command = argv[2];
  const srf::Args args(std::vector<std::string>(argv + 3, argv + argc), kFlags, argv[0]);
  try {
    if (group == "bag" && command == "record") {
      return bag_record(args);
    }
    if (group == "bag" && command == "play") {
      return bag_play(args);
    }
    if (group == "bag" && command == "info") {
      return bag_info(args);
    }
    if (group == "bag" && command == "export") {
      return bag_export(args);
    }
    if (group == "bag" && command == "report") {
      return bag_report(args);
    }
    if (group == "topic" && command == "list") {
      return topic_list(args);
    }
    if (group == "topic" && command == "hz") {
      return topic_hz(args);
    }
    if (group == "service" && command == "call") {
      return service_call(args);
    }
    if (group == "topic" && command == "echo") {
      return topic_echo(args);
    }
  } catch (const std::exception& error) {
    std::fprintf(stderr, "srf: %s\n", error.what());
    return 1;
  }
  std::fputs(kUsage, stderr);
  return 2;
}
