@echo off
title RC Configurator
set "PY=%USERPROFILE%\.platformio\penv\Scripts\python.exe"
if not exist "%PY%" (
  echo PlatformIO was not found. Open this project in VS Code with the PlatformIO extension first.
  pause
  exit /b 1
)
"%PY%" -B "%~dp0tools\configurator\server.py"
if errorlevel 1 pause
