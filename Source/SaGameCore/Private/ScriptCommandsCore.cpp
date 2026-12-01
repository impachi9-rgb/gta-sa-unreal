// Control flow, variables, maths, timers and text labels: the cases of
// CRunningScript::ProcessCommands0To99 (0x465E60) and the few later commands that only touch
// the VM, ported from the gta_sa.exe 1.0 US disassembly. Each handler reads its parameters in
// the executable's order (tools/scm_exe_commands.py prints it).
#include "ScriptVm.h"

#include <bit>
#include <cstring>

namespace sa::scm {
namespace {

using R = OpcodeResult;

std::int32_t P(ScriptVm& vm, int i) { return vm.scriptParams[i]; }
float PF(ScriptVm& vm, int i) { return std::bit_cast<float>(vm.scriptParams[i]); }

// _ftol (0x821B40): truncation through a 64-bit integer, low 32 bits kept.
std::int32_t Ftol(float value) {
    if (!(value > -9.2233720368547758e18f && value < 9.2233720368547758e18f)) {
        return 0; // The x87 integer indefinite value's low half.
    }
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(value))));
}

std::int32_t Wrap(std::int64_t value) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(value)));
}

// The integer division the executable does with idiv: a zero divisor or INT_MIN / -1 raises a
// divide error there; here the script faults.
bool Divide(ScriptVm& vm, RunningScript& s, std::int32_t a, std::int32_t b, std::int32_t& out) {
    if (b == 0 || (a == INT32_MIN && b == -1)) {
        vm.Fault(s, "integer division error");
        return false;
    }
    out = a / b;
    return true;
}

enum class Op { Set, Add, Sub, Mul, Div };

// 0x0004..0x0017: var op= value (V C1). Even commands are integers, odd ones floats.
R VarByValue(ScriptVm& vm, RunningScript& s, int command) {
    const VarRef var = vm.GetPointerToScriptVariable(s);
    vm.CollectParameters(s, 1);
    const Op op = command <= 0x07 || command == 0x04AE || command == 0x04AF ? Op::Set : command <= 0x0B ? Op::Add : command <= 0x0F ? Op::Sub
        : command <= 0x13 ? Op::Mul : Op::Div;
    if (op == Op::Set) {
        vm.SetInt(var, P(vm, 0)); // The 32 bits are moved, for floats too.
        return R::Continue;
    }
    if (command % 2 == 0) {
        const std::int32_t a = vm.GetInt(var);
        const std::int32_t b = P(vm, 0);
        std::int32_t r = b;
        switch (op) {
        case Op::Set: r = b; break;
        case Op::Add: r = Wrap(std::int64_t{a} + b); break;
        case Op::Sub: r = Wrap(std::int64_t{a} - b); break;
        case Op::Mul: r = Wrap(std::int64_t{a} * b); break;
        case Op::Div: if (!Divide(vm, s, a, b, r)) return R::Wait; break;
        }
        vm.SetInt(var, r);
    } else {
        const float a = vm.GetFloat(var);
        const float b = PF(vm, 0);
        float r = b;
        switch (op) {
        case Op::Set: r = b; break;
        case Op::Add: r = a + b; break;
        case Op::Sub: r = a - b; break;
        case Op::Mul: r = a * b; break;
        case Op::Div: r = a / b; break;
        }
        vm.SetFloat(var, r);
    }
    return R::Continue;
}

