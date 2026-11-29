@echo off
setlocal
cd /d "%~dp0"
echo running> build17.status
if "%VCPKG_ROOT%"=="" set VCPKG_ROOT=C:\vcpkg
where cmake >nul 2>nul
if errorlevel 1 set "PATH=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%PATH%"

set /p VER=<version.txt
for /f "tokens=* delims= " %%v in ("%VER%") do set VER=%%v
set "ZIP=SFF-%VER%-1.7.zip"
set "SRCZIP=SFF-%VER%-1.7-source.zip"

> build17.log echo === SFF %VER% for Skyrim 1.7.x ===
if exist "%SRCZIP%" (
  >> build17.log echo %SRCZIP% already exists - bump version.txt instead of overwriting a release.
  goto fail
)
if exist "%ZIP%" (
  >> build17.log echo %ZIP% already exists - bump version.txt instead of overwriting a release.
  goto fail
)

if not exist extern\clib17\CMakeLists.txt (
  >> build17.log echo === unpacking extern\clib17.zip ===
  if not exist extern\clib17 mkdir extern\clib17
  tar -x -f extern\clib17.zip -C extern\clib17 >> build17.log 2>&1
  if errorlevel 1 goto fail
)
>> build17.log echo === configure ===
cmake --preset release17 >> build17.log 2>&1
if errorlevel 1 goto fail
>> build17.log echo === build ===
cmake --build C:/dev/_build/SFF17 --config RelWithDebInfo >> build17.log 2>&1
if errorlevel 1 goto fail

rem Separate staging folder so the 1.6 dist stays untouched.
if exist dist17 rmdir /s /q dist17
mkdir dist17\SKSE\Plugins
xcopy /e /i /y dist\Seq dist17\Seq >> build17.log
copy /y dist\SFF.esp dist17\ >> build17.log
copy /y dist\SKSE\Plugins\SFF.ini dist17\SKSE\Plugins\ >> build17.log
copy /y C:\dev\_build\SFF17\RelWithDebInfo\SFF.dll dist17\SKSE\Plugins\ >> build17.log
mkdir dist17\SKSE\Plugins\SFF_Licenses
copy /y licenses\common\* dist17\SKSE\Plugins\SFF_Licenses\ >> build17.log
copy /y licenses\1.7\* dist17\SKSE\Plugins\SFF_Licenses\ >> build17.log
tar -a -c -f "%ZIP%" -C dist17 SFF.esp Seq SKSE >> build17.log 2>&1
if errorlevel 1 goto fail
>> build17.log echo packaged %ZIP%
set "UPDZIP=SFF-%VER%-1.7-update.zip"
if exist "%UPDZIP%" goto fail
tar -a -c -f "%UPDZIP%" -C dist17 SFF.esp SKSE/Plugins/SFF.dll >> build17.log 2>&1
if errorlevel 1 goto fail
>> build17.log echo packaged %UPDZIP%
tar -a -c -f "%SRCZIP%" --exclude=__pycache__ --exclude=UIExt.* --exclude=UIExtMenus.* src include tools data licenses extern/clib17.zip extern/thirdparty-src CMakeLists.txt CMakePresets.json vcpkg.json build.bat build17.bat version.txt CREDITS.md README.md dist/SFF.esp dist/Seq dist/SKSE/Plugins/SFF.ini >> build17.log 2>&1
if errorlevel 1 goto fail
>> build17.log echo packaged %SRCZIP%
echo ok> build17.status
echo Build OK (1.7): %ZIP%
exit /b 0

:fail
echo fail> build17.status
echo Build FAILED, see build17.log
exit /b 1
