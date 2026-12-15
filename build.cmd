@echo off
setlocal
cd /d "%~dp0"
if /i "%1"=="candidate" goto candidate
if not defined SPORE_LAUNCHER set "SPORE_LAUNCHER=%ProgramData%\SPORE ModAPI Launcher Kit"
pushd "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer" || exit /b 1
for /f "usebackq delims=" %%V in (`vswhere.exe -latest -version "[17.0,18.0)" -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "LP_VS=%%V"
popd
if not defined LP_VS (echo Visual Studio 2022 C++ Win32 tools are required. & exit /b 1)
call "%LP_VS%\Common7\Tools\VsDevCmd.bat" -arch=x86 -host_arch=x64 >nul || exit /b 1
if not exist build mkdir build
if /i "%1"=="compile-only" goto compile_mod
if /i "%2"=="dll-only" goto compile_mod
cl /nologo /std:c++17 /EHsc /utf-8 /W4 tests\world_tests.cpp /Fobuild\world_tests.obj /Febuild\world_tests.exe || exit /b 1
build\world_tests.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /W4 /DNOMINMAX tests\season_tests.cpp src\season.cpp /Fobuild\ /Febuild\season_tests.exe || exit /b 1
build\season_tests.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /W4 /DNOMINMAX tests\season_camera_tests.cpp src\season_camera.cpp /Fobuild\ /Febuild\season_camera_tests.exe || exit /b 1
build\season_camera_tests.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /W4 /DNOMINMAX tests\planet_flight_tests.cpp /Fobuild\ /Febuild\planet_flight_tests.exe || exit /b 1
build\planet_flight_tests.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /W4 tests\native_solar_entry_tests.cpp /Fobuild\ /Febuild\native_solar_entry_tests.exe || exit /b 1
build\native_solar_entry_tests.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /W4 tests\galaxy_ecology_tests.cpp /Fobuild\galaxy_ecology_tests.obj /Febuild\galaxy_ecology_tests.exe || exit /b 1
build\galaxy_ecology_tests.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /W4 tests\galaxy_evolution_tests.cpp /Fobuild\galaxy_evolution_tests.obj /Febuild\galaxy_evolution_tests.exe || exit /b 1
build\galaxy_evolution_tests.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /W4 tests\galaxy_ocean_tests.cpp /Fobuild\galaxy_ocean_tests.obj /Febuild\galaxy_ocean_tests.exe || exit /b 1
build\galaxy_ocean_tests.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /W4 tests\galaxy_society_tests.cpp /Fobuild\galaxy_society_tests.obj /Febuild\galaxy_society_tests.exe || exit /b 1
build\galaxy_society_tests.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /W4 tests\galaxy_expedition_tests.cpp /Fobuild\galaxy_expedition_tests.obj /Febuild\galaxy_expedition_tests.exe || exit /b 1
build\galaxy_expedition_tests.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /W4 tests\galaxy_species_habitat_tests.cpp /Fobuild\galaxy_species_habitat_tests.obj /Febuild\galaxy_species_habitat_tests.exe || exit /b 1
build\galaxy_species_habitat_tests.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /W4 tests\galaxy_wildlife_habitat_tests.cpp /Fobuild\galaxy_wildlife_habitat_tests.obj /Febuild\galaxy_wildlife_habitat_tests.exe || exit /b 1
build\galaxy_wildlife_habitat_tests.exe || exit /b 1
if "%1"=="test" exit /b 0
:compile_mod
set "SDK=%CD%\.deps\Spore-ModAPI"
if not exist "%SDK%\.git" git clone https://github.com/Spore-Community/Spore-ModAPI.git "%SDK%" || exit /b 1
git -C "%SDK%" checkout -q 721b87f46f3673d8fd0cf4380655b1b7e54bd969 || exit /b 1
if /i not "%1"=="compile-only" if not exist "%SDK%\lib\Release\SporeModAPIBase.lib" msbuild "%SDK%\Spore ModAPI\Spore ModAPI.vcxproj" /p:Configuration=Release /p:Platform=Win32 /p:PlatformToolset=v143 /m:3 /v:quiet || exit /b 1
set "EA=%SDK%\EASTL-3.02.01"
set "LP_DLL=LivingPlanet.dll"
set "LP_PROBE="
if /i "%1"=="core-e2e" (
    set "LP_DLL=LivingPlanet-core-e2e.dll"
    set "LP_PROBE=/DSPORE_CORE_PLAYTEST"
)
set LP_INCLUDES=/I"%SDK%\Spore ModAPI" /I"%EA%\include" /I"%EA%\test\packages\EABase\include\Common" /I"%EA%\test\packages\EAAssert\include" /I"%EA%\test\packages\EAStdC\include" /I"%SDK%\Detours\include"
set LP_SOURCES="..\.deps\Spore-ModAPI\Spore ModAPI\SourceCode\Allocator.cpp" ..\src\native_menu.cpp ..\src\native_solar.cpp ..\src\native_galaxy.cpp ..\src\universe\*.cpp ..\src\galaxy_planet_native.cpp ..\src\galaxy_planet_preview.cpp ..\src\galaxy_native_herds.cpp ..\src\galaxy_surface.cpp ..\src\galaxy_wildlife_view.cpp ..\src\galaxy_universe.cpp ..\src\space_skin.cpp ..\src\season.cpp ..\src\season_view.cpp ..\src\season_camera.cpp ..\src\mod.cpp ..\src\game_window.cpp ..\src\scene.cpp ..\src\fauna.cpp ..\src\terrain3d.cpp
set LP_OUTPUT=/Fe:%LP_DLL% /link /OPT:REF /OPT:ICF /LIBPATH:"%SDK%\lib\Release" /LIBPATH:"%SPORE_LAUNCHER%\coreLibs" SporeModAPIBase.lib SporeModAPI.lib d3d9.lib d3dcompiler.lib gdi32.lib user32.lib winmm.lib shell32.lib comctl32.lib windowscodecs.lib ole32.lib
if /i "%1"=="compile-only" set "LP_OUTPUT=/c"
pushd build || exit /b 1
cl %LP_PROBE% /MP4 /nologo /LD /MD /EHsc /std:c++17 /utf-8 /O2 /Gy /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS /wd4828 %LP_INCLUDES% %LP_SOURCES% %LP_OUTPUT%
if errorlevel 1 goto done
if /i "%1"=="compile-only" goto done
cl /nologo /MD /EHsc /std:c++17 /utf-8 /O2 /Gy /DNOMINMAX /DWIN32_LEAN_AND_MEAN /wd4828 %LP_INCLUDES% ..\tests\campaign_format_tests.cpp campaign_format.obj species_models.obj /Fe:campaign_format_tests.exe /link /OPT:REF || goto done
campaign_format_tests.exe || goto done
cl /nologo /MD /EHsc /std:c++17 /utf-8 /O2 /Gy /DNOMINMAX /DWIN32_LEAN_AND_MEAN /wd4828 %LP_INCLUDES% ..\tests\planet_inventory_tests.cpp inventory_actions.obj /Fe:planet_inventory_tests.exe /link /OPT:REF || goto done
planet_inventory_tests.exe
:done
set "LP_RESULT=%errorlevel%"
popd
exit /b %LP_RESULT%

:candidate
python tools/check_release.py --build-dll
exit /b %errorlevel%
