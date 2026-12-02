@echo off
cd /d "%~dp0"

if not exist "FairlyOddParents.iso" (
    echo ERROR: FairlyOddParents.iso is missing.
    echo Place the original game ISO beside this launcher.
    pause
    exit /b 2
)

if not exist "main.dol" (
    echo ERROR: main.dol is missing.
    pause
    exit /b 3
)

FairlyOddParents.exe "FairlyOddParents.iso" "main.dol" > boot.log 2>&1
set RESULT=%ERRORLEVEL%

type boot.log
echo.
echo Executable exit code: %RESULT%
pause
