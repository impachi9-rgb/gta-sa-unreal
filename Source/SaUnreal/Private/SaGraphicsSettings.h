#pragma once

#include "CoreMinimal.h"
#include "GraphicsSettings.h"

// The port's graphics settings in the host (docs/notes/graphics-settings.ru.md, ADR 0154): the
// registry of every graphics option (sa::gfx, GraphicsSettings.h) and the player's profile, read
// from SaUnrealGraphics.ini in the user files (-SaGfxSettings=<file> names another) with the
// run's -SaGfx= overrides on top. A run with -SaGfx= never writes the file.
//
// Options read at start (Applies::Restart) reach the systems as switches: SaCommandLine() is the
// run's command line plus the switches of the profile as the run started, so a system that reads
// -SaLodFadeExe sees it whether the player typed it or chose "Original". A switch on the real
// command line still applies whatever the profile says.
namespace SaGraphicsSettings
{
const sa::gfx::Registry& Registry();
// A setting's modern default once the host knows the machine (the "aa" option's DLAA, ADR 0209);
// presets that took the old default follow. False (and a warning) for an unknown id or a value
// the modern profile cannot hold.
bool SetModernDefault(const TCHAR* Id, int32 Value);

// The player's profile for the current run, loaded at its first use in the run. The menus change
// it; Save() writes it.
sa::gfx::Profile& Profile();

// The profile as the run started: what its restart options are.
const sa::gfx::Profile& RunningProfile();

// Writes the profile, unless the run has -SaGfx= or saving was turned off.
void Save();
void SetSaving(bool bSaving);

// The switches the run's command line gains (for SaCommandLine; empty when none). BaseLine is
// the run's own command line.
const FString& RunSwitches(const TCHAR* BaseLine);

FString Describe(const sa::gfx::Profile& Profile);
}
