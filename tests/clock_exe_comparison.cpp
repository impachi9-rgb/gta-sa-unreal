#include "GameClock.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

// sa::GameClock against the CClock functions of gta_sa.exe 1.0 US run in Unicorn
// (tools/prepare_clock_exe_oracle.py): the whole clock after each call, the call's result and the
// days-passed statistic, field for field. Argument: fixture file.
namespace {

using Clock = std::array<std::uint32_t, 14>; // the fields in the order the fixture writes them

void Load(sa::GameClock& clock, const Clock& c) {
    sa::ClockState& s = clock.State();
    s.seconds = static_cast<std::uint16_t>(c[0]);
    s.minutes = static_cast<std::uint8_t>(c[1]);
    s.hours = static_cast<std::uint8_t>(c[2]);
    s.day = static_cast<std::uint8_t>(c[3]);
    s.month = static_cast<std::uint8_t>(c[4]);
    s.weekday = static_cast<std::uint8_t>(c[5]);
    s.lastTick = c[6];
    s.millisecondsPerMinute = c[7];
    sa::StoredClock stored;
    stored.seconds = static_cast<std::uint16_t>(c[9]);
    stored.minutes = static_cast<std::uint8_t>(c[10]);
    stored.hours = static_cast<std::uint8_t>(c[11]);
    stored.day = static_cast<std::uint8_t>(c[12]);
    stored.month = static_cast<std::uint8_t>(c[13]);
    clock.SetStored(stored, c[8] != 0);
}

Clock Save(const sa::GameClock& clock) {
    const sa::ClockState& s = clock.State();
    const sa::StoredClock& stored = clock.Stored();
    return {s.seconds, s.minutes, s.hours, s.day, s.month, s.weekday, s.lastTick, s.millisecondsPerMinute,
            clock.HasStoredClock() ? 1u : 0u, stored.seconds, stored.minutes, stored.hours, stored.day,
            stored.month};
}

std::string Text(const Clock& c, std::uint32_t result, std::uint32_t stat) {
    std::ostringstream out;
    for (std::uint32_t v : c) {
        out << v << ' ';
    }
    out << result << ' ' << stat;
    return out.str();
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: clock_exe_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    int cases = 0, failed = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        const auto bar1 = line.find(" | ");
        const auto bar2 = line.find(" | ", bar1 + 3);
        if (bar1 == std::string::npos || bar2 == std::string::npos) {
            std::cerr << "bad fixture line: " << line << '\n';
            return 1;
        }
        std::istringstream head(line.substr(0, bar1)), before(line.substr(bar1 + 3, bar2 - bar1 - 3));
        const std::string expected = line.substr(bar2 + 3);
        std::string op;
        head >> op;
        std::uint32_t a[4]{};
        for (std::uint32_t& v : a) {
            head >> v;
        }
        Clock start{};
        for (std::uint32_t& v : start) {
            before >> v;
        }
        sa::GameClock clock;
        Load(clock, start);
        std::uint32_t result = 0, stat = 0;
        if (op == "init") {
            clock.Initialise(a[0], a[1]);
        } else if (op == "update") {
            sa::ClockControls controls;
            controls.faster = a[1] != 0;
            controls.alwaysMidnight = a[2] != 0;
            controls.orangeSky = a[3] != 0;
            stat = clock.Update(a[0], controls);
        } else if (op == "normalise") {
            clock.Normalise();
        } else if (op == "offset") {
            clock.OffsetDay(a[0] != 0);
        } else if (op == "set") {
            clock.SetTime(static_cast<std::uint8_t>(a[0]), static_cast<std::uint8_t>(a[1]),
                          static_cast<std::uint8_t>(a[2]), a[3]);
        } else if (op == "minutes") {
            result = clock.MinutesUntil(static_cast<std::uint8_t>(a[0]), static_cast<std::uint8_t>(a[1]));
        } else if (op == "range") {
            result = clock.IsTimeInRange(static_cast<std::uint8_t>(a[0]), static_cast<std::uint8_t>(a[1])) ? 1 : 0;
        } else if (op == "store") {
            clock.Store();
        } else if (op == "restore") {
            clock.Restore();
        } else {
            std::cerr << "unknown operation: " << line << '\n';
            return 1;
        }
        const std::string actual = Text(Save(clock), result, stat);
        ++cases;
        if (actual != expected) {
            if (++failed <= 10) {
                std::cerr << line << "\n  port: " << actual << '\n';
            }
        }
    }
    if (cases == 0) {
        std::cerr << "empty fixture\n";
        return 1;
    }
    std::cout << cases - failed << " of " << cases << " CClock cases match the executable\n";
    return failed == 0 ? 0 : 1;
}
