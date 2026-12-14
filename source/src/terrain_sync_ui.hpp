#pragma once

#include "wardogs/terrain_sync.hpp"

#include <QDialog>
#include <QPointer>

#include <functional>
#include <thread>

class QLabel;
class QProgressBar;
class QPushButton;

namespace wardogs {

class TerrainProgressDialog final : public QDialog {
public:
    explicit TerrainProgressDialog(QWidget* parent);
    void update_progress(const TerrainProgress& step);
    void show_failure(const std::vector<std::string>& failed);
    QPushButton* retry_button() const { return retry_; }

private:
    QLabel *title_, *map_, *size_, *note_;
    QProgressBar* progress_;
    QPushButton *cancel_, *retry_;
};

class TerrainSyncController final : public QObject {
public:
    using Completed = std::function<void(TerrainSyncResult)>;
    TerrainSyncController(QWidget* window, Completed completed);
    ~TerrainSyncController() override;
    void start();
    void stop();

private:
    void finish(TerrainSyncResult result);
    TerrainProgressDialog* dialog();
    QWidget* window_;
    Completed completed_;
    QPointer<TerrainProgressDialog> progress_;
    std::jthread worker_;
    bool running_{};
};

}  // namespace wardogs
