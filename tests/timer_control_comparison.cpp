#include "GameTimer.h"
#include <bit>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Row {
    std::istringstream input;
    explicit Row(const std::string& line) : input(line) {}
    std::uint64_t Read() {
        std::uint64_t value{};
        if (!(input >> value)) throw std::runtime_error("incomplete fixture");
        return value;
    }
    void Check(std::uint64_t actual) {
        const auto expected = Read();
        if (expected != actual) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(actual));
    }
};
std::vector<std::uint64_t> Values(const sa::TimerState& s) {
    return {s.timeInMilliseconds, s.timeInMillisecondsNonClipped, s.timeInMillisecondsPauseMode,
        s.previousTimeInMilliseconds, s.pPreviousTimeInMilliseconds, s.ppPreviousTimeInMilliseconds,
        s.pppPreviousTimeInMilliseconds, s.previousTimeInMillisecondsNonClipped, s.frameCounter,
        s.timerDivider, s.renderStartTime, std::bit_cast<std::uint32_t>(s.timeStep),
        std::bit_cast<std::uint32_t>(s.timeStepNonClipped), std::bit_cast<std::uint32_t>(s.oldTimeStep),
        std::bit_cast<std::uint32_t>(s.timeScale), std::bit_cast<std::uint32_t>(s.gameFps),
        s.userPause, s.codePause, s.timerActive, s.suspendCount, s.suspendStart};
}
void ReadState(Row& row, sa::TimerState& s) {
    s.timeInMilliseconds = static_cast<std::uint32_t>(row.Read());
    s.timeInMillisecondsNonClipped = static_cast<std::uint32_t>(row.Read());
    s.timeInMillisecondsPauseMode = static_cast<std::uint32_t>(row.Read());
    s.previousTimeInMilliseconds = static_cast<std::uint32_t>(row.Read());
    s.pPreviousTimeInMilliseconds = static_cast<std::uint32_t>(row.Read());
    s.ppPreviousTimeInMilliseconds = static_cast<std::uint32_t>(row.Read());
    s.pppPreviousTimeInMilliseconds = static_cast<std::uint32_t>(row.Read());
    s.previousTimeInMillisecondsNonClipped = static_cast<std::uint32_t>(row.Read());
    s.frameCounter = static_cast<std::uint32_t>(row.Read());
    s.timerDivider = static_cast<std::uint32_t>(row.Read());
    s.renderStartTime = row.Read();
    s.timeStep = std::bit_cast<float>(static_cast<std::uint32_t>(row.Read()));
    s.timeStepNonClipped = std::bit_cast<float>(static_cast<std::uint32_t>(row.Read()));
    s.oldTimeStep = std::bit_cast<float>(static_cast<std::uint32_t>(row.Read()));
    s.timeScale = std::bit_cast<float>(static_cast<std::uint32_t>(row.Read()));
    s.gameFps = std::bit_cast<float>(static_cast<std::uint32_t>(row.Read()));
    s.userPause = row.Read() != 0;
    s.codePause = row.Read() != 0;
    s.timerActive = row.Read() != 0;
    s.suspendCount = static_cast<std::uint32_t>(row.Read());
    s.suspendStart = row.Read();
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::size_t cases = 0;
    std::string line;
    constexpr int operations[] = {3, 4, 5, 7, 1, 1, 2, 2, 2, 0, 1, 2, 8, 1, 9, 2, 6, 1, 2, 5};
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            sa::GameTimer timer;
            ReadState(row, timer.MutableState());
            const auto timerSample = row.Read(), qpcSample = row.Read();
            std::uint64_t timerReads = 0, qpcReads = 0;
            std::vector<std::uint64_t> events;
            const auto sample = [&](std::uint64_t kind) {
                events.push_back(kind);
                const auto fields = Values(timer.State());
                events.insert(events.end(), fields.begin(), fields.end());
                return kind == 1 ? timerSample + timerReads++ * 0x10000000Full
                                 : qpcSample + qpcReads++ * 0x200000013ull;
            };
            for (std::size_t step = 0; step < 20; ++step) {
                if (step == 12) timer.MutableState().timerActive = true;
                std::uint32_t result = 0;
                switch (operations[step]) {
                case 0: timer.Shutdown(); break;
                case 1: timer.Suspend([&] { return sample(1); }); break;
                case 2: timer.Resume([&] { return sample(1); }); break;
                case 3: result = timer.GetCyclesPerMillisecond(); break;
                case 4: result = timer.GetCyclesPerFrame(); break;
                case 5: result = timer.GetCurrentTimeInCycles([&] { return sample(2); }); break;
                case 6: timer.Stop(); break;
                case 7: result = timer.IsSlowMotionActive(); break;
                case 8: timer.StartUserPause(); break;
                case 9: timer.EndUserPause(); break;
                }
                row.Check(result);
                for (auto value : Values(timer.State())) row.Check(value);
            }
            row.Check(events.size());
            for (auto value : events) row.Check(value);
            std::uint64_t extra;
            if (row.input >> extra) return 2;
            ++cases;
        }
    } catch (const std::exception& error) {
        std::cerr << "timer control mismatch case " << cases << ": " << error.what() << '\n';
        return 1;
    }
    if (cases != 2048) return 2;
    std::cout << "timer control comparison: 2048 scenarios, 40960 method calls, 0 mismatches\n";
}
