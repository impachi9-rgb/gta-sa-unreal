// Replays the follow-ped camera of a step trace (docs/notes/trace-recorder.ru.md) through the
// port's core alone: the ped's recorded position, heading and speed, the recorded pad, mouse
// and timer go into sa::FollowCamera, which starts from the recorded state of one step
// (FollowCamera::RestoreFollowPed), and the camera it computes is compared with the recorded
// one step by step. The ped's physics, the animations and the host do not take part, so a
// difference here is the camera's own; one that appears only in the game is not.
//
//   trace_follow_camera <trace> --from <step> --to <step> [--accel h] [--out <trace>]
//       [--collision-free] [--verbose]
//
// --accel: CCamera::m_fMouseAccelHorzntl for a version 1 trace (version 2 records it).
// --out: writes the trace with cam_* replaced by the core's, for tools/trace_compare.py.
// There is no world here: CameraColDetAndReact finds nothing in the way, so steps in which
// the original's camera was pushed in by a wall (cam_col_dist < 1 in version 2) differ.
#include "FollowCamera.h"
#include "PlayerControl.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct Trace {
    std::vector<std::string> header;
    std::vector<std::string> fields;
    std::map<std::string, int> column;
    std::vector<std::vector<std::string>> rows;

    bool Has(const char* name) const { return column.count(name) != 0; }
    float F(std::size_t row, const char* name) const {
        const auto it = column.find(name);
        return it == column.end() ? 0.f : std::strtof(rows[row][it->second].c_str(), nullptr);
    }
    int I(std::size_t row, const char* name) const {
        const auto it = column.find(name);
        return it == column.end() ? 0 : std::atoi(rows[row][it->second].c_str());
    }
    sa::Vector3 V(std::size_t row, const char* x, const char* y, const char* z) const {
        return {F(row, x), F(row, y), F(row, z)};
    }
};

bool Read(const char* path, Trace& trace) {
    std::ifstream file(path);
    if (!file) {
        return false;
    }
    std::string line;
    while (std::getline(file, line)) {
        if (line.rfind("#", 0) == 0) {
            trace.header.push_back(line);
            if (line.rfind("# fields ", 0) == 0) {
                std::istringstream words(line.substr(9));
                std::string word;
                while (words >> word) {
                    trace.column[word] = static_cast<int>(trace.fields.size());
                    trace.fields.push_back(word);
                }
            }
            continue;
        }
        std::istringstream words(line);
        std::vector<std::string> values;
        std::string word;
        while (words >> word) {
            values.push_back(word);
        }
        if (!values.empty() && values.size() == trace.fields.size()) {
            trace.rows.push_back(std::move(values));
        }
    }
    return !trace.rows.empty();
}

sa::ControllerState Pad(const Trace& trace, std::size_t row) {
    std::int16_t state[24];
    const int first = trace.column.at("pad_lx");
    for (int i = 0; i < 24; ++i) {
        state[i] = static_cast<std::int16_t>(std::atoi(trace.rows[row][first + i].c_str()));
    }
    sa::ControllerState out;
    static_assert(sizeof(out) == sizeof(state), "CControllerState is 24 int16");
    std::memcpy(&out, state, sizeof(state));
    return out;
}

