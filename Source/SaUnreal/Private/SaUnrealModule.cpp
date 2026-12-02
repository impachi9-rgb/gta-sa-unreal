#include "HAL/IConsoleManager.h"
#include "Engine/GameEngine.h"
#include "GameMapsSettings.h"
#include "Misc/ConfigCacheIni.h"
#include "Modules/ModuleManager.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "UObject/UObjectIterator.h"

#include "SaExeTables.h"
#include "SaProfile.h"

CSV_DEFINE_CATEGORY(SaUnreal, true);

DEFINE_LOG_CATEGORY_STATIC(LogSaDisplay, Log, All);
DEFINE_LOG_CATEGORY_STATIC(LogSaLeaks, Log, All);

namespace
{
class FSaUnrealModule : public FDefaultGameModuleImpl
{
public:
    virtual void StartupModule() override
    {
        // The tables of the player's gta_sa.exe (SaExeTables.h), before any game system exists. The
        // installation is a process option (-SaGameDir=, -SaContentRoot=), so the process's own
        // command line is the right one even in a scenario sequence.
        SaLoadExeTables(FCommandLine::Get());
#if UE_BUILD_SHIPPING
        // A Shipping build ignores the map on the command line (UGameInstance::StartGameInstance
        // clears it unless the engine itself is built with UE_ALLOW_MAP_OVERRIDE_IN_SHIPPING, which
        // the installed engine is not) and opens GameDefaultMap (ResourceProbe): Play.cmd's
        // /Game/Maps/WorldStream, with its post process volume (the display decode, the colour
        // filter, manual exposure), would be lost. The first token that names a package becomes
        // the default map instead, so Shipping opens the same map as Development.
        {
            const TCHAR* Cursor = FCommandLine::Get();
            FString Token;
            while (FParse::Token(Cursor, Token, false))
            {
                if (Token.StartsWith(TEXT("/")))
                {
                    UGameMapsSettings::SetGameDefaultMap(Token);
                    break;
                }
                if (Token.StartsWith(TEXT("-")))
                {
                    break; // the map comes before the options
                }
            }
        }
#endif
        // -SaLocalPlayer: USaLocalPlayer (RenderWare's view window) as the engine's local player
        // class, what Play.cmd's "-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=..."
        // does. A Shipping build ignores -ini: overrides (ALLOW_INI_OVERRIDE_FROM_COMMANDLINE), so
        // its Play.cmd passes this. Not in DefaultEngine.ini: the editor that cooks cannot load the
        // class. The engine object is created after this module loads and reads the class name in
        // UEngine::InitializeObjectReferences; both the configuration and the class default (in
        // case its config was read already) get the name.
        if (!GIsEditor && FParse::Param(FCommandLine::Get(), TEXT("SaLocalPlayer")))
        {
            const TCHAR* const PlayerClass = TEXT("/Script/SaUnreal.SaLocalPlayer");
            if (GConfig)
            {
                GConfig->SetString(TEXT("/Script/Engine.Engine"), TEXT("LocalPlayerClassName"), PlayerClass, GEngineIni);
            }
            GetMutableDefault<UEngine>()->LocalPlayerClassName = FSoftClassPath(PlayerClass);
            GetMutableDefault<UGameEngine>()->LocalPlayerClassName = FSoftClassPath(PlayerClass);
        }
        // ADR 0168, a mouse polled at 8 kHz: Unreal reads raw mouse input on the game thread, one
        // WM_INPUT message (two GetRawInputData calls and a Slate mouse move) per packet. Its
        // WindowsApplication.UseWorkerThreadForRawInput reads them on a worker thread of highest
        // priority instead, and the game thread takes the frame's moves after the message pump
        // as one summed Slate move (FWindowsApplication::ProcessWorkerInputs). Read when the
        // viewport captures the mouse, which is later. -SaRawInputOnGameThread: the engine's way.
        if (!GIsEditor && !FParse::Param(FCommandLine::Get(), TEXT("SaRawInputOnGameThread")))
        {
            if (IConsoleVariable* Worker = IConsoleManager::Get().FindConsoleVariable(TEXT("WindowsApplication.UseWorkerThreadForRawInput")))
            {
                Worker->Set(true, ECVF_SetByCode);
            }
        }
        // Bug 156 (docs/notes/sky-dither.ru.md): Config/DefaultEngine.ini sets an 8-bit back buffer
        // (r.DefaultBackBufferPixelFormat=0) so the tonemapper's quantisation dither is sized for
        // the 8 bits the desktop shows. The variable has to come from configuration: set here, the
        // viewport already sized its dither for the old format. The old 10-bit buffer:
        // -dpcvars=r.DefaultBackBufferPixelFormat=4.
        if (const IConsoleVariable* Format = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DefaultBackBufferPixelFormat")))
        {
            UE_LOG(LogSaDisplay, Log, TEXT("Back buffer: r.DefaultBackBufferPixelFormat=%d (0 = B8G8R8A8, 4 = A2B10G10R10)."),
                Format->GetInt());
        }
        // -SaLeakDump: after every garbage collection, the objects of a world marked as garbage
        // that survived it, with their flags (bug 207: what keeps a reopened level's old world).
        if (FParse::Param(FCommandLine::Get(), TEXT("SaLeakDump")))
        {
            FCoreUObjectDelegates::GetPostGarbageCollect().AddLambda([]()
            {
                for (TObjectIterator<UWorld> It; It; ++It)
                {
                    UWorld* World = *It;
                    if (!IsValid(World))
                    {
                        continue;
                    }
                    UPackage* Package = World->GetPackage();
                    int32 Count = 0;
                    for (FThreadSafeObjectIterator Obj; Obj; ++Obj)
                    {
                        if (Obj->GetPackage() != Package || *Obj == World)
                        {
                            continue;
                        }
                        const EInternalObjectFlags Flags = Obj->GetInternalFlags();
                        const bool bKeep = Obj->HasAnyInternalFlags(EInternalObjectFlags_RootFlags | EInternalObjectFlags::ClusterRoot |
                            EInternalObjectFlags::PendingConstruction);
                        if (bKeep || Count < 40)
                        {
                            UE_LOG(LogSaLeaks, Display, TEXT("Leak dump: %s survives GC, internal flags 0x%08x, flags 0x%08x%s%s"),
                                *Obj->GetFullName(), static_cast<uint32>(Flags), static_cast<uint32>(Obj->GetFlags()),
                                bKeep ? TEXT(" (GC keep or root flag)") : TEXT(""),
                                Obj->IsReadyForFinishDestroy() ? TEXT("") : TEXT(" (not ready for FinishDestroy)"));
                        }
                        ++Count;
                    }
                    UE_LOG(LogSaLeaks, Display, TEXT("Leak dump: garbage world %s, %d objects of its package left after GC."),
                        *World->GetFullName(), Count);
                }
            });
        }
    }
};
}

IMPLEMENT_PRIMARY_GAME_MODULE(FSaUnrealModule, SaUnreal, "SaUnreal");
