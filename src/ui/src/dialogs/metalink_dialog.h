#pragma once
#include <QDialog>
#include <maskpilot/application/metalink.h>
#include <memory>

namespace maskpilot::ui {
class MetalinkDialog final : public QDialog {
  public:
    MetalinkDialog(MetalinkInspectionRequest, MetalinkInspectionFunction, bool chinese,
                   QWidget* parent = nullptr);
    ~MetalinkDialog() override;
    std::vector<DownloadSpec> takeFiles();
    void reject() override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace maskpilot::ui