// 0x0058..0x0077: a op= b (V V), integers on even, floats on odd commands.
R VarByVar(ScriptVm& vm, RunningScript& s, int command) {
    const VarRef a = vm.GetPointerToScriptVariable(s);
    const VarRef b = vm.GetPointerToScriptVariable(s);
    const Op op = command <= 0x5F ? Op::Add : command <= 0x67 ? Op::Sub : command <= 0x6F ? Op::Mul : Op::Div;
    if (command % 2 == 0) {
        const std::int32_t x = vm.GetInt(a);
        const std::int32_t y = vm.GetInt(b);
        std::int32_t r = 0;
        switch (op) {
        case Op::Add: r = Wrap(std::int64_t{x} + y); break;
        case Op::Sub: r = Wrap(std::int64_t{x} - y); break;
        case Op::Mul: r = Wrap(std::int64_t{x} * y); break;
        default: if (!Divide(vm, s, x, y, r)) return R::Wait; break;
        }
        vm.SetInt(a, r);
    } else {
        const float x = vm.GetFloat(a);
        const float y = vm.GetFloat(b);
        float r = 0.0f;
        switch (op) {
        case Op::Add: r = x + y; break;
        case Op::Sub: r = x - y; break;
        case Op::Mul: r = x * y; break;
        default: r = x / y; break;
        }
        vm.SetFloat(a, r);
    }
    return R::Continue;
}

// Comparisons 0x0018..0x0046. Layout: V C1 (var against a number), C1 V (number against a
// var) or V V. The x87 tests (test ah,41h / 01h / 44h) give false for unordered values, as
// C++ comparisons do.
enum class Cmp { Greater, GreaterEqual, Equal };

R Compare(ScriptVm& vm, RunningScript& s, int command) {
    Cmp cmp;
    bool isFloat;
    int layout; // 0: V C1, 1: C1 V, 2: V V
    int base;
    if (command <= 0x37) {
        cmp = command <= 0x27 ? Cmp::Greater : Cmp::GreaterEqual;
        base = command <= 0x27 ? 0x18 : 0x28;
        const int k = command - base;  // 0..15
        isFloat = k >= 8;
        const int j = k % 8;
        layout = j < 2 ? 0 : j < 4 ? 1 : 2;
    } else if (command <= 0x3C) {
        cmp = Cmp::Equal;
        isFloat = false;
        layout = command <= 0x39 ? 0 : 2;
    } else {
        cmp = Cmp::Equal;
        isFloat = true;
        layout = command <= 0x43 ? 0 : 2;
    }
    std::int32_t lhs = 0;
    std::int32_t rhs = 0;
    if (layout == 0) {
        const VarRef var = vm.GetPointerToScriptVariable(s);
        vm.CollectParameters(s, 1);
        lhs = vm.GetInt(var);
        rhs = P(vm, 0);
    } else if (layout == 1) {
        vm.CollectParameters(s, 1);
        const VarRef var = vm.GetPointerToScriptVariable(s);
        lhs = P(vm, 0);
        rhs = vm.GetInt(var);
    } else {
        const VarRef a = vm.GetPointerToScriptVariable(s);
        const VarRef b = vm.GetPointerToScriptVariable(s);
        lhs = vm.GetInt(a);
        rhs = vm.GetInt(b);
    }
    bool result;
    if (isFloat) {
        const float x = std::bit_cast<float>(lhs);
        const float y = std::bit_cast<float>(rhs);
        result = cmp == Cmp::Greater ? x > y : cmp == Cmp::GreaterEqual ? x >= y : x == y;
    } else {
        result = cmp == Cmp::Greater ? lhs > rhs : cmp == Cmp::GreaterEqual ? lhs >= rhs : lhs == rhs;
    }
    vm.UpdateCompareFlag(s, result);
    return R::Continue;
}

R Nop(ScriptVm&, RunningScript&, int) { return R::Continue; }

// 0x0001: WAIT ms.
R Wait(ScriptVm& vm, RunningScript& s, int) {
    vm.CollectParameters(s, 1);
    s.wakeTime = vm.Host().timeInMilliseconds() + static_cast<std::uint32_t>(P(vm, 0));
    return R::Wait;
}

// 0x0002: GOTO label.
R Goto(ScriptVm& vm, RunningScript& s, int) {
    vm.CollectParameters(s, 1);
    vm.UpdatePC(s, P(vm, 0));
    return R::Continue;
}

// 0x004D: GOTO_IF_FALSE label.
R GotoIfFalse(ScriptVm& vm, RunningScript& s, int) {
    vm.CollectParameters(s, 1);
    if (!s.condResult) {
        vm.UpdatePC(s, P(vm, 0));
    }
    return R::Continue;
}

