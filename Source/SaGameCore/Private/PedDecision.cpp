// CDecisionMakerTypes, CDecision and CDecisionSimple of gta_sa.exe 1.0 US, from the disassembly.
#include "PedDecision.h"

#include <cstdlib>
#include <iterator>
#include <vector>

namespace sa {
namespace {

// The lines of a text file the way CFileLoader::LoadLine hands them out.
std::vector<std::string_view> Lines(std::string_view text) {
    std::vector<std::string_view> lines;
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        lines.push_back(line);
        if (end == std::string_view::npos) {
            break;
        }
        text.remove_prefix(end + 1);
    }
    return lines;
}

// The numbers of a line: CFileLoader::LoadLine turns commas into spaces and sscanf reads %d / %f.
std::vector<double> Numbers(std::string_view line) {
    std::vector<double> numbers;
    std::string token;
    const auto flush = [&] {
        if (!token.empty()) {
            numbers.push_back(std::strtod(token.c_str(), nullptr));
            token.clear();
        }
    };
    for (const char ch : line) {
        if (ch == ',' || ch == ' ' || ch == '\t') {
            flush();
        } else {
            token.push_back(ch);
        }
    }
    flush();
    return numbers;
}

}

std::int32_t MakeSimpleDecision(const std::array<std::int32_t, 6>& tasks, const std::array<float, 6>& chances,
                                std::int32_t seek, CrtRandom& random, std::int32_t* index) {
    std::int32_t task = ped_task::None, chosen = -1;
    if (seek != -1) {
        for (std::int32_t i = 0; i < 6; ++i) {
            if (tasks[static_cast<std::size_t>(i)] == seek) {
                // 0x6007DC: the task is stored through a 16-bit register.
                task = static_cast<std::int16_t>(tasks[static_cast<std::size_t>(i)]);
                chosen = i;
                break;
            }
        }
    }
    if (task == ped_task::None) {
        chosen = -1;
        const float roll = static_cast<float>(random.Next()) * 3.0518509e-05f; // 1 / 32767 (0x858C7C)
        for (std::int32_t i = 0; i < 6; ++i) {
            if (roll <= chances[static_cast<std::size_t>(i)]) {
                task = static_cast<std::int16_t>(tasks[static_cast<std::size_t>(i)]);
                chosen = i;
                break;
            }
        }
    }
    if (index) {
        *index = chosen;
    }
    return task;
}

std::int32_t MakeDecision(const PedDecision& decision, PedEventSource source, bool inVehicle, std::int32_t avoid1,
                          std::int32_t avoid2, std::int32_t avoid3, std::int32_t seek, CrtRandom& random) {
    // The choices with a probability for this source, a task that is not avoided and the flag
    // of the ped's situation; the rest of the six slots stay "no task" with no probability.
    std::array<std::int32_t, 6> tasks{200, 200, 200, 200, 200, 200};
    std::array<std::uint8_t, 6> probabilities{};
    std::size_t count = 0;
    for (std::size_t i = 0; i < 6; ++i) {
        const std::uint8_t probability = decision.probabilities[i][static_cast<std::size_t>(source)];
        const std::int32_t task = decision.tasks[i];
        if (probability == 0 || task == -1 || task == avoid1 || task == avoid2 || task == avoid3 ||
            !decision.allowed[i][inVehicle ? 1 : 0]) {
            continue;
        }
        tasks[count] = task;
        probabilities[count] = probability;
        ++count;
    }
    if (count == 0) {
        return ped_task::None;
    }
    // CDecisionSimple::Set, inlined at 0x60418D: the running sum, then each divided by the total.
    std::array<float, 6> chances{};
    float sum = 0.0f;
    for (std::size_t i = 0; i < 6; ++i) {
        sum += static_cast<float>(probabilities[i]);
        chances[i] = sum;
    }
    const float inverse = 1.0f / sum;
    for (float& chance : chances) {
        chance = inverse * chance;
    }
    return MakeSimpleDecision(tasks, chances, seek, random);
}

bool PedDecisionMakers::LoadEventIndices(std::string_view text, std::string* error) {
    eventIndices.fill(0);
    std::int32_t next = 0;
    for (const std::string_view line : Lines(text)) {
        if (line.empty()) {
            continue; // 0x5BBA5A: an empty line or a lone line feed
        }
        // sscanf(line, "%s %d", name, &id).
        const std::size_t space = line.find_first_of(" \t");
        if (space == std::string_view::npos) {
            continue;
        }
        const std::vector<double> numbers = Numbers(line.substr(space));
        if (numbers.empty()) {
            continue;
        }
        const std::int32_t id = static_cast<std::int32_t>(numbers.front());
        if (id < 0 || id >= ped_event::Total) {
            if (error) {
                *error = "PedEvent.txt names an event outside the table";
            }
            return false;
        }
        eventIndices[static_cast<std::size_t>(id)] = next++;
    }
    if (next == 0 || next > static_cast<std::int32_t>(PedDecisionMaker::kDecisions)) {
        if (error) {
            *error = "PedEvent.txt does not list 1..41 events";
        }
        return false;
    }
    return true;
}

