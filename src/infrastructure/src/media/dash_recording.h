#pragma once
#include <maskpilot/application/ports.h>

namespace maskpilot::live {
class Recording;
class Http;
class Assembly;
void recordDash(const DownloadSpec&, TransferControl&, Recording&, Http&, Assembly&);
} // namespace maskpilot::live
