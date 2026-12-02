#pragma once
#include "kad_protocol.h"
#include "resources.h"
#include <maskpilot/domain/task.h>
#include <memory>

namespace maskpilot::ed2k {
// Worker-owned outbound source lookup. No publishing, callbacks or alternate proxy route.
class KadLookup {
    struct Impl;
    std::unique_ptr<Impl> impl_;

  public:
    KadLookup(const DownloadSpec&, const Ed2kFileLink&, std::shared_ptr<Ed2kResources>);
    ~KadLookup();
    std::vector<Ed2kEndpoint> tick();
    std::string status() const;
};
} // namespace maskpilot::ed2k
