@echo off
setlocal enabledelayedexpansion
set "FXC="
if defined DXSDK_DIR if exist "%DXSDK_DIR%\Utilities\bin\x86\fxc.exe" set "FXC=%DXSDK_DIR%\Utilities\bin\x86\fxc.exe"
if not defined FXC for %%p in (fxc.exe) do if not "%%~$PATH:p"=="" set "FXC=%%~$PATH:p"
if not defined FXC (
	for /d %%d in ("%ProgramFiles(x86)%\Windows Kits\10\bin\10.*") do (
		if exist "%%~fd\x64\fxc.exe" set "FXC=%%~fd\x64\fxc.exe"
		if not exist "%%~fd\x64\fxc.exe" if exist "%%~fd\x86\fxc.exe" set "FXC=%%~fd\x86\fxc.exe"
	)
)
if not defined FXC (
	echo Error: fxc.exe not found in DXSDK_DIR, PATH, or Windows Kits 10.
	exit /b 1
)
if not exist obj mkdir obj
if /i "%~1"=="terrain" goto terrain

for %%f in (*PS.hlsl) do (
	if /i not "%%~nxf"=="ocean_PS.hlsl" if /i not "%%~nxf"=="terrain_PS.hlsl" (
		"%FXC%" /T ps_2_0 /nologo /E main /Fo obj\%%~nf.cso %%f
		if errorlevel 1 exit /b 1
	)
)
for %%f in (*VS.hlsl) do (
	if /i not "%%~nxf"=="ocean_VS.hlsl" if /i not "%%~nxf"=="terrain_VS.hlsl" (
		"%FXC%" /T vs_2_0 /nologo /E main /Fo obj\%%~nf.cso %%f
		if errorlevel 1 exit /b 1
	)
)
"%FXC%" /T ps_3_0 /nologo /E main /Fo obj\ocean_PS.cso ocean_PS.hlsl
if errorlevel 1 exit /b 1
"%FXC%" /T vs_3_0 /nologo /E main /Fo obj\ocean_VS.cso ocean_VS.hlsl
if errorlevel 1 exit /b 1

:terrain
call :terrainShader terrain_VS vs_3_0 terrain_VS || exit /b 1
call :terrainShader terrain_VS vs_3_0 terrain_dual_VS /DTERRAIN_DUAL || exit /b 1
call :terrainShader terrain_PS ps_3_0 terrain_PS || exit /b 1
exit /b 0

:terrainShader
"%FXC%" /T %2 /nologo /E main %4 /Fo obj\%3.cso /Fh obj\%3.inc /Vn %3_cso %1.hlsl
exit /b %errorlevel%
