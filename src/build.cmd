@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
set "sdk=C:\Program Files (x86)\Windows Kits\10"
set "inc=%sdk%\Include\10.0.26100.0"
set "libkit=%sdk%\Lib\10.0.26100.0"
set "INCLUDE=%inc%\um;%inc%\shared;%inc%\ucrt;%INCLUDE%"
set "LIB=%libkit%\um\x64;%libkit%\ucrt\x64;%LIB%"
pushd "%~dp0"
if not exist build mkdir build
pushd build
cl /nologo /utf-8 /EHsc /std:c++20 /permissive- /O2 /W4 /MT /MP /DNOMINMAX /DUNICODE /D_UNICODE /c ..\resource.cpp ..\palette.cpp ..\scene.cpp ..\viewport.cpp ..\preview.cpp || exit /b 1
lib /nologo /OUT:BryceCore64.lib resource.obj palette.obj scene.obj viewport.obj preview.obj || exit /b 1
if not exist ..\..\lib mkdir ..\..\lib
copy /Y BryceCore64.lib ..\..\lib\BryceCore64.lib >NUL || exit /b 1
if /i "%~1"=="core" (
  cl /nologo /utf-8 /EHsc /std:c++20 /permissive- /O2 /W4 /MT /DNOMINMAX /DUNICODE /D_UNICODE ..\scenecheck.cpp BryceCore64.lib /Fe:SceneCheck.exe /link /MACHINE:X64 || exit /b 1
  exit /b 0
)
"%sdk%\bin\10.0.26100.0\x64\rc.exe" /nologo /fo editor.res ..\editor.rc || exit /b 1
if exist ..\..\Editor64.exe (
  echo Refusing to overwrite a published release. Use a new version folder.
  exit /b 2
)
cl /nologo /utf-8 /EHsc /std:c++20 /permissive- /O2 /W4 /MT /DUNICODE /D_UNICODE ..\main.cpp editor.res BryceCore64.lib user32.lib gdi32.lib gdiplus.lib comdlg32.lib /Fe:..\..\Editor64.exe /link /SUBSYSTEM:WINDOWS /MACHINE:X64 || exit /b 1
popd
popd
