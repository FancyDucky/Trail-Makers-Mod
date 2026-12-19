@echo off
cd /d "%~dp0"
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if not exist obj mkdir obj
cl /nologo /std:c++17 /O2 /W3 /EHs /MT /LD /utf-8 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /Foobj\ sharemod.cpp /link /DEF:sharemod.def /OUT:..\version.dll /IMPLIB:obj\version.lib
