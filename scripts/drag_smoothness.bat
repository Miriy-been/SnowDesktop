@echo off
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0drag_smoothness.ps1" %*
exit /b %ERRORLEVEL%
