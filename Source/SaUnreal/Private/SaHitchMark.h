#pragma once

#include "CoreMinimal.h"

class UCanvas;

// The hitch-mark key (bug 335, docs/adr/0175-hitch-mark-ped-spawn.ru.md, docs/bootstrap.md):
// while playing, F9 writes what the last ten seconds did to Saved/Hitches/<local time>.txt (and a
// .json in the layout of tools/hitch_report.py): every frame's time, each frame over the
// threshold with its SA_SYSTEM_SCOPE times and the call stacks the ADR 0161 sampler took of the
// game, render and RHI threads, where the player was, and the game's log lines of those seconds
// (which peds, cars and objects were created, what streamed). Each long frame also says where its
// wall time went (bug 345, SaFrameCpu.h): the CPU time of the process and of the game, render and
// RHI threads against the wall time, the engine's waits, GC and synchronous loads, and how many
// cores other processes held, with a one-line verdict (ran, waited, or not scheduled). A line in the log and a notice on
// screen say where the file is. The console command sa.HitchMark does the same.
//
// On by default outside Shipping; -SaNoHitchMark turns it off, -SaHitchMark on in Shipping.
// -SaHitchMarkMs=<ms> (33) is the threshold, -SaHitchMarkFrom=<ms> (25) when the sampler starts
// taking stacks in a frame. Cost while nothing is pressed: one frame row a drawn frame, the
// SA_SYSTEM_SCOPE timers, one copy per log line of the game, and the sampler thread waking every
// millisecond (it takes stacks only in frames past -SaHitchMarkFrom).
namespace SaHitchMark
{
// From SaProfileSystems::Start, after the hitch log (each run's BeginPlay).
void Start(const TCHAR* CommandLine);
bool Enabled();
// Where the player is, for the report (set by the game mode; called on the game thread).
void SetWhere(TFunction<FString()> Where);
// Once per drawn frame from SaProfileSystems::Frame: the frame that just ended with its systems'
// exclusive game thread times (Count values, ESaSystem order), the steps and components it ran.
void Frame(float DeltaSeconds, const double* SystemMs, int32 Count, int32 Steps, int32 Components);
// Writes the report now (the key, the console command, -SaHitchMarkAt=<s>).
void Mark(const TCHAR* Why);
// The notice after a mark, for a few seconds.
void DrawNotice(UCanvas* Canvas);
}
