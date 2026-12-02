#pragma once

#include "ProfilingDebugging/CsvProfiler.h"

// The CSV profiler's category of the port (docs/notes/frame-time.ru.md): timing scopes around
// the game step and the drawn frame, and per-frame counts of the streamed world's component
// and instance changes. tools/run_frame_profile.ps1 captures it with -csvCaptureFrames= and
// tools/frame_profile_report.py attributes slow frames to these columns.
CSV_DECLARE_CATEGORY_EXTERN(SaUnreal);

// Consecutive phases of one function as CSV timing stats (SaUnreal/<name>), one open at a time:
// SA_CSV_PHASES declares the holder, SA_CSV_PHASE(Holder, "Name") closes the previous phase and
// opens the next, SA_CSV_PHASE_END(Holder) closes it. Nothing without the CSV profiler.
#if CSV_PROFILER
#include "Misc/Optional.h"
#define SA_CSV_PHASES(Holder) TOptional<FScopedCsvStat> Holder
#define SA_CSV_PHASE(Holder, Name) do { Holder.Reset(); Holder.Emplace(Name, CSV_CATEGORY_INDEX(SaUnreal)); } while (0)
#define SA_CSV_PHASE_END(Holder) Holder.Reset()
#else
#define SA_CSV_PHASES(Holder)
#define SA_CSV_PHASE(Holder, Name) do { } while (0)
#define SA_CSV_PHASE_END(Holder) do { } while (0)
#endif
