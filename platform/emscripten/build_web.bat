@echo off
rem Runs build_web.py with the Python that comes with emsdk (no separate Python install needed).
rem
rem   build_web.bat "F:\path\to\emsdk" [build_web.py options]
rem   build_web.bat "F:\path\to\emsdk" --install D:\solar2d_normal
rem   build_web.bat "F:\path\to\emsdk" --sdl 3 --install D:\solar2d_normal
rem
rem Without the emsdk folder, EMSDK must be set (emsdk_env.bat sets it).

setlocal EnableDelayedExpansion

rem this folder (read before "shift", which also shifts %0)
set "SCRIPT_DIR=%~dp0"

set "EMSDK_DIR=%~1"
if "%EMSDK_DIR%"=="" goto use_env
if "%EMSDK_DIR:~0,2%"=="--" goto use_env
shift
goto have_emsdk

:use_env
set "EMSDK_DIR=%EMSDK%"

:have_emsdk
if "%EMSDK_DIR%"=="" (
	echo Usage: build_web.bat "C:\path\to\emsdk" [options]
	exit /b 1
)
if not exist "%EMSDK_DIR%\emsdk.py" (
	echo Not an emsdk folder: "%EMSDK_DIR%"
	exit /b 1
)

rem Python: emsdk's own (emsdk\python\<version>\python.exe), else the "py" launcher, else python / python3.
rem Each candidate is test-run: "python" can be the Microsoft Store placeholder, which does nothing.
set "PY="
set "PYARG="
for /d %%D in ("%EMSDK_DIR%\python\*") do (
	if not defined PY if exist "%%D\python.exe" (
		"%%D\python.exe" -c "import sys" >nul 2>nul && set "PY=%%D\python.exe"
	)
)
if not defined PY (
	py -3 -c "import sys" >nul 2>nul && set "PY=py" && set "PYARG=-3"
)
if not defined PY (
	py -c "import sys" >nul 2>nul && set "PY=py"
)
if not defined PY (
	python -c "import sys" >nul 2>nul && set "PY=python"
)
if not defined PY (
	python3 -c "import sys" >nul 2>nul && set "PY=python3"
)
if not defined PY (
	echo No working Python found: tried "%EMSDK_DIR%\python", py, python, python3.
	exit /b 1
)

rem remaining arguments for build_web.py
set "ARGS="
:collect
if "%~1"=="" goto run
set ARGS=!ARGS! %1
shift
goto collect

:run
echo Python: %PY% %PYARG%
"%PY%" %PYARG% --version
"%PY%" %PYARG% "%SCRIPT_DIR%build_web.py" --emsdk "%EMSDK_DIR%" %ARGS%
exit /b %ERRORLEVEL%
