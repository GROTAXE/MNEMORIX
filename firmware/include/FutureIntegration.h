#pragma once

namespace mnx {

// UI and metadata queries share this boundary. Future transports can report
// their availability without giving the recorder or library a network dependency.
struct FutureIntegration {
    static constexpr const char* availability() { return "Planned for a future release"; }
    static constexpr const char* noteStatus() { return "local"; }
};

}
