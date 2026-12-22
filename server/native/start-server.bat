@echo off
rem Starts the Iraklia server for the local network and the internet. Options: iraklia-server --help
cd /d "%~dp0"
iraklia-server.exe --host 0.0.0.0 %*
if errorlevel 1 pause