// 0x004E: TERMINATE_THIS_SCRIPT.
R Terminate(ScriptVm& vm, RunningScript& s, int) {
    if (s.isMission) {
        vm.alreadyRunningAMissionScript = false;
    }
    vm.RemoveScriptFromList(s, vm.activeScripts);
    vm.AddScriptToList(s, vm.idleScripts);
    vm.ShutdownThisScript(s);
    return R::Wait;
}

// 0x004F: START_NEW_SCRIPT label, args... A negative label is replaced by the handler's
// command argument (79) in the executable: the new script starts at script space offset 79.
R StartNewScriptCommand(ScriptVm& vm, RunningScript& s, int command) {
    vm.CollectParameters(s, 1);
    std::int32_t label = P(vm, 0);
    if (label < 0) {
        label = command;
    }
    RunningScript* started = vm.StartNewScript(static_cast<std::uint32_t>(label));
    if (!started) {
        vm.Fault(s, "START_NEW_SCRIPT without an idle script");
        return R::Wait;
    }
    vm.ReadParametersForNewlyStartedScript(s, *started);
    return R::Continue;
}

// 0x0050: GOSUB label.
R Gosub(ScriptVm& vm, RunningScript& s, int) {
    vm.CollectParameters(s, 1);
    if (s.stackDepth >= kMaxStackDepth) {
        vm.Fault(s, "GOSUB stack overflow");
        return R::Wait;
    }
    s.ipStack[s.stackDepth++] = s.ip;
    vm.UpdatePC(s, P(vm, 0));
    return R::Continue;
}

// 0x0051: RETURN.
R Return(ScriptVm& vm, RunningScript& s, int) {
    if (s.stackDepth == 0) {
        vm.Fault(s, "RETURN with an empty stack");
        return R::Wait;
    }
    s.ip = s.ipStack[--s.stackDepth];
    return R::Continue;
}

// 0x0078..0x0083: var += (or -=) CTimer::ms_fTimeStep * value.
R Timed(ScriptVm& vm, RunningScript& s, int command) {
    const bool subtract = command >= 0x7E;
    const int k = command - (subtract ? 0x7E : 0x78);
    const VarRef var = vm.GetPointerToScriptVariable(s);
    float value;
    if (k < 2) {
        vm.CollectParameters(s, 1);
        value = PF(vm, 0);
    } else {
        value = vm.GetFloat(vm.GetPointerToScriptVariable(s));
    }
    const float step = vm.Host().timeStep() * value;
    const float a = vm.GetFloat(var);
    vm.SetFloat(var, subtract ? a - step : a + step);
    return R::Continue;
}

// 0x0084..0x008B: a = b, the 32 bits copied.
R Copy(ScriptVm& vm, RunningScript& s, int) {
    const VarRef a = vm.GetPointerToScriptVariable(s);
    const VarRef b = vm.GetPointerToScriptVariable(s);
    vm.SetInt(a, vm.GetInt(b));
    return R::Continue;
}

// 0x008C..0x0093: even commands int = (int)float, odd ones float = (float)int.
R Convert(ScriptVm& vm, RunningScript& s, int command) {
    const VarRef a = vm.GetPointerToScriptVariable(s);
    const VarRef b = vm.GetPointerToScriptVariable(s);
    if (command % 2 == 0) {
        vm.SetInt(a, Ftol(vm.GetFloat(b)));
    } else {
        vm.SetFloat(a, static_cast<float>(vm.GetInt(b)));
    }
    return R::Continue;
}

// 0x0094..0x0097: ABS. INT_MIN stays INT_MIN; a float is negated only when below zero.
R Abs(ScriptVm& vm, RunningScript& s, int command) {
    const VarRef var = vm.GetPointerToScriptVariable(s);
    if (command <= 0x95) {
        const std::int32_t v = vm.GetInt(var);
        vm.SetInt(var, v < 0 ? Wrap(-std::int64_t{v}) : v);
    } else {
        // Only a value below zero is negated (fchs); -0.0 and NaN keep their bits. Written as a
        // branch because `v < 0 ? -v : v` may compile to a sign-clearing fabs.
        const float v = vm.GetFloat(var);
        if (v < 0.0f) {
            vm.SetFloat(var, -v);
        }
    }
    return R::Continue;
}

