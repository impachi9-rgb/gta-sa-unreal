// The script peds' task records and sequences (ScriptPedTasks.h), from the command cases of
// gta_sa.exe 1.0 US named in the header.
#include "ScriptPedTasks.h"

namespace sa {

ScriptPedTask GoStraightToCoordTask(const Vector3& point, std::int32_t moveState, std::int32_t milliseconds) {
    ScriptPedTask task;
    task.command = 0x05D3;
    task.kind = ScriptTaskKind::GoToPoint;
    task.point = point;
    task.moveState = moveState;
    task.radius = 0.5f;
    task.milliseconds = milliseconds == -2 ? -1 : milliseconds == -1 ? 20000 : milliseconds;
    return task;
}

std::int32_t ScriptTaskSequences::Open() {
    for (std::int32_t slot = 0; slot < kSequences; ++slot) {
        if (!slots_[static_cast<std::size_t>(slot)].used) {
            slots_[static_cast<std::size_t>(slot)] = Sequence{true, {}, false};
            open_ = slot;
            return slot;
        }
    }
    return -1;
}

bool ScriptTaskSequences::Add(const ScriptPedTask& task) {
    if (open_ < 0) {
        return false;
    }
    Sequence& sequence = slots_[static_cast<std::size_t>(open_)];
    if (static_cast<int>(sequence.tasks.size()) >= kTasks) {
        return false;
    }
    sequence.tasks.push_back(task);
    return true;
}

void ScriptTaskSequences::Close(std::int32_t slot) {
    if (slot == open_) {
        open_ = -1;
    }
}

void ScriptTaskSequences::Clear(std::int32_t slot) {
    if (slot >= 0 && slot < kSequences) {
        slots_[static_cast<std::size_t>(slot)] = Sequence{};
        if (slot == open_) {
            open_ = -1;
        }
    }
}

void ScriptTaskSequences::SetRepeat(std::int32_t slot, bool repeat) {
    if (slot >= 0 && slot < kSequences) {
        slots_[static_cast<std::size_t>(slot)].repeat = repeat;
    }
}

const ScriptTaskSequences::Sequence* ScriptTaskSequences::Find(std::int32_t slot) const {
    if (slot < 0 || slot >= kSequences || !slots_[static_cast<std::size_t>(slot)].used) {
        return nullptr;
    }
    return &slots_[static_cast<std::size_t>(slot)];
}

void ScriptPedTaskState::Give(const ScriptPedTask& task, std::uint32_t timeMs) {
    tasks_.assign(1, task);
    sequence_ = repeat_ = false;
    index_ = 0;
    command_ = task.command;
    given_ = start_ = timeMs;
}

void ScriptPedTaskState::GiveSequence(const ScriptTaskSequences::Sequence& sequence, std::uint32_t timeMs) {
    tasks_ = sequence.tasks;
    sequence_ = true;
    repeat_ = sequence.repeat;
    index_ = tasks_.empty() ? -1 : 0;
    command_ = 0x0618;
    given_ = start_ = timeMs;
    if (tasks_.empty()) {
        command_ = -1;
    }
}

void ScriptPedTaskState::Clear() {
    tasks_.clear();
    sequence_ = repeat_ = false;
    index_ = -1;
    command_ = -1;
}

std::int32_t ScriptPedTaskState::Status(std::int32_t command, std::uint32_t timeMs) const {
    if (command_ < 0 || command != command_) {
        return 7;
    }
    return timeMs == given_ ? 0 : 1;
}

std::int32_t ScriptPedTaskState::SequenceProgress() const {
    return sequence_ ? index_ : -1;
}

const ScriptPedTask* ScriptPedTaskState::Current() const {
    if (index_ < 0 || index_ >= static_cast<std::int32_t>(tasks_.size())) {
        return nullptr;
    }
    return &tasks_[static_cast<std::size_t>(index_)];
}

void ScriptPedTaskState::Finish(std::uint32_t timeMs) {
    if (!Current()) {
        return;
    }
    ++index_;
    start_ = timeMs;
    if (index_ >= static_cast<std::int32_t>(tasks_.size())) {
        if (sequence_ && repeat_) {
            index_ = 0;
        } else {
            Clear();
        }
    }
}

bool ScriptPedTaskState::TimedOut(std::uint32_t timeMs) const {
    const ScriptPedTask* task = Current();
    return task && task->milliseconds >= 0 && timeMs - start_ >= static_cast<std::uint32_t>(task->milliseconds);
}

bool ScriptGoToPointReached(const Vector3& position, const Vector3& point, float radius) {
    const float dx = point.x - position.x;
    const float dy = point.y - position.y;
    return dx * dx + dy * dy <= radius * radius;
}

}
