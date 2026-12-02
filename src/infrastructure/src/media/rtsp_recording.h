#pragma once
#include "live_session.h"
namespace maskpilot::live {
void recordRtsp(const DownloadSpec&, TransferControl&, Recording&);
}
