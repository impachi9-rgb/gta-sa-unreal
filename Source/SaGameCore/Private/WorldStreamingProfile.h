// StreamingStepProfile's scope timer (bug 280): diagnostics only, not in the executable.
#pragma once

#include "WorldStreaming.h"

#include <chrono>

namespace sa {

class StreamingProfileScope {
public:
    StreamingProfileScope(WorldStreaming& streaming, StreamingStepProfile::Part part)
        : slot_(streaming.profiling_ ? &streaming.profile_.ms[part] : nullptr) {
        if (slot_) {
            start_ = std::chrono::steady_clock::now();
        }
    }
    ~StreamingProfileScope() {
        if (slot_) {
            *slot_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_).count();
        }
    }
    StreamingProfileScope(const StreamingProfileScope&) = delete;
    StreamingProfileScope& operator=(const StreamingProfileScope&) = delete;

private:
    double* slot_;
    std::chrono::steady_clock::time_point start_{};
};

}
