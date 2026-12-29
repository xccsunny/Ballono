@echo off
cd /d "%~dp0"
where py >nul 2>nul
if errorlevel 1 (
    python -u ballono_gateway_v8.py
) else (
    py -3 -u ballono_gateway_v8.py
)
echo.
echo Gateway stopped. Check the result above.
pause
