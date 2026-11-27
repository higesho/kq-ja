@echo off
rem build.bat        : release (out\dsound.dll)
rem build.bat test   : test build (out_test\dsound.dll, KQJP\kqjp_test.log)
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
cd /d "%~dp0"
set OUT=out
set EXTRA=
set SRC=main.c proxy.c text.c msg.c testcmd.c
if "%1"=="test" set OUT=out_test
if "%1"=="test" set EXTRA=/DKQJP_TEST
if not exist %OUT% mkdir %OUT%
cl /nologo /O2 /MT /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS %EXTRA% /LD %SRC% /Fo:%OUT%\ /Fe:%OUT%\dsound.dll /link /DEF:dsound.def kernel32.lib user32.lib gdi32.lib
