#include "SaBootstrapGameMode.h"
#include "SaLoadingWarmup.h"
#include "SaScenarioSequence.h"

#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "SaCheats.h"
#include "SaInterface.h"
#include "SaPlayerDeath.h"
#include "SaScriptWorld.h"

// The front end before a game exists (docs/notes/frontend-menu.ru.md): WinMain's game states 6
// to 9 around CMenuManager. The game opens in the main menu and starts nothing; New Game starts
// main.scm, Load Game loads the chosen slot, Quit exits. The menu itself is
// sa::ui::FrontendMenu; this file decides when it is shown and what its choices start.
DEFINE_LOG_CATEGORY_STATIC(LogSaFrontend, Log, All);

namespace
{
// A game the pause menu asked for, carried over the level's reopening (the main loop's
// CGame::ShutDownForRestart and InitialiseWhenRestarting, 0x748DDA): the new level starts at
// once, from this file when it is a load.
struct FSaRestart
{
    bool bPending{};
    FString LoadFile;
};
// Kept over the level's reopening, not over a scenario of a sequence (a new run).
TSaPerRun<FSaRestart> GSaRestart;
}

void ASaBootstrapGameMode::StartFrontend()
{
    const TCHAR* CommandLine = SaCommandLine();
    const FSaRestart Restart = MoveTemp(GSaRestart.Get());
    GSaRestart = FSaRestart();
    FrontendLoadFile = Restart.LoadFile;
    bFrontend = false;
    if (!Interface)
    {
        return;
    }
    // CFileMgr::SetDirMyDocuments: the saved games are GTASAsf1.b .. GTASAsf8.b in the user
    // files (the port's own copy, UserFilesDirectory); -SaSaveDir=<directory> names another place.
    FString SaveDirectory = UserFilesDirectory();
    FParse::Value(CommandLine, TEXT("SaSaveDir="), SaveDirectory, false);
    Interface->SetSaveDirectory(SaveDirectory, [this](const FString& Path) { return SaveGameTo(Path); });
    // The unattended options start the game directly, as before: a timed run, a given save, a
    // run without scripts, a menu capture, or -SaSkipFrontend. -SaFrontend=<what> keeps the menu
    // in any of them and drives it: newgame, load:<slot 1..8>, quit, or menu (leave it open).
    FString Script;
    const bool bDriven = FParse::Value(CommandLine, TEXT("SaFrontend="), Script);
    FString Ignored;
    const bool bDirect = Restart.bPending || SmokeSeconds > 0 || FParse::Param(CommandLine, TEXT("SaSkipFrontend")) ||
        FParse::Param(CommandLine, TEXT("SaNoScripts")) || FParse::Value(CommandLine, TEXT("SaLoadFile="), Ignored) ||
        FParse::Value(CommandLine, TEXT("SaMenu="), Ignored) || !FParse::Value(CommandLine, TEXT("SaContentRoot="), Ignored);
    if (Restart.bPending || (bDirect && !bDriven))
    {
        UE_LOG(LogSaFrontend, Display, TEXT("Frontend: skipped, the game starts directly%s."),
            Restart.bPending ? TEXT(" (restart from the pause menu)") : TEXT(""));
        return;
    }
    // WinMain's state 6 (0x748C6B): the menu is asked for and there is no game yet.
    bFrontend = true;
    Interface->StartFrontend();
    if (bDriven && !Interface->ScriptMenu(Script))
    {
        UE_LOG(LogSaFrontend, Warning, TEXT("Frontend: -SaFrontend=%s is not newgame, load:<1..8>, quit or menu; the menu stays open."),
            *Script);
    }
    UE_LOG(LogSaFrontend, Display, TEXT("Frontend: main menu opened (saved games in %s)."), *SaveDirectory);
}

void ASaBootstrapGameMode::TakeFrontendLoad()
{
    // After StartSaveGame: a load chosen in the pause menu before the level was reopened.
    if (!FrontendLoadFile.IsEmpty())
    {
        LoadFilePath = FrontendLoadFile;
        bLoadPending = true;
        FrontendLoadFile.Empty();
        UE_LOG(LogSaFrontend, Display, TEXT("Frontend: loading %s after the restart."), *LoadFilePath);
    }
}

void ASaBootstrapGameMode::StartScripts()
{
    FString ScriptContent;
    if (FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ScriptContent) &&
        !FParse::Param(SaCommandLine(), TEXT("SaNoScripts")))
    {
        ScriptWorld = MakeUnique<FSaScriptWorld>(*this);
        FSaScriptHost::FGame ScriptGame{&Timer, &Clock, &GameWeather, &Random};
        ScriptGame.SkipPressed = [this] { return StepSkipPressed; };
        ScriptGame.PlayerRestarting = [this] { return PlayerDeath().Logic.playerState != 0; };
        ScriptGame.Rate = &Rate;
        ScriptGame.ModelIndexByName = [this](const FString& Name) -> int32 {
            return Streamer ? Streamer->Streaming().ModelIndexByName(TCHAR_TO_UTF8(*Name)) : -1;
        };
        InitShops(ScriptContent);
        sa::scm::ScriptWorld World = ScriptWorld->Interfaces();
        World.shops = ScriptShops();
        InitBrains(World);
        if (ScriptHost.Start(ScriptContent, ScriptGame, World))
        {
            ScriptWorld->SetVm(ScriptHost.GetVm());
        }
    }
}