std::string Float(float value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.9g", static_cast<double>(value));
    return text;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: trace_follow_camera <trace> --from <step> --to <step> [--accel h] [--out <trace>] [--verbose]\n";
        return 2;
    }
    int from = 0, to = -1;
    float accel = -1.f;
    const char* outPath = nullptr;
    bool verbose = false;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--from" && i + 1 < argc) {
            from = std::atoi(argv[++i]);
        } else if (arg == "--to" && i + 1 < argc) {
            to = std::atoi(argv[++i]);
        } else if (arg == "--accel" && i + 1 < argc) {
            accel = std::strtof(argv[++i], nullptr);
        } else if (arg == "--out" && i + 1 < argc) {
            outPath = argv[++i];
        } else if (arg == "--verbose") {
            verbose = true;
        }
    }
    Trace trace;
    if (!Read(argv[1], trace) || !trace.Has("cam_x") || !trace.Has("pad_lx") || !trace.Has("step")) {
        std::cerr << "not a step trace: " << argv[1] << '\n';
        return 2;
    }
    std::size_t first = trace.rows.size();
    for (std::size_t r = 0; r < trace.rows.size(); ++r) {
        if (trace.I(r, "step") == from) {
            first = r;
            break;
        }
    }
    if (first + 1 >= trace.rows.size()) {
        std::cerr << "no step " << from << " with a step after it\n";
        return 2;
    }
    const bool version2 = trace.Has("cam_alpha");
    if (accel < 0.f) {
        accel = version2 ? trace.F(first, "mouse_accel_h") : 0.0025f;
        if (!version2) {
            std::cerr << "version 1 trace without --accel: the game's default 0.0025 is taken\n";
        }
    }

    sa::FollowCamera camera;
    sa::FollowPedSnapshot snapshot;
    snapshot.source = trace.V(first, "cam_x", "cam_y", "cam_z");
    snapshot.front = trace.V(first, "cam_fx", "cam_fy", "cam_fz");
    snapshot.fov = trace.F(first, "cam_fov");
    if (version2) {
        snapshot.hasAngles = true;
        snapshot.alpha = trace.F(first, "cam_alpha");
        snapshot.alphaSpeed = trace.F(first, "cam_alpha_speed");
        snapshot.beta = trace.F(first, "cam_beta");
        snapshot.betaSpeed = trace.F(first, "cam_beta_speed");
        snapshot.pedZoom = static_cast<std::uint32_t>(trace.I(first, "cam_zoom"));
        snapshot.pedZoomSmoothed = trace.F(first, "cam_zoom_smoothed");
        snapshot.curDistForCam = trace.F(first, "cam_col_dist");
        snapshot.hasHistory = true;
        snapshot.history0 = trace.V(first, "cam_h0x", "cam_h0y", "cam_h0z");
        snapshot.history1 = trace.V(first, "cam_h1x", "cam_h1y", "cam_h1z");
        snapshot.lastDistance = trace.F(first, "cam_last_dist");
        snapshot.duckCamMotionFactor = trace.F(first, "cam_duck");
    }
    camera.RestoreFollowPed(snapshot, trace.V(first, "ped_x", "ped_y", "ped_z"), false);

    std::ofstream out;
    if (outPath) {
        out.open(outPath);
        for (const std::string& line : trace.header) {
            out << (line.rfind("# source", 0) == 0 ? "# source port core camera (trace_follow_camera)" : line) << '\n';
        }
    }
    sa::PadInput pad;
    pad.newState = Pad(trace, first);
    sa::Vector3 cameraForward = trace.Has("view_fx") ? trace.V(first, "view_fx", "view_fy", "view_fz") : snapshot.front;
    double worstSource = 0.0, worstFront = 0.0;
    int worstSourceStep = -1, worstFrontStep = -1, firstOff = -1, compared = 0, off = 0;
    for (std::size_t r = first + 1; r < trace.rows.size(); ++r) {
        const int step = trace.I(r, "step");
        if (to >= 0 && step > to) {
            break;
        }
        if (trace.I(r, "cam_mode") != 4 || trace.I(r, "ped_in_vehicle") != 0) {
            std::cerr << "step " << step << ": camera mode " << trace.I(r, "cam_mode") << ", the replay stops\n";
            break;
        }
        pad.Update(Pad(trace, r));
        sa::FollowCameraInputs in;
        in.timeStep = trace.F(r, "time_step");
        in.timeInMilliseconds = static_cast<std::uint32_t>(std::strtoul(trace.rows[r][trace.column.at("time_ms")].c_str(), nullptr, 10));
        in.mouseX = trace.F(r, "mouse_x");
        in.mouseY = trace.F(r, "mouse_y");
        in.mouseAccelHorizontal = version2 ? trace.F(r, "mouse_accel_h") : accel;
        if (version2) {
            in.mouseAccelVertical = trace.F(r, "mouse_accel_v");
            in.transitionState = trace.I(r, "cam_transition") != 0;
        }
        in.cameraForward = cameraForward;
        sa::FollowCameraPed ped;
        ped.position = trace.V(r, "ped_x", "ped_y", "ped_z");
        const float heading = trace.F(r, "ped_heading");
        // CPed::m_fCurrentRotation and the matrix (SetHeading after CalculateNewOrientation).
        ped.currentRotation = heading;
        ped.forward = {-std::sin(heading), std::cos(heading), 0.f};
        ped.moveSpeed = trace.V(r, "ped_vx", "ped_vy", "ped_vz");
        // bIsStanding is not recorded: a ped without vertical speed is taken to stand.
        ped.isStanding = std::fabs(ped.moveSpeed.z) < 0.01f;
        ped.duckLowersCamera = version2 && trace.I(r, "ped_duck") != 0;
        camera.UpdatePedZoom(0, in.timeStep);
        const sa::FollowCameraOutputs result = camera.ProcessFrame(pad, ped, in, nullptr);
        cameraForward = trace.Has("view_fx") ? trace.V(r, "view_fx", "view_fy", "view_fz") : result.front;
        const sa::Vector3 source = trace.V(r, "cam_x", "cam_y", "cam_z");
        const sa::Vector3 front = trace.V(r, "cam_fx", "cam_fy", "cam_fz");
        const double ds = std::sqrt(std::pow(source.x - result.source.x, 2) + std::pow(source.y - result.source.y, 2) +
                                    std::pow(source.z - result.source.z, 2));
        const double df = std::sqrt(std::pow(front.x - result.front.x, 2) + std::pow(front.y - result.front.y, 2) +
                                    std::pow(front.z - result.front.z, 2));
        ++compared;
        if (ds > 1e-3 || df > 1e-4) {
            ++off;
            if (firstOff < 0) {
                firstOff = step;
            }
        }
        if (ds > worstSource) {
            worstSource = ds;
            worstSourceStep = step;
        }
        if (df > worstFront) {
            worstFront = df;
            worstFrontStep = step;
        }
        if (verbose) {
            std::printf("%d src %.4f %.4f %.4f / %.4f %.4f %.4f  front %.5f %.5f %.5f / %.5f %.5f %.5f  mouse %g %g\n", step,
                        source.x, source.y, source.z, result.source.x, result.source.y, result.source.z, front.x, front.y,
                        front.z, result.front.x, result.front.y, result.front.z, in.mouseX, in.mouseY);
        }
        if (out) {
            std::vector<std::string> row = trace.rows[r];
            row[trace.column.at("cam_x")] = Float(result.source.x);
            row[trace.column.at("cam_y")] = Float(result.source.y);
            row[trace.column.at("cam_z")] = Float(result.source.z);
            row[trace.column.at("cam_fx")] = Float(result.front.x);
            row[trace.column.at("cam_fy")] = Float(result.front.y);
            row[trace.column.at("cam_fz")] = Float(result.front.z);
            row[trace.column.at("cam_fov")] = Float(result.fov);
            for (std::size_t i = 0; i < row.size(); ++i) {
                out << (i ? " " : "") << row[i];
            }
            out << '\n';
        }
    }
    std::printf("steps %d..%d: %d compared, %d beyond 1 mm / 1e-4, first at %d; source worst %.6f m at %d, front worst %.6f at %d\n",
                from + 1, to, compared, off, firstOff, worstSource, worstSourceStep, worstFront, worstFrontStep);
    return off == 0 ? 0 : 1;
}