// 0x0098: GENERATE_RANDOM_FLOAT: rand() four times, the last one times 1/65536 (0x859D5C).
R RandomFloat(ScriptVm& vm, RunningScript& s, int) {
    const VarRef var = vm.GetPointerToScriptVariable(s);
    std::int32_t r = 0;
    for (int i = 0; i < 4; ++i) {
        r = vm.Host().random();
    }
    vm.SetFloat(var, static_cast<float>(r) * std::bit_cast<float>(0x37800000u));
    return R::Continue;
}

// 0x0099: GENERATE_RANDOM_INT: one rand().
R RandomInt(ScriptVm& vm, RunningScript& s, int) {
    const VarRef var = vm.GetPointerToScriptVariable(s);
    vm.SetInt(var, vm.Host().random());
    return R::Continue;
}

// 0x00D6: ANDOR. 1..8 start an AND chain (true so far), 21..28 an OR chain (false so far),
// 0 a single condition; other values are stored and leave the flag.
R AndOr(ScriptVm& vm, RunningScript& s, int) {
    vm.CollectParameters(s, 1);
    const auto value = static_cast<std::uint16_t>(P(vm, 0));
    s.andOrState = value;
    if (value == 0) {
        s.condResult = false;
    } else if (value >= 1 && value <= 8) {
        s.andOrState = static_cast<std::uint16_t>(value + 1);
        s.condResult = true;
    } else if (value >= 21 && value <= 28) {
        s.andOrState = static_cast<std::uint16_t>(value + 1);
        s.condResult = false;
    }
    return R::Continue;
}

// 0x03A4: SCRIPT_NAME: the label in lower case (A-Z only), copied with strncpy.
R ScriptName(ScriptVm& vm, RunningScript& s, int) {
    char label[8]{};
    vm.ReadTextLabelFromScript(s, label, 8);
    for (char& c : label) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + 0x20);
        }
    }
    std::size_t i = 0;
    for (; i < 8 && label[i] != '\0'; ++i) {
        s.name[i] = label[i];
    }
    for (; i < 8; ++i) {
        s.name[i] = '\0';
    }
    return R::Continue;
}

// 0x05A9/0x05AA (8 bytes) and 0x06D1/0x06D2 (16 bytes): var = text label, with strncpy.
R SetTextLabel(ScriptVm& vm, RunningScript& s, int command) {
    const std::size_t size = command >= 0x06D1 ? 16 : 8;
    const VarRef var = vm.GetPointerToScriptVariable(s);
    char label[16]{};
    vm.ReadTextLabelFromScript(s, label, static_cast<std::uint8_t>(size));
    if (char* dst = vm.VarBytes(var, size)) {
        std::size_t i = 0;
        for (; i < size && label[i] != '\0'; ++i) {
            dst[i] = label[i];
        }
        for (; i < size; ++i) {
            dst[i] = '\0';
        }
    }
    return R::Continue;
}

// 0x05AD/0x05AE: IS_TEXT_LABEL_EQUAL: strncmp over 8 bytes (0x8214D0), case-sensitive.
R TextLabelEqual(ScriptVm& vm, RunningScript& s, int) {
    const VarRef var = vm.GetPointerToScriptVariable(s);
    char label[8]{};
    vm.ReadTextLabelFromScript(s, label, 8);
    bool equal = false;
    if (const char* text = vm.VarBytes(var, 8)) {
        equal = std::strncmp(text, label, 8) == 0;
    }
    vm.UpdateCompareFlag(s, equal);
    return R::Continue;
}

