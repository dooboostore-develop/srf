#include "srf/viz/plugins/resources_plugin.hpp"

#include <QDockWidget>
#include <QGridLayout>
#include <QLabel>
#include <QProgressBar>
#include <QSizePolicy>
#include <QTimer>
#include <QWidget>

#include <algorithm>

#include "srf/nodes/resource_monitor.hpp"
#include "srf/viz/viz_model.hpp"
#include "srf/viz/viz_window.hpp"

namespace srf::viz {

namespace {

QString chunk_color(double percent) {
  const char* color = percent >= 90 ? "#e05252" : percent >= 70 ? "#e0a030" : "#3fbf7f";
  return QString("QProgressBar::chunk { background: %1; }").arg(color);
}

// 막대 하나: 값이 없으면 줄 전체를 숨긴다 (swap · GPU 는 없는 장비가 있다)
void set_bar(QLabel* label, QProgressBar* bar, double percent, const QString& text) {
  const bool shown = percent >= 0;
  label->setVisible(shown);
  bar->setVisible(shown);
  if (!shown) return;
  bar->setValue(static_cast<int>(std::clamp(percent, 0.0, 100.0) + 0.5));
  bar->setFormat(text);
  bar->setStyleSheet(chunk_color(percent));
}

QString blocks(const std::vector<double>& values) {
  static const QChar kBlocks[] = {u'▁', u'▂', u'▃', u'▄', u'▅', u'▆', u'▇', u'█'};
  QString out;
  for (const double v : values) out += kBlocks[std::clamp(static_cast<int>(v / 100.0 * 7.999), 0, 7)];
  return out;
}

QProgressBar* make_bar(QWidget* parent) {
  auto* bar = new QProgressBar(parent);
  bar->setRange(0, 100);
  bar->setTextVisible(true);
  bar->setAlignment(Qt::AlignCenter);
  bar->setFixedHeight(16);
  return bar;
}

}  // namespace

ResourcesPlugin::ResourcesPlugin() : VizPlugin({"resources", "Resources", "1.0", {"diagnostics"}}) {}
ResourcesPlugin::~ResourcesPlugin() { shutdown(); }

void ResourcesPlugin::initialize(VizHost& host) {
  if (active_) {
    return;
  }
  host_ = &host;
  dock_ = new QDockWidget("Resources", &host.window());
  dock_->setObjectName("resourcesDock");
  dock_->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea | Qt::BottomDockWidgetArea);
  dock_->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable | QDockWidget::DockWidgetClosable);
  auto* panel = new QWidget(dock_);
  auto* grid = new QGridLayout(panel);
  grid->setContentsMargins(8, 8, 8, 8);
  grid->setHorizontalSpacing(6);
  grid->setVerticalSpacing(5);

  title_ = new QLabel("Resources: 대기", panel);
  grid->addWidget(title_, 0, 0, 1, 2);
  const char* names[] = {"CPU", "RAM", "Swap", "GPU", "VRAM"};
  QProgressBar** bars[] = {&cpu_, &mem_, &swap_, &gpu_, &vram_};
  int row = 1;
  for (int i = 0; i < 5; ++i) {
    labels_[i] = new QLabel(names[i], panel);
    *bars[i] = make_bar(panel);
    grid->addWidget(labels_[i], row, 0);
    grid->addWidget(*bars[i], row, 1);
    ++row;
    if (i == 0) {  // CPU 바로 아래에 코어별
      cores_ = new QLabel("", panel);
      cores_->setStyleSheet("color: #3fbf7f;");
      cores_->setWordWrap(true);  // 코어가 많아도 독 폭을 밀어내지 않는다
      cores_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
      grid->addWidget(new QLabel("코어", panel), row, 0);
      grid->addWidget(cores_, row, 1);
      ++row;
    }
  }
  detail_ = new QLabel("", panel);
  detail_->setWordWrap(true);
  detail_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  detail_->setStyleSheet("color: #8e9bb0;");
  grid->addWidget(detail_, row, 0, 1, 2);
  grid->setColumnStretch(1, 1);
  grid->setRowStretch(row + 1, 1);

  dock_->setWidget(panel);
  host.add_dock(dock_, Qt::RightDockWidgetArea);

  timer_ = new QTimer(this);
  connect(timer_, &QTimer::timeout, this, &ResourcesPlugin::refresh);
  timer_->start(1000);
  active_ = true;
  refresh();
}

void ResourcesPlugin::shutdown() {
  if (!active_) {
    return;
  }
  active_ = false;
  if (timer_ != nullptr) {
    timer_->stop();
  }
  if (dock_ != nullptr) {
    dock_->deleteLater();
    dock_ = nullptr;
  }
}

void ResourcesPlugin::refresh() {
  if (!active_ || host_ == nullptr) {
    return;
  }
  const auto diagnostics = host_->model().diagnostics();
  const auto sample = diagnostics ? nodes::parse_resources(*diagnostics) : std::nullopt;
  if (!sample) {
    title_->setText("Resources: 없음 (로봇에 resource_monitor 노드가 없거나 아직 안 왔다)");
    return;
  }
  const auto s = *sample;
  title_->setText(QString("%1 · %2").arg(QString::fromStdString(s.host), QString::fromStdString(s.message)));
  set_bar(labels_[0], cpu_, s.cpu, QString("%1%").arg(s.cpu, 0, 'f', 0));
  cores_->setVisible(!s.cores.empty());
  cores_->setText(blocks(s.cores) + QString("  %1개").arg(s.cores.size()));
  set_bar(labels_[1], mem_, s.mem_percent, QString("%1 / %2 MB").arg(s.mem_used_mb, 0, 'f', 0).arg(s.mem_total_mb, 0, 'f', 0));
  set_bar(labels_[2], swap_, s.swap_total_mb > 0 ? 100.0 * s.swap_used_mb / s.swap_total_mb : -1,
          QString("%1 / %2 MB").arg(s.swap_used_mb, 0, 'f', 0).arg(s.swap_total_mb, 0, 'f', 0));
  set_bar(labels_[3], gpu_, s.has_gpu ? s.gpu_percent : -1, QString("%1% · %2°C").arg(s.gpu_percent, 0, 'f', 0).arg(s.gpu_temperature, 0, 'f', 0));
  set_bar(labels_[4], vram_, s.has_gpu && s.gpu_mem_total_mb > 0 ? 100.0 * s.gpu_mem_used_mb / s.gpu_mem_total_mb : -1,
          QString("%1 / %2 MB").arg(s.gpu_mem_used_mb, 0, 'f', 0).arg(s.gpu_mem_total_mb, 0, 'f', 0));
  QStringList detail;
  if (s.temperature >= 0) detail << QString("온도 %1°C").arg(s.temperature, 0, 'f', 1);
  if (s.process_cpu >= 0) detail << QString("이 프로세스 CPU %1% (코어 1개=100)").arg(s.process_cpu, 0, 'f', 1);
  if (s.process_rss_mb >= 0) detail << QString("RSS %1 MB").arg(s.process_rss_mb, 0, 'f', 0);
  if (!s.load_avg.empty()) detail << QString("load %1").arg(QString::fromStdString(s.load_avg));
  if (s.has_gpu) detail << QString::fromStdString(s.gpu_name);
  detail_->setText(detail.join(" · "));
}

}  // namespace srf::viz
