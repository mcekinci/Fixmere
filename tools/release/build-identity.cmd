@echo off
rem Flags consumed by the resource compiler and Setup's C++ build.
set "FIXMERE_IDENTITY_RC="
set "FIXMERE_IDENTITY_CL="
if "%FIXMERE_PUBLIC_RELEASE%"=="1" (
 set "CL=%CL% /DFIXMERE_PUBLIC_BUILD"
 exit /b 0
)
if exist "%~dp0..\..\resources\publisher_private.hpp" (
 set "FIXMERE_IDENTITY_RC=/D FIXMERE_PRIVATE_IDENTITY"
 set "FIXMERE_IDENTITY_CL=/DFIXMERE_PRIVATE_IDENTITY"
)
exit /b 0
