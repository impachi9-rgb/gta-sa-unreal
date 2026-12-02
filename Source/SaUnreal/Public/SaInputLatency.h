#pragma once

#include "CoreMinimal.h"

// -SaInputLatencyLog: input-to-present time per frame (docs/adr/0168-input-latency.ru.md).
// The engine's latency markers (ILatencyMarkerModule, the interface NVIDIA Reflex plugs into)
// give each frame's input sample (just before the message pump) and its present on the RHI
// thread; a Slate input preprocessor timestamps each raw mouse move as the pump delivers it.
// The game mode reports when it reads mouse counts (InputRead), so a move read one frame late
// shows as such. Off screen there is no mouse: a one-count move is given to the player
// controller right after the pump, as the pump would deliver it.
namespace SaInputLatency
{
// The game mode's StartPlay: starts the measurement once per process when asked for.
void Start();
// The game mode's PollInput, with the raw counts it read this frame.
void InputRead(float MouseX, float MouseY);
// The game mode's EndPlay: logs the summary of what was measured so far.
void Report(const TCHAR* Why);
}
