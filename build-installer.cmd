@echo off
setlocal
pushd "%~dp0"
set "compiler=deps\installer-tools\nsis-3.11\makensis.exe"
if not exist "%compiler%" (
    echo Run installer\prepare-tools.ps1 first.
    popd
    exit /b 1
)
where cl.exe >nul 2>nul
if errorlevel 1 (
    if not exist "%ProgramFiles(x86)%\Microsoft Visual Studio 14.0\VC\bin\amd64\vcvars64.bat" (
        echo Run from an x64 Visual Studio C++ developer command prompt.
        popd
        exit /b 1
    )
    call "%ProgramFiles(x86)%\Microsoft Visual Studio 14.0\VC\bin\amd64\vcvars64.bat"
)
call build.cmd NineKeyTip-ui.dll
if errorlevel 1 goto fail
start "" /wait run\NineKeyTsf.exe --deploy
if errorlevel 1 goto fail
cl /nologo /EHsc /W4 /O2 /MT /utf-8 /Fo:build\setup_actions.obj installer\setup_actions.cpp ^
    /link /subsystem:windows /out:run\TipSetupActions.exe user32.lib ole32.lib shell32.lib advapi32.lib rstrtmgr.lib
if errorlevel 1 goto fail
start "" /wait run\TipSetupActions.exe /check
if errorlevel 1 goto fail
"%compiler%" /INPUTCHARSET UTF8 installer\NineKeyTsf.nsi
set "result=%errorlevel%"
popd
exit /b %result%
:fail
popd
exit /b 1
