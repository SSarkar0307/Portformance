#include "platform/platform.hpp"

namespace portformance {

// Used on systems other than Windows, Linux and macOS.
std::unique_ptr<Platform> make_platform() { return nullptr; }

}  // namespace portformance
