#pragma once

// The simple element pixel shader the bootstrap's own passes draw with (stencil shadows, heat
// haze). The monolithic game uses the engine's FSimpleElementPS. Engine does not export that type,
// so a modular build (the editor) uses SaEditorShaders' copy of it: the same shader source, entry
// point and parameters (ADR 0146).
#if defined(SA_EDITOR_SHADERS)
#include "SaSimpleElementPS.h"
using FSaElementPS = FSaSimpleElementPS;
#else
#include "SimpleElementShaders.h"
using FSaElementPS = FSimpleElementPS;
#endif
