#pragma once
#include <QDialog>
#include <maskpilot/application/ftp_directory.h>
#include <memory>

namespace maskpilot::ui {
class FtpDirectoryDialog final : public QDialog {
  public:
    FtpDirectoryDialog(DownloadSpec, FtpDirectoryInspectionFunction, bool chinese, QWidget* parent = nullptr);
    ~FtpDirectoryDialog() override;
    std::vector<DownloadSpec> takeFiles();
    void reject() override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace maskpilot::ui
