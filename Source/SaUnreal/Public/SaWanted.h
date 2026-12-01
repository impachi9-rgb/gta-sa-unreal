#pragma once

#include "Wanted.h"

// The player's CWanted and the limits the executable keeps in class statics
// (docs/notes/wanted.ru.md). One per player.
struct FSaWantedState
{
    sa::WantedState Wanted;
    sa::WantedLimits Limits;
    sa::WantedEvents Events;
    int32 LoggedLevel = -1;
    bool bLoggedMissing = false;
};
