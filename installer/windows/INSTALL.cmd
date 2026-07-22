@echo off
setlocal EnableExtensions EnableDelayedExpansion
title ShaderImporter Beta - Install for Resolume 6+
color 0A
cd /d "%~dp0"

echo.
echo  ============================================
echo   ShaderImporter Beta  -  Resolume 6+
echo  ============================================
echo.
echo  This is INSTALL.cmd  (Command Prompt only).
echo  No PowerShell. No .NET installer GUI.
echo.

set "DLL=%~dp0ShadertoyLoader4.dll"
if not exist "%DLL%" (
  echo  ERROR: ShadertoyLoader4.dll missing.
  echo  Unzip the FULL folder from the release, then run INSTALL.cmd.
  echo.
  pause
  exit /b 1
)

set "DOCS=%USERPROFILE%\Documents"
set "SAMPLES=%DOCS%\ShaderImporter Samples"
set "COUNT=0"

call :InstallIfParentExists "%DOCS%\Resolume Arena"
call :InstallIfParentExists "%DOCS%\Resolume Avenue"
call :InstallIfParentExists "%DOCS%\Resolume Arena 7"
call :InstallIfParentExists "%DOCS%\Resolume Avenue 7"
call :InstallIfParentExists "%DOCS%\Resolume Arena 6"
call :InstallIfParentExists "%DOCS%\Resolume Avenue 6"
call :InstallIfParentExists "%DOCS%\Resolume"

if exist "%USERPROFILE%\OneDrive\Documents" (
  call :InstallIfParentExists "%USERPROFILE%\OneDrive\Documents\Resolume Arena"
  call :InstallIfParentExists "%USERPROFILE%\OneDrive\Documents\Resolume Avenue"
  call :InstallIfParentExists "%USERPROFILE%\OneDrive\Documents\Resolume Arena 6"
  call :InstallIfParentExists "%USERPROFILE%\OneDrive\Documents\Resolume Avenue 6"
)

echo.
if "!COUNT!"=="0" (
  echo  No Resolume Extra Effects folder found automatically.
  echo.
  echo  Paste the FULL path to Extra Effects, then press Enter.
  echo  Example: C:\Users\You\Documents\Resolume Arena\Extra Effects
  echo.
  set /p CUSTOM=Path: 
  if not "!CUSTOM!"=="" (
    if not exist "!CUSTOM!" mkdir "!CUSTOM!" 2>nul
    copy /Y "%DLL%" "!CUSTOM!\ShadertoyLoader4.dll" >nul
    if exist "!CUSTOM!\ShadertoyLoader4.dll" (
      echo  Installed to: !CUSTOM!
      set /a COUNT+=1
    ) else (
      echo  ERROR: copy failed for that path.
    )
  )
)

echo.
echo  Installing sample shaders...
if not exist "%SAMPLES%" mkdir "%SAMPLES%" 2>nul
if exist "%~dp0samples\apollonian.glsl" copy /Y "%~dp0samples\apollonian.glsl" "%SAMPLES%\" >nul
if exist "%~dp0samples\kaleido-raymarch.glsl" copy /Y "%~dp0samples\kaleido-raymarch.glsl" "%SAMPLES%\" >nul
echo  Samples: %SAMPLES%

echo.
echo  --------------------------------------------
if "!COUNT!"=="0" (
  echo  Nothing was installed. Re-run and enter your Extra Effects path.
) else (
  echo  Installed to !COUNT! location^(s^).
  echo.
  echo  NEXT:
  echo   1. Fully quit Resolume
  echo   2. Reopen Resolume 6+
  echo   3. Add SOURCE: ShaderToy v4
  echo   4. Sample - Apollonian  OR  Paste path
)
echo  --------------------------------------------
echo.
pause
exit /b 0

:InstallIfParentExists
set "PARENT=%~1"
if not exist "%PARENT%" goto :eof
set "TARGET=%PARENT%\Extra Effects"
if not exist "%TARGET%" mkdir "%TARGET%" 2>nul
copy /Y "%DLL%" "%TARGET%\ShadertoyLoader4.dll" >nul
if exist "%TARGET%\ShadertoyLoader4.dll" (
  echo  Installed: %TARGET%
  set /a COUNT+=1
)
goto :eof
