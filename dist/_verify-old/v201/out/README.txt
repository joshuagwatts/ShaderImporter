ShaderImporterBeta_2v
=====================

Windows beta for ShaderToy v4 — Resolume Arena / Avenue 6+ only (64-bit).

SEND THIS
---------
  dist\ShaderImporterBeta_2v-Windows.zip

Friend steps: unzip → run ShaderImporterBeta_2v.exe → Install → restart Resolume
→ add ShaderToy v4 source → Sample: Apollonian

Rebuild after updating the DLL
------------------------------
  1. Copy binaries\x64\Release\ShadertoyLoader4.dll → payload\windows\
  2. powershell -ExecutionPolicy Bypass -File installer\windows\Build-ShaderImporterBeta_2v.ps1

This folder does not modify C:\Users\joshu\ffgl.
