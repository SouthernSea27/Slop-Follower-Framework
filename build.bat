@echo off
setlocal
cd /d "%~dp0"
echo running> build.status
if "%VCPKG_ROOT%"=="" set VCPKG_ROOT=C:\vcpkg
where cmake >nul 2>nul
if errorlevel 1 set "PATH=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%PATH%"

set /p VER=<version.txt
for /f "tokens=* delims= " %%v in ("%VER%") do set VER=%%v
set "ZIP=SFF-%VER%.zip"
set "SRCZIP=SFF-%VER%-source.zip"

> build.log echo === SFF %VER% ===
if exist "%SRCZIP%" (
  >> build.log echo %SRCZIP% already exists - bump version.txt instead of overwriting a release.
  goto fail
)
if exist "%ZIP%" (
  >> build.log echo %ZIP% already exists - bump version.txt instead of overwriting a release.
  goto fail
)

>> build.log echo === configure ===
cmake --preset release >> build.log 2>&1
if errorlevel 1 goto fail
>> build.log echo === build ===
cmake --build C:/dev/_build/SFF --config RelWithDebInfo >> build.log 2>&1
if errorlevel 1 goto fail

if not exist dist\SKSE\Plugins mkdir dist\SKSE\Plugins
copy /y C:\dev\_build\SFF\RelWithDebInfo\SFF.dll dist\SKSE\Plugins\ >> build.log
if exist dist\SKSE\Plugins\SFF.pdb del /q dist\SKSE\Plugins\SFF.pdb
if exist dist\SKSE\Plugins\SFF_Licenses rmdir /s /q dist\SKSE\Plugins\SFF_Licenses
mkdir dist\SKSE\Plugins\SFF_Licenses
copy /y licenses\common\* dist\SKSE\Plugins\SFF_Licenses\ >> build.log
copy /y licenses\se-ae\* dist\SKSE\Plugins\SFF_Licenses\ >> build.log
tar -a -c -f "%ZIP%" -C dist SFF.esp Seq SKSE >> build.log 2>&1
if errorlevel 1 goto fail
>> build.log echo packaged %ZIP%
set "UPDZIP=SFF-%VER%-update.zip"
if exist "%UPDZIP%" goto fail
tar -a -c -f "%UPDZIP%" -C dist SFF.esp SKSE/Plugins/SFF.dll >> build.log 2>&1
if errorlevel 1 goto fail
>> build.log echo packaged %UPDZIP%
tar -a -c -f "%SRCZIP%" --exclude=__pycache__ --exclude=UIExt.* --exclude=UIExtMenus.* src include tools data licenses extern/clib17.zip extern/thirdparty-src CMakeLists.txt CMakePresets.json vcpkg.json build.bat build17.bat version.txt CREDITS.md README.md dist/SFF.esp dist/Seq dist/SKSE/Plugins/SFF.ini >> build.log 2>&1
if errorlevel 1 goto fail
>> build.log echo packaged %SRCZIP%
echo ok> build.status
echo Build OK: %ZIP%
exit /b 0

:fail
echo fail> build.status
echo Build FAILED, see build.log
exit /b 1
