@echo off
chcp 65001 >nul
setlocal

net session >nul 2>&1
if %errorlevel% neq 0 (
    echo [エラー] 右クリック →「管理者として実行」で開いてください。
    pause
    exit /b 1
)

echo 最新の Kanade Windows 版を確認しています...
for /f "usebackq delims=" %%U in (`powershell -NoProfile -Command "(irm 'https://api.github.com/repos/america/Kanade/releases').assets | Where-Object { $_.name -like 'Kanade-*-Windows-x64.zip' } | Select-Object -First 1 -ExpandProperty browser_download_url"`) do set "URL=%%U"

if "%URL%"=="" (
    echo [エラー] ダウンロード URL を取得できませんでした。
    pause
    exit /b 1
)

echo ダウンロード中: %URL%
set "ZIP=%TEMP%\kanade-latest.zip"
set "DIR=%TEMP%\kanade-latest"
if exist "%DIR%" rmdir /s /q "%DIR%"
mkdir "%DIR%"

curl -L -o "%ZIP%" "%URL%"
if %errorlevel% neq 0 (
    echo [エラー] ダウンロードに失敗しました。
    pause
    exit /b 1
)

tar -xf "%ZIP%" -C "%DIR%"
if %errorlevel% neq 0 (
    echo [エラー] 展開に失敗しました。
    pause
    exit /b 1
)

call "%DIR%\install.bat"
