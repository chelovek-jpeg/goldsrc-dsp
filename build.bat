@echo off
setlocal
cd /d "%~dp0"

set "CMAKE=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

echo Configuring...
"%CMAKE%" -S cpp -B cpp\build -G "Visual Studio 18 2026" -A x64 || goto fail

echo Building (Release, x64)...
"%CMAKE%" --build cpp\build --config Release || goto fail

if exist goldsrc_dsp.vst3 rd /s /q goldsrc_dsp.vst3
xcopy /e /i /y "cpp\build\VST3\Release\goldsrc_dsp.vst3" "goldsrc_dsp.vst3" >nul || goto fail

rem The licenses travel with the binary: MIT asks for its notice in every copy of the code it covers,
rem and the bundle is what a recipient of the built plugin is licensed under.
copy /y LICENSE "goldsrc_dsp.vst3\Contents\Resources" >nul || goto fail
copy /y LICENSE-MIT "goldsrc_dsp.vst3\Contents\Resources" >nul || goto fail

rem The CLAP build is a single file with its skin and pictures in the folder of the same name next to it.
rem Where it lands is the SDK's business, so the file is looked for under the build tree instead of
rem hardcoding the directory, the way build.sh does for the Linux module.
set "CLAP_FILE="
for /f "delims=" %%f in ('dir /b /s "cpp\build\goldsrc_dsp.clap" 2^>nul') do set "CLAP_FILE=%%f"
if not defined CLAP_FILE (
    echo BUILD FAILED - no goldsrc_dsp.clap under cpp\build
    goto fail
)
if exist goldsrc_dsp.clap del /q goldsrc_dsp.clap
if exist goldsrc_dsp.clap.resources rd /s /q goldsrc_dsp.clap.resources
copy /y "%CLAP_FILE%" "goldsrc_dsp.clap" >nul || goto fail
xcopy /e /i /y "%CLAP_FILE%.resources" "goldsrc_dsp.clap.resources" >nul || goto fail
copy /y LICENSE "goldsrc_dsp.clap.resources" >nul || goto fail
copy /y LICENSE-MIT "goldsrc_dsp.clap.resources" >nul || goto fail

rem %LOCALAPPDATA%\Programs\Common\CLAP is one of the two directories a CLAP host is required to search,
rem and unlike the VST3 folder below it needs no administrator.
set "CLAP_DIR=%LOCALAPPDATA%\Programs\Common\CLAP"
echo Installing CLAP into "%CLAP_DIR%"...
if not exist "%CLAP_DIR%" mkdir "%CLAP_DIR%"
copy /y "goldsrc_dsp.clap" "%CLAP_DIR%\" >nul || goto noclap
rd /s /q "%CLAP_DIR%\goldsrc_dsp.clap.resources" 2>nul
xcopy /e /i /y "goldsrc_dsp.clap.resources" "%CLAP_DIR%\goldsrc_dsp.clap.resources" >nul || goto noclap

set "VST3_DIR=C:\Program Files\Common Files\VST3"
echo Installing into "%VST3_DIR%"...
robocopy "goldsrc_dsp.vst3" "%VST3_DIR%\goldsrc_dsp.vst3" /MIR /R:1 /W:1 /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 goto nocopy

echo.
echo OK: installed as "%VST3_DIR%\goldsrc_dsp.vst3"
echo       and as "%CLAP_DIR%\goldsrc_dsp.clap"
pause
exit /b 0

:noclap
echo.
echo Built into "%~dp0goldsrc_dsp.clap", but "%CLAP_DIR%" could not be written.
echo A CLAP host can be pointed at the folder next to this file instead.
pause
exit /b 1

:nocopy
echo.
echo Both builds are staged next to this file, but "%VST3_DIR%" could not be written.
echo Run this file as administrator, or close the host if it still holds the plugin.
pause
exit /b 1

:fail
echo.
echo BUILD FAILED - see the messages above.
pause
exit /b 1
