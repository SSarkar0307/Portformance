#pragma once

#include <unistd.h>

#include <cstdlib>

namespace portformance::testing {

// Turns root into an ordinary user while it exists.
class WithoutPrivileges {
public:
    // The saved IDs stay at 0, which allows going back.
    WithoutPrivileges()
        : ok_(setregid(kNobody, 0) == 0 && setegid(kNobody) == 0 && setreuid(kNobody, 0) == 0 &&
              seteuid(kNobody) == 0) {}
    ~WithoutPrivileges() {
        // Carrying on as the wrong user would make later tests meaningless.
        if (seteuid(0) != 0 || setreuid(0, 0) != 0 || setregid(0, 0) != 0) std::abort();
    }
    WithoutPrivileges(const WithoutPrivileges&) = delete;
    WithoutPrivileges& operator=(const WithoutPrivileges&) = delete;

    bool ok() const { return ok_; }

private:
    static constexpr unsigned kNobody = 65534;
    bool ok_;
};

}  // namespace portformance::testing
