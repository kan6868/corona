@echo off
rem Builds a Solar2D C/C++ plugin for HTML5. Run without arguments to see the options.
rem Run emsdk_env.bat of Emscripten SDK 2.0.34 in the same console first.
setlocal
set "PYTHON_EXE=%EMSDK_PYTHON%"
if not defined PYTHON_EXE set "PYTHON_EXE=python"
"%PYTHON_EXE%" "%~dp0build_plugin.py" %*
exit /b %ERRORLEVEL%
