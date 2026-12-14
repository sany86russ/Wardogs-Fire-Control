#include "terrain_sync_ui.hpp"
#include "localization.hpp"
#include "wardogs/logger.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

namespace wardogs {
namespace {

QString display_name(const std::string& id) {
    for (const auto& map : official_terrain_maps())
        if (map.map_id == id) return QString::fromStdWString(map.display_name);
    return {};
}

}  // namespace

TerrainProgressDialog::TerrainProgressDialog(QWidget* parent) : QDialog(parent) {
    setObjectName(QStringLiteral("terrainProgress"));
    setWindowTitle(i18n::text(QStringLiteral("Карты высот")));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setMinimumWidth(440);
    setStyleSheet(QStringLiteral(
        "QDialog#terrainProgress { background: #101923; }"
        "QDialog#terrainProgress QLabel { color: #b6c8d8; background: transparent; padding: 0; }"
        "QDialog#terrainProgress QLabel#syncTitle { font-size: 19px; font-weight: 650; color: #f0f6fb; }"
        "QDialog#terrainProgress QLabel#syncMap { color: #74dfc9; font-weight: 600; }"
        "QDialog#terrainProgress QProgressBar { background: #27394b; border: 0; border-radius: 4px; }"
        "QDialog#terrainProgress QProgressBar::chunk { background: #54d6bd; border-radius: 4px; }"
        "QDialog#terrainProgress QPushButton { min-width: 90px; padding: 6px 12px; }"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 18);
    layout->setSpacing(14);
    title_ = new QLabel;
    title_->setObjectName(QStringLiteral("syncTitle"));
    layout->addWidget(title_);
    auto* details = new QHBoxLayout;
    map_ = new QLabel;
    map_->setObjectName(QStringLiteral("syncMap"));
    size_ = new QLabel;
    details->addWidget(map_);
    details->addStretch();
    details->addWidget(size_);
    layout->addLayout(details);
    progress_ = new QProgressBar;
    progress_->setFixedHeight(8);
    progress_->setTextVisible(false);
    layout->addWidget(progress_);
    note_ = new QLabel;
    note_->setWordWrap(true);
    layout->addWidget(note_);
    auto* actions = new QHBoxLayout;
    actions->addStretch();
    cancel_ = new QPushButton(i18n::text(QStringLiteral("Отмена")));
    connect(cancel_, &QPushButton::clicked, this, &QDialog::reject);
    actions->addWidget(cancel_);
    retry_ = new QPushButton(i18n::text(QStringLiteral("Повторить")));
    retry_->hide();
    actions->addWidget(retry_);
    layout->addLayout(actions);
    title_->setText(i18n::text(QStringLiteral("Обновление карт высот")));
    note_->setText(i18n::text(QStringLiteral("Источник — Wardogs Zone. После проверки карты будут доступны без интернета.")));
    i18n::watch(this);
}

void TerrainProgressDialog::update_progress(const TerrainProgress& step) {
    map_->setText(i18n::text(QStringLiteral("%1 из %2  ·  %3"))
        .arg(step.index).arg(step.count).arg(display_name(step.id)));
    size_->setText(step.checking ? i18n::text(QStringLiteral("Проверка…")) :
        i18n::text(QStringLiteral("%1 из %2 МБ  ·  %3%"))
        .arg(step.received / 1000000.0, 0, 'f', 1).arg(step.total / 1000000.0, 0, 'f', 1)
        .arg(100LL * step.received / step.total));
    progress_->setRange(0, step.total);
    progress_->setValue(step.received);
}

void TerrainProgressDialog::show_failure(const std::vector<std::string>& failed) {
    title_->setText(i18n::text(QStringLiteral("Не все карты обновлены")));
    QStringList names;
    for (const auto& id : failed) names << display_name(id);
    map_->setText(names.join(QStringLiteral(", ")));
    size_->hide();
    progress_->hide();
    note_->setText(i18n::text(QStringLiteral("Проверенные карты сохранены. Проверьте подключение и свободное место. Можно повторить загрузку сейчас или при следующем запуске.")));
    cancel_->setText(i18n::text(QStringLiteral("Закрыть")));
    retry_->show();
    adjustSize();
}

TerrainSyncController::TerrainSyncController(QWidget* window, Completed completed)
    : window_(window), completed_(std::move(completed)) {}

TerrainSyncController::~TerrainSyncController() { stop(); }

void TerrainSyncController::stop() {
    running_ = false;
    if (worker_.joinable()) { worker_.request_stop(); worker_.join(); }
    if (progress_) { progress_->hide(); progress_->deleteLater(); progress_.clear(); }
}

TerrainProgressDialog* TerrainSyncController::dialog() {
    if (!progress_) {
        progress_ = new TerrainProgressDialog(window_);
        connect(progress_, &QDialog::rejected, this, [this] {
            worker_.request_stop();
            if (progress_) { progress_->deleteLater(); progress_.clear(); }
        });
        connect(progress_->retry_button(), &QPushButton::clicked, this, [this] {
            progress_->hide();
            progress_->deleteLater();
            progress_.clear();
            start();
        });
    }
    return progress_;
}

void TerrainSyncController::start() {
    if (running_) return;
    running_ = true;
    worker_ = std::jthread([this](std::stop_token stop) {
        TerrainSyncResult result;
        try {
            result = synchronize_terrain(default_terrain_directory(), user_terrain_directory(),
                [this, stop](const TerrainProgress& step) {
                    QMetaObject::invokeMethod(this, [this, step, stop] {
                        if (!running_ || stop.stop_requested()) return;
                        dialog()->update_progress(step);
                        if (!progress_->isVisible()) progress_->show();
                    }, Qt::QueuedConnection);
                }, stop);
        } catch (const std::exception&) {
            log_warning("terrain.sync_failed reason=local_check");
            for (const auto& map : official_terrain_maps()) result.failed.push_back(map.map_id);
        }
        QMetaObject::invokeMethod(this, [this, result = std::move(result), stop]() mutable {
            if (!running_) return;
            result.cancelled |= stop.stop_requested();
            finish(std::move(result));
        }, Qt::QueuedConnection);
    });
}

void TerrainSyncController::finish(TerrainSyncResult result) {
    running_ = false;
    if (!result.failed.empty() && !result.cancelled) {
        dialog()->show_failure(result.failed);
        progress_->show();
    } else if (progress_) {
        progress_->hide();
        progress_->deleteLater();
        progress_.clear();
    }
    log_info("terrain.sync saved=" + std::to_string(result.saved) +
             " failed=" + std::to_string(result.failed.size()) +
             " download_errors=" + std::to_string(result.fetch_failures) +
             " verification_errors=" + std::to_string(result.verification_failures) +
             " storage_errors=" + std::to_string(result.storage_failures) +
             " cancelled=" + std::to_string(result.cancelled) +
             " online_catalog=" + std::to_string(result.online_catalog));
    completed_(std::move(result));
}

}  // namespace wardogs
