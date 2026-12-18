#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace modernime::core {

struct ComponentCandidate {
    std::string text;
    std::string components;
};

// Immutable after construction. Construct outside the per-keystroke path;
// lookup only reads the prebuilt index and never touches disk.
class ComponentLookup {
public:
    explicit ComponentLookup(std::filesystem::path path = defaultPath());

    static std::filesystem::path defaultPath();
    std::vector<ComponentCandidate> lookup(std::string_view query,
                                           std::size_t limit = 30) const;
    bool available() const noexcept;
    const std::string &loadError() const noexcept;

private:
    struct Entry {
        std::uint32_t keyOff = 0;
        std::uint32_t textOff = 0;
        std::uint32_t compOff = 0;
        std::uint16_t keyLen = 0;
        std::uint16_t textLen = 0;
        std::uint16_t compLen = 0;
    };

    std::string_view view(std::uint32_t off, std::uint16_t len) const noexcept {
        return std::string_view(pool_).substr(off, len);
    }

    std::string pool_;
    std::vector<Entry> entries_;
    std::string loadError_;
};

} // namespace modernime::core
