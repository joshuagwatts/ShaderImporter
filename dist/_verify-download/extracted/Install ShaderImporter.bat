@echo off
title ShaderImporter Beta 2v
cd /d "%~dp0"
if not exist "%~dp0ShaderImporterBeta_2v.exe" (
  echo Missing ShaderImporterBeta_2v.exe in this folder.
  pause
  exit /b 1
)
start "" "%~dp0ShaderImporterBeta_2v.exe"
