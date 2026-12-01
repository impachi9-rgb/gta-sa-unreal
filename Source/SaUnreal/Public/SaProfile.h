#pragma once

#include "ProfilingDebugging/CsvProfiler.h"

// The CSV profiler's category of the port (docs/notes/frame-time.ru.md): timing scopes around
// the game step and the drawn frame, and per-frame counts of the streamed world's component
// and instance changes. tools/run_frame_profile.ps1 captures it with -csvCaptureFrames= and
// tools/frame_profile_report.py attributes slow frames to these columns.
CSV_DECLARE_CATEGORY_EXTERN(SaUnreal);