bool PedDecisionMakers::LoadDecisionMaker(std::string_view text, PedDecisionMaker& out, std::string* error) const {
    const std::vector<std::string_view> lines = Lines(text);
    for (std::size_t n = 1; n < lines.size(); ++n) { // the first line is skipped
        const std::vector<double> numbers = Numbers(lines[n]);
        if (numbers.empty()) {
            continue;
        }
        if (numbers.size() < 2 + 6 * 13) {
            if (error) {
                *error = "a decision line has fewer than six choices";
            }
            return false;
        }
        const std::int32_t event = static_cast<std::int32_t>(numbers[0]);
        if (event < 0 || event >= ped_event::Total) {
            if (error) {
                *error = "a decision line names an event outside the table";
            }
            return false;
        }
        PedDecision& decision = out.decisions[static_cast<std::size_t>(eventIndices[static_cast<std::size_t>(event)])];
        decision = PedDecision{}; // SetDefault
        for (std::size_t i = 0; i < 6; ++i) {
            const double* choice = &numbers[2 + i * 13];
            decision.tasks[i] = static_cast<std::int32_t>(choice[0]);
            // The file's order is friend, threat, player, neutral; CDecision::Set (0x600570)
            // keeps the low byte of the truncated value.
            const auto byte = [](double value) {
                return static_cast<std::uint8_t>(static_cast<std::int32_t>(static_cast<float>(value)));
            };
            decision.probabilities[i][static_cast<std::size_t>(PedEventSource::Friend)] = byte(choice[1]);
            decision.probabilities[i][static_cast<std::size_t>(PedEventSource::Threat)] = byte(choice[2]);
            decision.probabilities[i][static_cast<std::size_t>(PedEventSource::Player)] = byte(choice[3]);
            decision.probabilities[i][static_cast<std::size_t>(PedEventSource::Neutral)] = byte(choice[4]);
            decision.allowed[i][1] = static_cast<std::int32_t>(choice[5]) != 0;
            decision.allowed[i][0] = static_cast<std::int32_t>(choice[6]) != 0;
        }
    }
    return true;
}

bool PedDecisionMakers::LoadDefaults(const std::function<bool(std::string_view name, std::string& text)>& read,
                                     std::string* error) {
    loaded = false;
    makers = {};
    defaultRandom = defaultMission = defaultPlayer = PedDecisionMaker{};
    const auto load = [&](std::string_view name, PedDecisionMaker& out) {
        std::string text;
        return !read(name, text) || LoadDecisionMaker(text, out, error);
    };
    if (!load("RANDOM.ped", defaultRandom) || !load("m_norm.ped", defaultMission) || !load("m_plyr.ped", defaultPlayer)) {
        return false;
    }
    // AddDecisionMaker (0x607050) fills the first free slot of the ped half of the table.
    static constexpr std::string_view kSlots[] = {"GangMbr.ped", "Cop.ped", "R_Norm.ped", "R_Tough.ped",
                                                  "R_Weak.ped", "Fireman.ped", "m_empty.ped", "Indoors.ped"};
    for (std::size_t slot = 0; slot < std::size(kSlots); ++slot) {
        if (!load(kSlots[slot], makers[slot])) {
            return false;
        }
    }
    loaded = true;
    return true;
}

std::int32_t PedDecisionMakers::MakeDecision(std::int32_t decisionMakerType, bool createdByMission, std::int32_t eventType,
                                             PedEventSource source, bool inVehicle, std::int32_t avoid1,
                                             std::int32_t avoid2, std::int32_t avoid3, std::int32_t seek,
                                             CrtRandom& random) const {
    if (eventType < 0 || eventType >= ped_event::Total) {
        return ped_task::None;
    }
    const std::size_t index = static_cast<std::size_t>(eventIndices[static_cast<std::size_t>(eventType)]);
    const PedDecisionMaker* maker = nullptr;
    if (decisionMakerType == kPlayer) {
        maker = &defaultPlayer;
    } else if (decisionMakerType == kDefault) {
        maker = createdByMission ? &defaultMission : &defaultRandom;
    } else if (decisionMakerType >= 0 && static_cast<std::size_t>(decisionMakerType) < kTypes) {
        maker = &makers[static_cast<std::size_t>(decisionMakerType)];
    } else {
        return ped_task::None;
    }
    return sa::MakeDecision(maker->decisions[index], source, inVehicle, avoid1, avoid2, avoid3, seek, random);
}

}
