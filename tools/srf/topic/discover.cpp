#include "../common.hpp"

namespace srf::cli {

// srf discover — 같은 네트워크에서 알림(UDP 비콘)을 보내는 SRF 앱 목록.
int discover_command(const Args& args) {
  const double seconds = std::stod(args.get("--seconds", "2"));
  const auto found = srf::net::discover(seconds);
  if (found.empty()) {
    std::printf("찾지 못했다 (%.0f초). 같은 네트워크인지, 로봇 앱이 --port로 대기 중인지 확인하라.\n", seconds);
    return 1;
  }
  std::printf("%-28s %-22s %8s  %s\n", "name", "address", "protocol", "auth");
  for (const auto& peer : found) {
    const std::string address = peer.host + ":" + std::to_string(peer.port);
    std::printf("%-28s %-22s %8d  %s\n", peer.name.c_str(), address.c_str(), peer.version,
                peer.auth ? "token" : "-");
  }
  std::printf("\n붙기: srf topic list --robot <address>   (하나뿐이면 --robot auto)\n");
  return 0;
}

}  // namespace srf::cli
