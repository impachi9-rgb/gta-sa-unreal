#include "AudioSmoothFades.h"
#include <bit>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace sa::smoothfades;
float F(std::uint32_t x) { return std::bit_cast<float>(x); }
std::uint32_t B(float x) { return std::bit_cast<std::uint32_t>(x); }
void ReadFloat(std::istream& in, float& f) { std::uint32_t value{}; in >> value; f = F(value); }
void ReadHeader(std::istream& in, Fader& f) {
    unsigned initialized{},active{},disabled{};
    in >> f.thread >> f.threadId >> initialized >> active >> f.numRequests >> f.lastRequest >> f.oldestRequest
       >> f.time >> disabled >> f.limit >> f.usedChannels;
    f.initialized = initialized != 0; f.active = active != 0; f.disabled = disabled != 0;
}
std::vector<std::int64_t> Header(const Fader& f) {
    return {f.thread,f.threadId,f.initialized,f.active,f.numRequests,f.lastRequest,f.oldestRequest,
            f.time,f.disabled,f.limit,f.usedChannels};
}
void ReadRequest(std::istream& in, Request& r) {
    in >> r.buffer;
    ReadFloat(in,r.start); ReadFloat(in,r.finish); ReadFloat(in,r.difference); ReadFloat(in,r.current);
    unsigned stop{},duration{};
    in >> stop >> duration >> r.state >> r.time;
    r.stop = stop != 0; r.duration = static_cast<std::uint16_t>(duration);
}
std::vector<std::int64_t> Values(const Request& r) {
    return {r.buffer,B(r.start),B(r.finish),B(r.difference),B(r.current),r.stop,r.duration,r.state,r.time};
}
std::uint32_t Hash(const Fader& f) {
    std::uint32_t hash = 2166136261u;
    for (const auto& r : f.requests) {
        for (const auto value : Values(r)) { hash = (hash^static_cast<std::uint32_t>(value))*16777619u; }
    }
    return hash;
}
struct Boundary final : Services {
    Fader* f{};
    std::array<std::uint32_t,5> env{};
    std::array<std::array<std::int32_t,4>,4> buffers{};
    std::uint32_t sleeps{};
    std::vector<std::int64_t> trace;
    void Emit(std::int32_t code, Identity identity = 0, std::uint32_t arg = 0) {
        trace.insert(trace.end(),{code,identity,arg,f->usedChannels,f->active,f->initialized,f->disabled,
                                 f->thread,f->threadId,f->time,Hash(*f)});
    }
    auto& Buffer(Identity id) { return buffers.at(id-1); }
    std::uint32_t Status(Identity id) override { Emit(1,id); return static_cast<std::uint32_t>(Buffer(id)[0]); }
    void Volume(Identity id, std::int32_t& volume) override { Emit(2,id); if (Buffer(id)[2]) { volume = Buffer(id)[1]; } }
    void SetVolume(Identity id, std::int32_t volume) override {
        Emit(3,id,static_cast<std::uint32_t>(volume)); Buffer(id)[1] = volume;
    }
    void StopBuffer(Identity id) override { Emit(4,id); Buffer(id)[0] &= ~1; }
    void AddRef(Identity id) override { Emit(5,id); ++Buffer(id)[3]; }
    void Release(Identity id) override { Emit(6,id); --Buffer(id)[3]; }
    Identity CreateSuspendedWorker(Fader& context, std::uint32_t& id) override {
        if (&context != f || &id != &f->threadId) { throw std::runtime_error("Worker binding"); }
        Emit(7);
        if (env[1] != 0xffffffffu) { id = env[2]; }
        return env[1];
    }
    void SetNormalPriority(Identity id) override { Emit(8,id,0); }
    void Resume(Identity id) override { Emit(9,id); }
    void Wait(Identity id, std::uint32_t ms) override { Emit(10,id,ms); }
    void Sleep(Fader& context, std::uint32_t ms) override { Emit(11,0,ms); if (++sleeps >= env[3]) { context.Stop(); } }
    std::uint32_t Milliseconds() override { Emit(12); return env[0]+sleeps*env[4]; }
};
}
int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        std::ifstream input(argv[1]);
        if (!input) { throw std::runtime_error("Missing smooth-fade fixture"); }
        unsigned cases{};
        std::int32_t op{},duration{};
        Identity buffer{};
        std::uint32_t finishBits{};
        unsigned stop{};
        while (input >> op >> buffer >> finishBits >> duration >> stop) {
            ++cases;
            Fader f;
            ReadHeader(input,f);
            Boundary s;
            s.f = &f;
            for (auto& value : s.env) { input >> value; }
            for (auto& state : s.buffers) { for (auto& value : state) { input >> value; } }
            for (auto& r : f.requests) { ReadRequest(input,r); }
            std::int64_t result = -2;
            switch (op) {
            case 0: f.InitialiseRequestSlots(); break;
            case 1: f.Start(s); break;
            case 2: f.Stop(); break;
            case 3: f.WaitForExit(s); break;
            case 4: f.CancelFade(buffer); break;
            case 5: result = f.RequestFade(buffer,F(finishBits),static_cast<std::int16_t>(duration),stop!=0,s); break;
            case 6: f.SetBufferVolume(buffer,F(finishBits),s); break;
            case 7: f.Service(s); break;
            case 8: result = f.Run(s); break;
            case 9: result = f.Initialise(s); break;
            default: throw std::runtime_error("Unknown fade operation");
            }
            std::int64_t expected{};
            input >> expected;
            bool matches = result == expected;
            for (const auto value : Header(f)) { input >> expected; matches &= value == expected; }
            for (const auto& state : s.buffers) {
                for (const auto value : state) { input >> expected; matches &= value == expected; }
            }
            for (const auto& r : f.requests) {
                for (const auto value : Values(r)) { input >> expected; matches &= value == expected; }
            }
            std::size_t traceSize{};
            input >> traceSize;
            std::vector<std::int64_t> expectedTrace(traceSize);
            for (auto& value : expectedTrace) { input >> value; }
            matches &= s.trace == expectedTrace;
            if (!input || !matches) {
                std::cerr << "Fade mismatch case " << cases << " op " << op << " result " << result
                          << " trace " << s.trace.size() << '/' << traceSize << '\n';
                return 1;
            }
        }
        if (!input.eof() || cases < 1000) { throw std::runtime_error("Incomplete fade fixture"); }
        std::cout << cases << " cases, 64 requests, buffer state and host-call traces, 0 mismatches\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
