#include "platform/platform.hpp"

namespace portformance {

// Used on systems that do not have an implementation yet.
std::unique_ptr<Platform> make_platform() { return nullptr; }

}  // namespace portformance
