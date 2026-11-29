@echo off
setlocal
rem Hotfix build: rebuilds the 1.7 DLL for the current version.txt and packs ONLY the DLL
rem (plus a matching source zip) as SFF-<ver>-1.7-hotfix.zip. Release archives are not touched.
cd /d "%~dp0"
echo running> hotfix17.status
if "%VCPKG_ROOT%"=="" set VCPKG_ROOT=C:\vcpkg
where cmake >nul 2>nul
if errorlevel 1 set "PATH=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%PATH%"

set /p VER=<version.txt
for /f "tokens=* delims= " %%v in ("%VER%") do set VER=%%v
set "ZIP=SFF-%VER%-1.7-hotfix.zip"
set "SRCZIP=SFF-%VER%-1.7-hotfix-source.zip"

> hotfix17.log echo === SFF %VER% 1.7 hotfix ===
if exist "%ZIP%" (
  >> hotfix17.log echo %ZIP% already exists - not overwriting.
  goto fail
)
if exist "%SRCZIP%" (
  >> hotfix17.log echo %SRCZIP% already exists - not overwriting.
  goto fail
)
if not exist extern\clib17\CMakeLists.txt (
  if not exist extern\clib17 mkdir extern\clib17
  tar -x -f extern\clib17.zip -C extern\clib17 >> hotfix17.log 2>&1
  if errorlevel 1 goto fail
)
>> hotfix17.log echo === configure ===
cmake --preset release17 >> hotfix17.log 2>&1
if errorlevel 1 goto fail
>> hotfix17.log echo === build ===
cmake --build C:/dev/_build/SFF17 --config RelWithDebInfo >> hotfix17.log 2>&1
if errorlevel 1 goto fail

if exist hotfix17 rmdir /s /q hotfix17
mkdir hotfix17\SKSE\Plugins
copy /y C:\dev\_build\SFF17\RelWithDebInfo\SFF.dll hotfix17\SKSE\Plugins\ >> hotfix17.log
tar -a -c -f "%ZIP%" -C hotfix17 SKSE/Plugins/SFF.dll >> hotfix17.log 2>&1
if errorlevel 1 goto fail
>> hotfix17.log echo packaged %ZIP%
tar -a -c -f "%SRCZIP%" --exclude=__pycache__ --exclude=UIExt.* --exclude=UIExtMenus.* src include tools data licenses extern/clib17.zip extern/thirdparty-src CMakeLists.txt CMakePresets.json vcpkg.json build.bat build17.bat hotfix17.bat version.txt CREDITS.md README.md dist/SFF.esp dist/Seq dist/SKSE/Plugins/SFF.ini >> hotfix17.log 2>&1
if errorlevel 1 goto fail
>> hotfix17.log echo packaged %SRCZIP%
echo ok> hotfix17.status
exit /b 0

:fail
echo fail> hotfix17.status
exit /b 1