// 0x0871: SWITCH_START value, numberOfCases, hasDefault, defaultLabel, 7 x (value, label).
// 0x0872: SWITCH_CONTINUED 9 x (value, label). Case 0x47176C.
R Switch(ScriptVm& vm, RunningScript& s, int command) {
    std::uint8_t count;
    if (command == 0x0871) {
        vm.CollectParameters(s, 4);
        vm.valueToCheckInSwitchStatement = P(vm, 0);
        vm.numberOfEntriesStillToReadForSwitch = static_cast<std::uint16_t>(P(vm, 1) * 2);
        vm.switchDefaultExists = P(vm, 2) != 0;
        vm.switchDefaultAddress = P(vm, 3);
        count = 14;
    } else {
        count = 18;
    }
    vm.CollectParameters(s, count);
    if (vm.numberOfEntriesStillToReadForSwitch > count) {
        for (int i = 0; i < count; i += 2) {
            vm.AddToSwitchJumpTable(P(vm, i), P(vm, i + 1));
        }
        vm.numberOfEntriesStillToReadForSwitch = static_cast<std::uint16_t>(vm.numberOfEntriesStillToReadForSwitch - count);
        if (vm.numberOfEntriesStillToReadForSwitch != 0) {
            return R::Continue;
        }
    } else {
        for (int i = 0; i < vm.numberOfEntriesStillToReadForSwitch; i += 2) {
            vm.AddToSwitchJumpTable(P(vm, i), P(vm, i + 1));
        }
        vm.numberOfEntriesStillToReadForSwitch = 0;
    }
    vm.UpdatePC(s, vm.UseSwitchJumpTable());
    return R::Continue;
}

}

void RegisterCoreCommands() {
    ScriptVm::Register(0x0000, Nop);
    ScriptVm::Register(0x0001, Wait);
    ScriptVm::Register(0x0002, Goto);
    for (int c = 0x0004; c <= 0x0017; ++c) {
        ScriptVm::Register(c, VarByValue);
    }
    for (int c = 0x0018; c <= 0x003C; ++c) {
        ScriptVm::Register(c, Compare);
    }
    for (int c = 0x0042; c <= 0x0046; ++c) {
        ScriptVm::Register(c, Compare);
    }
    ScriptVm::Register(0x004D, GotoIfFalse);
    ScriptVm::Register(0x004E, Terminate);
    ScriptVm::Register(0x004F, StartNewScriptCommand);
    ScriptVm::Register(0x0050, Gosub);
    ScriptVm::Register(0x0051, Return);
    for (int c = 0x0058; c <= 0x0077; ++c) {
        ScriptVm::Register(c, VarByVar);
    }
    for (int c = 0x0078; c <= 0x0083; ++c) {
        ScriptVm::Register(c, Timed);
    }
    for (int c = 0x0084; c <= 0x008B; ++c) {
        ScriptVm::Register(c, Copy);
    }
    for (int c = 0x008C; c <= 0x0093; ++c) {
        ScriptVm::Register(c, Convert);
    }
    for (int c = 0x0094; c <= 0x0097; ++c) {
        ScriptVm::Register(c, Abs);
    }
    ScriptVm::Register(0x0098, RandomFloat);
    ScriptVm::Register(0x0099, RandomInt);
    ScriptVm::Register(0x00D6, AndOr);
    ScriptVm::Register(0x03A4, ScriptName);
    ScriptVm::Register(0x04AE, VarByValue);   // SET_VAR_INT_TO_CONSTANT: V C1, as 0x0004
    ScriptVm::Register(0x04AF, VarByValue);
    ScriptVm::Register(0x05A9, SetTextLabel);
    ScriptVm::Register(0x05AA, SetTextLabel);
    ScriptVm::Register(0x05AD, TextLabelEqual);
    ScriptVm::Register(0x05AE, TextLabelEqual);
    ScriptVm::Register(0x06D1, SetTextLabel);
    ScriptVm::Register(0x06D2, SetTextLabel);
    ScriptVm::Register(0x0871, Switch);
    ScriptVm::Register(0x0872, Switch);
}

}
