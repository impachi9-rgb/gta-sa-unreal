// The reporting shared by the ScriptWorld interfaces' neutral defaults.
#include "ScriptWorldBase.h"

#include <algorithm>

namespace sa::scm {

void ScriptWorldBase::Unimplemented(std::string_view area, std::string_view what) {
    std::string key = std::string(area) + "::" + std::string(what);
    if (std::find(reported_.begin(), reported_.end(), key) != reported_.end()) {
        return;
    }
    reported_.push_back(key);
    if (sink) {
        sink("not implemented by the host: " + key);
    }
}

}
