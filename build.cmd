@echo off
setlocal
pushd "%~dp0"
set "tipName=NineKeyTip.dll"
if not "%~1"=="" set "tipName=%~1"
if not exist deps\rime\dist\lib\rime.dll goto missing
if not exist deps\sample\tsfedit.cpp goto missing
if not exist deps\wanxiang\clean_dicts\jichu.dict.yaml goto missing
if not exist deps\wanxiang\clean_dicts\zi.dict.yaml goto missing
if not exist deps\thuocl\THUOCL_IT.txt goto missing
if not exist deps\gram\wanxiang-lts-zh-hans.gram goto missing
for %%f in (t2s.json TSCharacters.ocd2 TSPhrases.ocd2 LICENSE) do if not exist "deps\data\opencc\%%f" goto missing
where cl.exe >nul 2>nul
if errorlevel 1 (
    if not exist "%ProgramFiles(x86)%\Microsoft Visual Studio 14.0\VC\bin\amd64\vcvars64.bat" goto noCompiler
    call "%ProgramFiles(x86)%\Microsoft Visual Studio 14.0\VC\bin\amd64\vcvars64.bat"
)
if not exist build mkdir build
if not exist run\shared mkdir run\shared
if not exist run\shared\wx_dicts mkdir run\shared\wx_dicts
if not exist run\shared\opencc mkdir run\shared\opencc
if not exist run\shared\lua mkdir run\shared\lua
if not exist run\user mkdir run\user
fc /b deps\rime\dist\lib\rime.dll run\rime.dll >nul 2>nul
if errorlevel 1 (
    copy /y deps\rime\dist\lib\rime.dll run\ >nul
    if errorlevel 1 goto failed
)
if exist run\shared\essay.txt del /q run\shared\essay.txt >nul 2>nul
copy /y deps\wanxiang\clean_dicts\*.dict.yaml run\shared\wx_dicts\ >nul
if errorlevel 1 goto failed
copy /y data\lua\nine_key.lua run\shared\lua\ >nul
if errorlevel 1 goto failed
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools\Build-Terms.ps1 -Source deps\wanxiang\clean_dicts\jichu.dict.yaml -Characters deps\wanxiang\clean_dicts\zi.dict.yaml -Technical deps\thuocl\THUOCL_IT.txt -Destination run\shared\nine_key_terms.tsv
if not "%errorlevel%"=="0" goto failed
for %%f in (run\shared\lua\nine_key.lua run\shared\nine_key_terms.tsv) do (
    if not exist "%%f" goto failed
    if %%~zf EQU 0 goto failed
)
if not exist run\shared\wanxiang-lts-zh-hans.gram (
    copy /y deps\gram\wanxiang-lts-zh-hans.gram run\shared\ >nul
    if errorlevel 1 goto failed
)
copy /y data\*.yaml run\shared\ >nul
if errorlevel 1 goto failed
for %%f in (t2s.json TSCharacters.ocd2 TSPhrases.ocd2 LICENSE) do (
    copy /y "deps\data\opencc\%%f" run\shared\opencc\ >nul
    if errorlevel 1 goto failed
)
copy /y data\local-com.manifest run\ >nul
if errorlevel 1 goto failed
pushd deps\sample
rc /nologo /fo ..\..\build\sample.res tsfapp.rc
if errorlevel 1 (
    popd
    goto failed
)
popd
pushd build
rc /nologo /fo tip_version.res ..\src\tip_version.rc
set "status=%errorlevel%"
if not "%status%"=="0" goto done
cl /nologo /EHsc /W3 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DUSE_ASSOC_FOCUS /I ..\deps\sample /I ..\deps\rime\dist\include ^
    ..\src\host.cpp ..\src\rime_engine.cpp ..\src\nine_key_tip.cpp ..\src\input_stats.cpp ^
    ..\src\candidate_panel.cpp ..\src\native_session.cpp ..\src\local_profile.cpp ..\src\quality_probe.cpp ^
    ..\deps\sample\context.cpp ..\deps\sample\dataobj.cpp ..\deps\sample\funcprov.cpp ^
    ..\deps\sample\persist.cpp ..\deps\sample\propldr.cpp ..\deps\sample\test.cpp ^
    ..\deps\sample\textstor.cpp ..\deps\sample\tsfedit.cpp ..\deps\sample\tsfwnd.cpp ^
    sample.res ^
    /link /subsystem:windows /out:..\run\NineKeyTsf.exe comctl32.lib comdlg32.lib user32.lib gdi32.lib ole32.lib oleaut32.lib uuid.lib advapi32.lib shell32.lib psapi.lib
set "status=%errorlevel%"
if not "%status%"=="0" goto done
cl /nologo /LD /EHsc /W3 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /I ..\deps\rime\dist\include ^
    ..\src\tip_dll.cpp ..\src\rime_engine.cpp ..\src\nine_key_tip.cpp ..\src\input_stats.cpp ^
    ..\src\candidate_panel.cpp ..\src\native_session.cpp tip_version.res ^
    /link /def:..\src\tip_dll.def /out:"..\run\%tipName%" user32.lib gdi32.lib ole32.lib oleaut32.lib uuid.lib advapi32.lib comctl32.lib shell32.lib
set "status=%errorlevel%"
:done
popd
popd
exit /b %status%
:missing
echo Run prepare.ps1 first.
goto failed
:noCompiler
echo Run build.cmd from an x64 Visual Studio C++ developer command prompt.
:failed
popd
exit /b 1
