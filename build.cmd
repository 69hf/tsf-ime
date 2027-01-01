@echo off
setlocal enabledelayedexpansion
set ROOT=%~dp0
set VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS ( echo [build] Visual Studio with MSVC not found & exit /b 1 )
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 ( echo [build] vcvars64 failed & exit /b 1 )
if not exist "%ROOT%build" mkdir "%ROOT%build"
set NUM=0
if exist "%ROOT%build\buildnum.txt" set /p NUM=<"%ROOT%build\buildnum.txt"
set /a NUM=%NUM%+1
> "%ROOT%build\buildnum.txt" echo %NUM%
set VER=0.0.0
if exist "%ROOT%VERSION" set /p VER=<"%ROOT%VERSION"
set OUTNAME=TsfIME-%VER%-b%NUM%.dll
set FLAGS=/nologo /O2 /std:c++17 /utf-8 /EHsc /W3 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00
set INC=/I"%ROOT%src\common" /I"%ROOT%src\shell" /I"%ROOT%src\engine" /I"%ROOT%src\engine\ai"
echo [build] building thin shell + resident engine, build number %NUM%

echo [build] compiling %OUTNAME% (thin shell: TSF + UI only) ...
cl %FLAGS% /LD %INC% /Fo"%ROOT%build\\" /Fe"%ROOT%build\%OUTNAME%" "%ROOT%src\shell\dllmain.cpp" "%ROOT%src\shell\globals.cpp" "%ROOT%src\shell\server.cpp" "%ROOT%src\shell\register.cpp" "%ROOT%src\shell\engine_client.cpp" "%ROOT%src\shell\candidate_window.cpp" "%ROOT%src\shell\suggestion_window.cpp" "%ROOT%src\shell\mode_badge_window.cpp" "%ROOT%src\shell\text_service.cpp" "%ROOT%src\common\ipc.cpp" "%ROOT%src\common\text_util.cpp" /link /DLL /DEF:"%ROOT%src\shell\ime.def" /OUT:"%ROOT%build\%OUTNAME%" ole32.lib oleaut32.lib advapi32.lib user32.lib gdi32.lib shlwapi.lib uuid.lib
if errorlevel 1 exit /b 1
> "%ROOT%build\latest.txt" echo %OUTNAME%
echo [build] %OUTNAME% OK
if exist "%ROOT%data\dict.tsv" copy /y "%ROOT%data\dict.tsv" "%ROOT%build\dict.tsv" >nul
if exist "%ROOT%data\english_guard.txt" copy /y "%ROOT%data\english_guard.txt" "%ROOT%build\english_guard.txt" >nul
if exist "%ROOT%data\dicts\*.tsv" xcopy /E /I /Y /Q "%ROOT%data\dicts\*" "%ROOT%build\dicts\" >nul
if exist "%ROOT%assets\tsfime.ico" copy /y "%ROOT%assets\tsfime.ico" "%ROOT%build\tsfime.ico" >nul
if not exist "%ROOT%build\config.ini" if exist "%ROOT%data\config.ini" copy /y "%ROOT%data\config.ini" "%ROOT%build\config.ini" >nul
if exist "%ROOT%data\context.txt" if not exist "%ROOT%build\context.txt" copy /y "%ROOT%data\context.txt" "%ROOT%build\context.txt" >nul

echo [build] compiling tsfime-engine.exe (dictionary + AI + personal dictionary) ...
rem Do not taskkill every tsfime-engine.exe: the old engine hands over on its own when the exe is
rem replaced (the TSF shell lazily restarts it). Killing by image name also killed unrelated
rem copies/sessions and dropped in-flight compositions.
del /f /q "%ROOT%build\tsfime-engine.old*.exe" >nul 2>&1
cl %FLAGS% %INC% /Fo"%ROOT%build\\" /Fe"%ROOT%build\tsfime-engine.new.exe" "%ROOT%src\engine\main.cpp" "%ROOT%src\engine\pinyin_engine.cpp" "%ROOT%src\engine\user_dictionary.cpp" "%ROOT%src\engine\sentence_decoder.cpp" "%ROOT%src\engine\ai\ai_config.cpp" "%ROOT%src\engine\ai\ai_prompt.cpp" "%ROOT%src\engine\ai\ai_protocol.cpp" "%ROOT%src\engine\ai\http_client.cpp" "%ROOT%src\engine\ai\completion.cpp" "%ROOT%src\common\ipc.cpp" "%ROOT%src\common\text_util.cpp" /link /SUBSYSTEM:WINDOWS /OUT:"%ROOT%build\tsfime-engine.new.exe" shell32.lib winhttp.lib advapi32.lib user32.lib ole32.lib
if errorlevel 1 exit /b 1
rem A running engine locks its exe. Renaming a running image is allowed; the old engine notices
rem the new file on disk on its next request and exits, so apps never need to restart.
if exist "%ROOT%build\tsfime-engine.exe" (
    move /y "%ROOT%build\tsfime-engine.exe" "%ROOT%build\tsfime-engine.oldb%NUM%.exe" >nul 2>&1
)
if errorlevel 1 (
    echo [build] could not move the running engine aside - a handle still locks tsfime-engine.exe; rebuild
    exit /b 1
)
move /y "%ROOT%build\tsfime-engine.new.exe" "%ROOT%build\tsfime-engine.exe" >nul 2>&1
if errorlevel 1 (
    echo [build] could not install the new engine exe
    if exist "%ROOT%build\tsfime-engine.oldb%NUM%.exe" move /y "%ROOT%build\tsfime-engine.oldb%NUM%.exe" "%ROOT%build\tsfime-engine.exe" >nul 2>&1
    exit /b 1
)
if not exist "%ROOT%build\tsfime-engine.exe" ( echo [build] engine exe missing after replace & exit /b 1 )
echo [build] tsfime-engine.exe OK

