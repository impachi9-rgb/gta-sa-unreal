@echo off
rem Starts the packaged game as CJ in the streamed whole map (/Game/Maps/WorldStream; main.scm
rem places him and plays the intro): fullscreen at the desktop resolution, the
rem player's sa_unreal.set (mouse, draw distance, antialiasing, widescreen) and RenderWare's view
rem window (USaLocalPlayer; set here because the editor that cooks cannot load the class), and a
rem Greenwood parked five metres north of CJ.
rem -SaMouseUniform: one mouse sensitivity for both axes while aiming (the executable keeps the
rem vertical one fixed). Add -SaWindowAspect for a picture in the window's own proportions
rem instead of the executable's 4:3 stretched over the window.
rem -SaSmoothAimStrafe: the camera's target smoothing (always on while aiming) at any frame rate,
rem a deviation: the executable's lags above 50 FPS and flickers with frame times around 4 ms.
rem -SaSimHz=60: the game steps 60 times a second (the default; docs/notes/sim-rate.ru.md), its
rem per-frame code scaled to behave per second as at 30 FPS. -SaSimHz=30 is the executable's own
rem rate, for comparisons; -SaSimHz=120 works the same way.
rem -SaHdRoot: the user's HD HUD, radar map, loading screens, menu backgrounds, weapon icons and
rem fonts converted by tools\hd_overrides.py into build\hd-overrides (docs/notes/hd-assets.ru.md);
rem without that folder the converted content alone is used. Add -SaNoHd to ignore it, and
rem -SaOvalHud for the executable's oval radar, crosshair and scope on a wide screen.
rem D3D12 is the default (bug 254: 26 % shorter frames than D3D11 along the fly path, fewer first-visit
rem hitches; the bundled PSO cache and PSO precaching, bug 168, docs/notes/frame-hitches.ru.md).
rem SA_RHI=d3d11 (Play-D3D11.cmd) runs on D3D11, the former default.
rem Usage: Play.cmd ["<converted content folder>"] [extra options...]
rem A first argument that starts with "-" is an option, not the content folder (PowerShell drops an
rem empty "" argument, so `Play.cmd "" -SaSunLight` arrives as `Play.cmd -SaSunLight`); the content
rem then comes from SA_CONTENT_ROOT or paths.json. Every option after it is passed to the game.
rem The options are cut from %* as typed: %1, %2... split "-SaGfx=aa:tsr" at the "=".
set "CONTENT="
set "CUT="
set "EXTRA= %*"
set "FIRST=x%~1"
if not "%FIRST:~1,1%"=="-" set "CONTENT=%~1"
if not "%FIRST:~1,1%"=="-" if not [%1]==[] set "CUT=%1"
if defined CUT call set "EXTRA=%%EXTRA:*%CUT%=%%"
rem Without a content folder: SA_CONTENT_ROOT from the environment, else from %USERPROFILE%\.sa-unreal\paths.json
rem (the same names as tools\sa_paths.py).
if "%CONTENT%"=="" set CONTENT=%SA_CONTENT_ROOT%
if "%CONTENT%"=="" for /f "usebackq delims=" %%p in (`powershell -NoProfile -Command "$f = Join-Path $HOME '.sa-unreal\paths.json'; if (Test-Path $f) { $c = Get-Content -Raw $f | ConvertFrom-Json; if ($c.SA_CONTENT_ROOT) { $c.SA_CONTENT_ROOT } elseif ($c.SA_GAME_DIR) { Join-Path $c.SA_GAME_DIR 'content' } }"`) do set "CONTENT=%%p"
if "%CONTENT%"=="" (echo Usage: Play.cmd "^<converted content folder^>" - or set SA_CONTENT_ROOT & exit /b 1)
if "%SA_RHI%"=="" set SA_RHI=d3d12
"%~dp0Windows\SaUnreal.exe" /Game/Maps/WorldStream -%SA_RHI% -SaSimHz=60 -SaFps -SaMouseUniform -SaSmoothAimStrafe -SaClock=12:00 -SaWeather=0 -SaPed -SaVehicle=greenwoo "-SaContentRoot=%CONTENT%" "-SaHdRoot=%~dp0..\hd-overrides" "-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer"%EXTRA%
