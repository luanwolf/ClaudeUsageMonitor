@echo off
rem Builds ClaudeUsage.exe with MSVC (Visual Studio 2022 Build Tools).
setlocal
cd /d "%~dp0"
rem vcvars calls vswhere, which the Build Tools installer does not put on PATH
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
where cl.exe >nul 2>&1 || call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist build mkdir build
if not defined APP_VERSION set APP_VERSION=1.1.0
for /f "tokens=1-3 delims=." %%a in ("%APP_VERSION%") do rc.exe /nologo /DVER_MAJOR=%%a /DVER_MINOR=%%b /DVER_PATCH=%%c /DVER_STR=\"%APP_VERSION%\" /fo build\app.res res\app.rc || exit /b 1
cl.exe /nologo /std:c++17 /permissive- /O2 /EHsc /utf-8 /W3 /MT ^
    /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /D_UNICODE /DUNICODE /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /DAPP_VERSION=\"%APP_VERSION%\" ^
    /c src\*.cpp /Fobuild\ || exit /b 1
link.exe /nologo /SUBSYSTEM:WINDOWS /ENTRY:wWinMainCRTStartup /OPT:REF build\*.obj build\app.res ^
    ole32.lib oleaut32.lib comctl32.lib gdi32.lib user32.lib shell32.lib advapi32.lib ^
    runtimeobject.lib winhttp.lib version.lib uuid.lib bcrypt.lib d3d11.lib dxgi.lib d2d1.lib dcomp.lib dwmapi.lib uxtheme.lib ^
    /OUT:ClaudeUsage.exe || exit /b 1
echo Built ClaudeUsage.exe %APP_VERSION%
