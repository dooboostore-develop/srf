#pragma once

// 터미널 Viz 플러그인 API. viz/qt의 IVizPlugin/VizHost와 같은 모양이다:
// 플러그인은 TuiHost만 알고, 탭 하나(FTXUI Component)를 붙인다.
#include <ftxui/component/component_base.hpp>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace srf {
class Context;
class Node;
}  // namespace srf

namespace srf::viz_tui {

struct TuiPluginInfo {
  std::string id;
  std::string name;
  std::string version = "1.0";
};

// 코어가 플러그인에 주는 최소 API.
class TuiHost {
 public:
  virtual ~TuiHost() = default;

  virtual Context& context() = 0;
  // 플러그인들이 같이 쓰는 노드 "viz_tui". 이 노드로 만든 구독·타이머는 화면을 닫을 때 코어가 정리한다.
  virtual Node& node() = 0;
  // 탭 하나를 붙인다. 탭은 숫자키(1~9)나 마우스로 고른다. 화면은 0.1초마다 다시 그려진다.
  virtual void add_tab(const std::string& title, ftxui::Component tab) = 0;
};

class ITuiPlugin {
 public:
  virtual ~ITuiPlugin() = default;
  [[nodiscard]] virtual TuiPluginInfo info() const = 0;
  virtual void initialize(TuiHost& host) = 0;
  virtual void shutdown() {}
};

// 편의 베이스: 플러그인은 initialize()만 구현하면 된다.
class TuiPlugin : public ITuiPlugin {
 public:
  explicit TuiPlugin(TuiPluginInfo info) : info_(std::move(info)) {}
  [[nodiscard]] TuiPluginInfo info() const final { return info_; }

 private:
  TuiPluginInfo info_;
};

using TuiPluginFactory = std::function<std::unique_ptr<ITuiPlugin>()>;

class TuiPluginRegistry {
 public:
  void add(const std::string& id, TuiPluginFactory factory) {
    if (factories_.emplace(id, std::move(factory)).second) {
      order_.push_back(id);
    }
  }

  [[nodiscard]] std::unique_ptr<ITuiPlugin> create(const std::string& id) const {
    const auto found = factories_.find(id);
    return found == factories_.end() ? nullptr : found->second();
  }

  // 추가한 순서 (= 탭 순서).
  [[nodiscard]] const std::vector<std::string>& ids() const { return order_; }

 private:
  std::map<std::string, TuiPluginFactory> factories_;
  std::vector<std::string> order_;
};

}  // namespace srf::viz_tui
