#include "LauncherSupport.hpp"

namespace {
class OfflineSupport final : public LauncherSupportTransport {
public:
    bool available() const override { return false; }
    void configure(const QString&) override {}
    void request(const QString&, const QJsonObject&, Reply reply) override { reply({}, 503); }
};
}

std::unique_ptr<LauncherSupportTransport> makeLauncherSupportTransport() { return std::make_unique<OfflineSupport>(); }
