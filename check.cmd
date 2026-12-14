@echo off
setlocal
cd /d "%~dp0"
set "CHECK_PY=build\check-env\Scripts\python.exe"
if not exist "%CHECK_PY%" (
    python -m venv build\check-env || exit /b 1
)
"%CHECK_PY%" -m pip --disable-pip-version-check install --quiet -r requirements-lint.txt || exit /b 1
"%CHECK_PY%" tools/check_release.py || exit /b 1
"%CHECK_PY%" -m unittest discover -s tests -p "test_*.py" || exit /b 1
"%CHECK_PY%" -m ruff check . || exit /b 1
if not exist build\cppcheck-cache mkdir build\cppcheck-cache || exit /b 1
"%CHECK_PY%" -m cppcheck --cppcheck-build-dir=build\cppcheck-cache --quiet -j 4 --std=c++17 --platform=win32W --error-exitcode=1 src tests || exit /b 1
rem Analyze the same C++ translation units that the fast suite executes.
set "CL=/analyze /we6001 /we6011 /we6385 /we6386 /we6336 %CL%"
call build.cmd test
exit /b %errorlevel%
