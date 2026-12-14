@echo off
setlocal
cd /d "%~dp0"
if "%~1"=="" goto usage
if "%~2"=="" goto usage
python tools/check_release.py --tag "%~1" || exit /b 1
call check.cmd || exit /b 1
call build.cmd candidate || exit /b 1
python package.py || exit /b 1
python tools/check_release.py --tag "%~1" --package build/LivingPlanet.sporemod || exit /b 1
call build.cmd core-e2e dll-only || exit /b 1
python tests/core_campaign_e2e.py "%~2" --built-probe || exit /b 1
python tests/atlas_lineage_e2e.py --built-probe || exit /b 1
exit /b 0

:usage
echo Usage: release-check.cmd vX.Y.Z path-to-private-fixture
exit /b 2
