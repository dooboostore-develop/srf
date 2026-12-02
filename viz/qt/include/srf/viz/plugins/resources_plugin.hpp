#pragma once

#include <QObject>

#include "srf/viz/viz_plugin.hpp"

class QDockWidget;
class QLabel;
class QProgressBar;
class QTimer;

namespace srf::viz {

// 장비 자원 플러그인: CPU · 코어별 · RAM · swap · GPU · 온도 · 이 프로세스 (ResourceMonitor 노드가 diagnostics 로 낸다).
class ResourcesPlugin final : public QObject, public VizPlugin {
  Q_OBJECT

 public:
  ResourcesPlugin();
  ~ResourcesPlugin() override;

  void initialize(VizHost& host) override;
  void shutdown() override;

 private:
  void refresh();

  VizHost* host_ = nullptr;
  QDockWidget* dock_ = nullptr;
  QTimer* timer_ = nullptr;
  QLabel* title_ = nullptr;
  QLabel* cores_ = nullptr;
  QLabel* detail_ = nullptr;
  QProgressBar* cpu_ = nullptr;
  QProgressBar* mem_ = nullptr;
  QProgressBar* swap_ = nullptr;
  QProgressBar* gpu_ = nullptr;
  QProgressBar* vram_ = nullptr;
  QLabel* labels_[5] = {};
  bool active_ = false;
};

}  // namespace srf::viz
