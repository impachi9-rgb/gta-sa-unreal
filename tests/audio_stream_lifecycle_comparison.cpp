#include "AudioStreamLifecycle.h"
#include "OracleFixture.h"
using Words=std::vector<std::int64_t>;
Words Snapshot(const sa::AudioStreamLifecycle& s) {
    return {s.initialized,s.active,s.stopRequested,s.thread,s.loader,s.length,s.activeTrack,s.playingTrack};
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    try {
        sa::oracle::Mismatches report("audio_stream_lifecycle");
        for(const auto& r:sa::oracle::ReadFixture(argv[1])) {
            if(r.tag!="S"){report.Unknown(r);continue;}
            report.Case();
            sa::AudioStreamLifecycle s{static_cast<std::uint8_t>(r.U32(0)),static_cast<std::uint8_t>(r.U32(1)),
                static_cast<std::uint8_t>(r.U32(2)),r.U32(3),r.U32(4),r.U32(5),r.I32(6),r.I32(7),r.I32(8)};
            Words trace;
            auto service=[&](sa::AudioStreamOperation op,std::uint32_t resource,std::uint32_t timeout){
                trace.insert(trace.end(),{static_cast<int>(op),resource,timeout});
                const auto state=Snapshot(s);trace.insert(trace.end(),state.begin(),state.end());
            };
            std::size_t cursor=9;
            auto check=[&](std::int64_t actual){report.Check(r,"state/trace",r.At(cursor++),actual);};
            check(sa::AudioStreamTrackLength(s));check(sa::AudioStreamActiveTrack(s));check(sa::AudioStreamPlayingTrack(s));
            sa::PauseAudioStream(s,service);sa::ResumeAudioStream(s,service);sa::WaitForAudioStreamExit(s,service);
            sa::StartAudioStream(s,service);sa::StopAudioStreamTrack(s);
            sa::StopAudioStream(s,service);sa::StopAudioStream(s,service);sa::DestroyAudioStream(s,service);
            for(auto v:Snapshot(s))check(v);
            const auto n=r.At(cursor++);if(n<0)throw std::runtime_error("negative trace size");
            report.Check(r,"trace size",n,trace.size());
            for(std::int64_t i=0;i<n;++i)check(i<static_cast<std::int64_t>(trace.size())?trace[i]:-999);
            if(cursor!=r.values.size())throw std::runtime_error("unexpected fixture length");
        }
        return report.Finish();
    }catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
