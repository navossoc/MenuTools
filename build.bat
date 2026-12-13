@echo off
setlocal

set TARGET=%1
if "%TARGET%"=="" set TARGET=all

set CONFIG=%2
if "%CONFIG%"=="" set CONFIG=Release

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1" -Target %TARGET% -Config %CONFIG%
exit /b %ERRORLEVEL%
