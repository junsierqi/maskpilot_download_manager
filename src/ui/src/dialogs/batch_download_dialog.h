#pragma once
#include <QDialog>
#include <maskpilot/application/download_service.h>
#include <memory>

class QPlainTextEdit;
class QTableWidget;
class QLabel;
class QPushButton;
class QTimer;
namespace maskpilot::ui {
struct BatchDownloadRow {
    DownloadSpec spec;
    QString source, destination, taskId, issue, savedStatus;
    std::string requestId = newTaskId();
    bool attempted = false, rememberProxy = false, ready = false;
};
struct BatchDownloadState {
    QString input;
    std::string queueId = defaultQueueId;
    QString queueName;
    std::vector<BatchDownloadRow> rows;
};
class BatchDownloadDialog final : public QDialog {
  public:
    BatchDownloadDialog(DownloadService&, std::shared_ptr<BatchDownloadState>,
                        std::function<DownloadSpec(QString)>, bool chinese, QWidget* parent = nullptr,
                        MediaInspectionFunction inspector = {});
    void reject() override;

  private:
    DownloadService& service_;
    std::shared_ptr<BatchDownloadState> state_;
    std::function<DownloadSpec(QString)> defaults_;
    bool chinese_, closing_ = false, running_ = false;
    MediaInspectionFunction inspector_;
    QPlainTextEdit* input_;
    QTableWidget* table_;
    QLabel* message_;
    QPushButton *preview_, *edit_, *add_, *clear_;
    QTimer* timer_;
    std::optional<std::future<std::string>> pending_;
    std::size_t active_ = 0;
    QString t(const char*, const char*) const;
    void preview();
    void edit();
    void refresh();
    void next();
    void receipt();
};
} // namespace maskpilot::ui
