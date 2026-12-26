@echo off
setlocal
if "%~1"=="" exit /b 2
for %%I in ("%~dp0..\..\..") do set "repo=%%~fI"
if not exist "%repo%\build\sample.res" exit /b 2
set "run=%repo%\run"
if not "%~2"=="" set "run=%~f2"
if not exist "%run%\NineKeyTsf.exe" exit /b 2
if not exist "%run%\user\build\nine_key_probe.schema.yaml" exit /b 2
if exist "%~1" exit /b 2
mkdir "%~1" || exit /b 2
pushd "%~1" || exit /b 2
set "TMP=%CD%"
set "TEMP=%CD%"
set "src=%repo%\src"
set "b=%repo%\build"
cl.exe /nologo /W4 /O2 /EHsc /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /I"%src%" /I"%repo%\deps\rime\dist\include" ^
  /I"%repo%\deps\sample" /DUSE_ASSOC_FOCUS "%src%\nine_key_tip.cpp" "%src%\host.cpp" ^
  "%src%\local_profile.cpp" "%src%\quality_probe.cpp" ^
  "%~dp0controls.cpp" "%src%\native_session.cpp" "%src%\rime_engine.cpp" "%src%\input_stats.cpp" ^
  "%src%\candidate_panel.cpp" "%b%\context.obj" "%b%\dataobj.obj" "%b%\funcprov.obj" "%b%\persist.obj" ^
  "%b%\propldr.obj" "%b%\test.obj" "%b%\textstor.obj" "%b%\tsfedit.obj" "%b%\tsfwnd.obj" "%b%\sample.res" ^
  /link /subsystem:console /out:controls.exe user32.lib gdi32.lib comdlg32.lib comctl32.lib ole32.lib oleaut32.lib uuid.lib shell32.lib imm32.lib advapi32.lib psapi.lib
if errorlevel 1 goto failed
controls.exe "%run%" 2>rime.log
set "result=%ERRORLEVEL%"
if not "%result%"=="0" goto done
if not "%~3"=="--replay" goto done
mkdir user || goto failed
copy /y "%run%\rime.dll" . >nul || goto failed
robocopy "%run%\shared" shared /E /XJ /R:0 /W:0 /NJH /NJS /NP /NFL /NDL
if errorlevel 8 goto failed
controls.exe --replay 2>replay-rime.log
set "result=%ERRORLEVEL%"
findstr /b "REPLAY" replay.log
:done
popd
exit /b %result%
:failed
popd
exit /b 2
