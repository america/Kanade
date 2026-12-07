@echo off
chcp 65001 >nul
setlocal

net session >nul 2>&1
if %errorlevel% neq 0 (
    echo [エラー] 管理者権限で実行してください（右クリック → 管理者として実行）。
    pause
    exit /b 1
)

set "DST_DIR=%ProgramFiles%\Kanade"

if exist "%DST_DIR%\kanade_tsf.dll" (
    regsvr32 /u /s "%DST_DIR%\kanade_tsf.dll"
)

if exist "%DST_DIR%" (
    rmdir /S /Q "%DST_DIR%" 2>nul
)

echo アンインストール処理が完了しました。
echo （使用中のアプリが残っている場合は Windows を再起動するとファイルも完全に消えます）
pause
