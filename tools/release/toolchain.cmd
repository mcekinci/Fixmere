@echo off
rem Prints the compiler banner and the Windows SDK version for the release receipt.
call "%~dp0..\vcvars.cmd" amd64 >nul 2>&1 || exit /b 1
cl 2>&1 | findstr /b "Microsoft"
echo SDK %WindowsSDKVersion%
exit /b 0
