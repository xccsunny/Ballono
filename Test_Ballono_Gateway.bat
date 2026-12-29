@echo off
cd /d "%~dp0"
where py >nul 2>nul
if errorlevel 1 (
    python -u tools\ballono_gateway_test.py
) else (
    py -3 -u tools\ballono_gateway_test.py
)
echo.
pause
