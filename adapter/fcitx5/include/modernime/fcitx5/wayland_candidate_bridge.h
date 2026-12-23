#pragma once

#include "modernime/core/settings.h"

#include <memory>

namespace fcitx {
class Instance;
class InputContext;
}

namespace modernime::fcitx5 {

// Internal transport for the bundled GNOME extension. Kimpanel still owns
// cursor coordinates, status and the standard panel protocol.
class WaylandCandidateBridge {
public:
    explicit WaylandCandidateBridge(fcitx::Instance &instance);
    ~WaylandCandidateBridge();
    bool connected() const;
    void publish(fcitx::InputContext &context, const core::ModernIMESettings &settings);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace modernime::fcitx5
