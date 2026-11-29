#include "../common.hpp"

#include "srf/msgs.hpp"

namespace srf::cli {

// srf service call NAME [TEXT] — 문자열 요청 → 문자열 응답 서비스 (prompt/submit, vlm/query, llm/parse …)
int service_call(const Args& args) {
  const auto positional = args.positional();
  if (positional.empty()) {
    std::fprintf(stderr, "usage: srf service call NAME [TEXT] [--timeout SEC] [--robot HOST:PORT]\n"
                         "  요청·응답이 String 인 서비스 (예: srf service call prompt/submit \"캔 넣어\")\n");
    return 2;
  }
  const std::string robot = robot_address(args);
  const std::string name = positional[0];
  std::string text;
  for (std::size_t i = 1; i < positional.size(); ++i) text += (i > 1 ? " " : "") + positional[i];
  srf::App app(nullptr, peer_options(args, "srf_service"));
  if (!wait_connected(app.context(), robot)) {
    return 1;
  }
  try {
    const auto response = app.context().services().call<srf::msgs::String, srf::msgs::String>(
        name, srf::msgs::String{text});
    std::printf("%s\n", response.data.c_str());
    return 0;
  } catch (const std::exception& error) {
    std::fprintf(stderr, "srf: %s 호출 실패: %s\n", name.c_str(), error.what());
    return 1;
  }
}

}  // namespace srf::cli