void ASaBootstrapGameMode::FinishInitialiseGame()
{
    bInitialiseGamePending = false;
    // CGame::Init1..Init2 load main.scm (CTheScripts::Init) behind the screen; the menu's last
    // frame is not held while it loads (bug 190).
    StartScripts();
    // CGame::Initialise (0x53BC80) runs CTheScripts::Process once and CCamera::Process (with
    // ProcessFade) behind the loading screen, before WinMain's state 9 draws the first game frame:
    // main.scm's first instruction, DO_FADE 0 FADE_OUT, has made the screen black by then, and
    // the intro cutscene loads under that fade (bug 191). The port runs that Process here, after
    // the screen's last (black) frame, on the step timer the first step would use. A load from
    // the menu does not run it: the save replaces the scripts on the first step.
    if (!bInitialiseGameLoad)
    {
        ScriptHost.Process();
        if (ScriptWorld)
        {
            ScriptWorld->Step();
        }
        FSaPlayerDeath& Death = PlayerDeath();
        Death.Fader.Process(Timer.State().timeStep);
        if (Interface)
        {
            Interface->Cutscene.Fade = Death.Fader.value;
        }
        UE_LOG(LogSaFrontend, Display,
            TEXT("Frontend: CGame::Initialise's CTheScripts::Process and CCamera::Process behind the loading screen, fade %u."),
            static_cast<unsigned>(Death.Fader.value));
    }
    // State 8's end: CAudioEngine::InitialisePostLoading stops the loading tune.
    if (Audio)
    {
        Audio->InitialisePostLoading();
    }
    GameRunning();
}

void ASaBootstrapGameMode::GameRunning()
{
    // WinMain's state 9: Game::Idle runs, and with it the HUD.
    if (Interface)
    {
        Interface->GameRunning = true;
    }
    UE_LOG(LogSaFrontend, Display, TEXT("Frontend: the game runs (state 9)."));
    SaLoadingWarmup::StartLog();
}

void ASaBootstrapGameMode::FrontendFrame()
{
    if (!Interface)
    {
        return;
    }
    if (bFrontend)
    {
        // WinMain's state 7 after Game::FrontendIdle (0x748CCA): the game is initialised once the
        // menu has closed (New Game) or a load is wanted.
        // State 7 begins once state 6's DoPCTitleFadeOut has run to its end: no menu yet, and
        // nothing to leave while the title's frames are shown.
        if (Interface->LoadingFrame || !Interface->LeaveFrontend())
        {
            return;
        }
        bFrontend = false;
        const bool bLoad = Interface->WantToLoad();
        const int32 Slot = Interface->SelectedSaveGame();
        Interface->ClearStartRequests();
        // State 8 (0x748CF1; the title faded out in state 6, before the menu): CAudioEngine::StartLoadingTune and
        // Game::InitialiseGame behind the loading screen (SaBootstrapLoadingScreen.cpp). The world
        // is already loaded behind the menu here, so only the scripts (and the save) start now;
        // FinishInitialiseGame completes the state when the screen's frames have been shown.
        if (Audio)
        {
            Audio->StartLoadingTune();
        }
        LoadingScreenAfterFrontend();
        bInitialiseGamePending = true;
        bInitialiseGameLoad = bLoad;
        if (bLoad)
        {
            LoadFilePath = Interface->SlotFile(Slot);
            bLoadPending = true;
            UE_LOG(LogSaFrontend, Display, TEXT("Frontend: loading slot %d (%s)."), Slot + 1, *LoadFilePath);
        }
        else
        {
            UE_LOG(LogSaFrontend, Display, TEXT("Frontend: new game."));
        }
        return;
    }
    if (Interface->WantToRestart() && !Interface->MenuActive())
    {
        // The main loop (0x748DDA): m_bWantToRestart ends the game's loop, the game is shut
        // down and initialised again, and a wanted load follows. Here the level is opened again.
        GSaRestart->bPending = true;
        if (Interface->WantToLoad())
        {
            GSaRestart->LoadFile = Interface->SlotFile(Interface->SelectedSaveGame());
            UE_LOG(LogSaFrontend, Display, TEXT("Frontend: restarting to load slot %d."), Interface->SelectedSaveGame() + 1);
        }
        else
        {
            UE_LOG(LogSaFrontend, Display, TEXT("Frontend: restarting for a new game."));
        }
        Interface->ClearStartRequests();
        bNewGameRequested = true;
    }
}