echo [build] compiling test_engine.exe ...
cl %FLAGS% %INC% /Fo"%ROOT%build\\" /Fe"%ROOT%build\test_engine.exe" "%ROOT%tools\test_engine.cpp" "%ROOT%src\engine\pinyin_engine.cpp" "%ROOT%src\engine\user_dictionary.cpp" "%ROOT%src\engine\sentence_decoder.cpp" "%ROOT%src\common\text_util.cpp" /link /OUT:"%ROOT%build\test_engine.exe" ole32.lib user32.lib advapi32.lib
if errorlevel 1 exit /b 1
echo [build] test_engine.exe OK
cl %FLAGS% /Fo"%ROOT%build\\" /Fe"%ROOT%build\ime_harness.exe" "%ROOT%tools\ime_harness.cpp" /link /OUT:"%ROOT%build\ime_harness.exe" ole32.lib oleaut32.lib uuid.lib user32.lib gdi32.lib advapi32.lib
if errorlevel 1 exit /b 1
echo [build] ime_harness.exe OK
cl %FLAGS% %INC% /Fo"%ROOT%build\\" /Fe"%ROOT%build\window_preview.exe" "%ROOT%tools\window_preview.cpp" "%ROOT%src\shell\candidate_window.cpp" "%ROOT%src\shell\suggestion_window.cpp" "%ROOT%src\shell\mode_badge_window.cpp" "%ROOT%src\shell\globals.cpp" "%ROOT%src\common\text_util.cpp" /link /OUT:"%ROOT%build\window_preview.exe" ole32.lib oleaut32.lib advapi32.lib user32.lib gdi32.lib
if errorlevel 1 exit /b 1
echo [build] window_preview.exe OK
cl %FLAGS% %INC% /Fo"%ROOT%build\\" /Fe"%ROOT%build\test_completion.exe" "%ROOT%tools\test_completion.cpp" "%ROOT%src\engine\pinyin_engine.cpp" "%ROOT%src\engine\user_dictionary.cpp" "%ROOT%src\engine\sentence_decoder.cpp" "%ROOT%src\engine\ai\ai_config.cpp" "%ROOT%src\engine\ai\ai_prompt.cpp" "%ROOT%src\engine\ai\ai_protocol.cpp" "%ROOT%src\engine\ai\http_client.cpp" "%ROOT%src\engine\ai\completion.cpp" "%ROOT%src\common\text_util.cpp" /link /OUT:"%ROOT%build\test_completion.exe" ole32.lib user32.lib advapi32.lib winhttp.lib
if errorlevel 1 exit /b 1
echo [build] test_completion.exe OK
cl %FLAGS% %INC% /Fo"%ROOT%build\\" /Fe"%ROOT%build\test_ipc.exe" "%ROOT%tools\test_ipc.cpp" "%ROOT%src\common\ipc.cpp" "%ROOT%src\common\text_util.cpp" /link /OUT:"%ROOT%build\test_ipc.exe" ole32.lib user32.lib advapi32.lib
if errorlevel 1 exit /b 1
echo [build] test_ipc.exe OK
cl %FLAGS% %INC% /Fo"%ROOT%build\\" /Fe"%ROOT%build\test_shell_client.exe" "%ROOT%tools\test_shell_client.cpp" "%ROOT%src\shell\engine_client.cpp" "%ROOT%src\common\ipc.cpp" "%ROOT%src\common\text_util.cpp" /link /OUT:"%ROOT%build\test_shell_client.exe" advapi32.lib user32.lib
if errorlevel 1 exit /b 1
echo [build] test_shell_client.exe OK
exit /b 0