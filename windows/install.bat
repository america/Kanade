@echo off
chcp 65001 >nul
setlocal

net session >nul 2>&1
if %errorlevel% neq 0 (
    echo [エラー] 管理者権限で実行してください（右クリック → 管理者として実行）。
    pause
    exit /b 1
)

set "SRC_DIR=%~dp0"
set "DST_DIR=%ProgramFiles%\Kanade"

echo Kanade Windows 版をインストールします: %DST_DIR%
if not exist "%DST_DIR%" mkdir "%DST_DIR%"
if not exist "%DST_DIR%\dict" mkdir "%DST_DIR%\dict"

if exist "%DST_DIR%\kanade_tsf.dll" ren "%DST_DIR%\kanade_tsf.dll" "kanade_tsf_%RANDOM%.old" 2>nul
copy /Y "%SRC_DIR%kanade_tsf.dll" "%DST_DIR%\kanade_tsf.dll" >nul
copy /Y "%SRC_DIR%dict\SKK-JISYO.L" "%DST_DIR%\dict\SKK-JISYO.L" >nul
copy /Y "%SRC_DIR%dict\mozc.bin" "%DST_DIR%\dict\mozc.bin" >nul
copy /Y "%SRC_DIR%dict\id.def" "%DST_DIR%\dict\id.def" >nul

rem Windows 11 のモダンアプリ（メモ帳等）からも読み込めるよう権限を付与
icacls "%DST_DIR%" /grant "*S-1-15-2-1:(OI)(CI)(RX)" /T /Q >nul

regsvr32 /s "%DST_DIR%\kanade_tsf.dll"
if %errorlevel% neq 0 (
    echo [エラー] regsvr32 の登録に失敗しました。
    pause
    exit /b 1
)

echo.
echo インストール完了！
echo タスクバー右下の入力切替（または Win + Space）で「Kanade」を選んで使えます。
echo （半角/全角 または Alt + ` でかな／直接入力を切り替えられます）
pause
