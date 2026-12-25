@echo off
rem Builds the release app template and its engine DLL twice, without and with link-time code generation,
rem and puts the results into LtoComparison\off and LtoComparison\on.
setlocal
cd /d "%~dp0"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
   echo ERROR: Visual Studio is not found.
   exit /b 1
)
set "MSBUILD="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do set "MSBUILD=%%i"
if not defined MSBUILD (
   echo ERROR: MSBuild is not found.
   exit /b 1
)

if not exist LtoComparison mkdir LtoComparison
echo *> LtoComparison\.gitignore

call :build false off || exit /b 1
call :build true on || exit /b 1

echo.
echo Size of the engine:
for %%i in (off on) do for %%f in ("LtoComparison\%%i\CoronaLabs.Corona.Native.dll") do echo    %%i: %%~zf bytes
exit /b 0

:build
echo Building with link-time code generation %2...
set "Solar2DLto=%1"
"%MSBUILD%" Corona.Shell.sln /t:Rebuild /m /nologo /v:minimal /p:Configuration=Release /p:Platform=Win32
if errorlevel 1 (
   echo ERROR: build failed.
   exit /b 1
)
if not exist "LtoComparison\%2" mkdir "LtoComparison\%2"
copy /y "Corona.Native.Library.Win32\Release.App\Win32\Corona.Native.Library.Win32\CoronaLabs.Corona.Native.dll" "LtoComparison\%2" >nul || exit /b 1
exit /b 0
