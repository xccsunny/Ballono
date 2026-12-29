@echo off
cd /d "%~dp0"
where py >nul 2>nul
if errorlevel 1 (
    python -c "import secrets; print(secrets.token_hex(24))"
) else (
    py -3 -c "import secrets; print(secrets.token_hex(24))"
)
echo.
echo Keep this new token privately. Use the SAME token in Gateway and ESP32.
pause
