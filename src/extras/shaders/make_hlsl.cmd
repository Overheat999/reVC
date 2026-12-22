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
if /i "%~1"=="sky" goto sky
if /i "%~1"=="grass" goto grass

for %%f in (*PS.hlsl) do (
	if /i not "%%~nxf"=="ocean_PS.hlsl" if /i not "%%~nxf"=="terrain_PS.hlsl" if /i not "%%~nxf"=="sky_PS.hlsl" (
		"%FXC%" /T ps_2_0 /nologo /E main /Fo obj\%%~nf.cso %%f
		if errorlevel 1 exit /b 1
	)
)
for %%f in (*VS.hlsl) do (
	if /i not "%%~nxf"=="ocean_VS.hlsl" if /i not "%%~nxf"=="terrain_VS.hlsl" if /i not "%%~nxf"=="sky_VS.hlsl" (
		"%FXC%" /T vs_2_0 /nologo /E main /Fo obj\%%~nf.cso %%f
		if errorlevel 1 exit /b 1
	)
)
"%FXC%" /T ps_3_0 /nologo /E main /Fo obj\ocean_PS.cso ocean_PS.hlsl
if errorlevel 1 exit /b 1
"%FXC%" /T vs_3_0 /nologo /E main /Fo obj\ocean_VS.cso ocean_VS.hlsl
if errorlevel 1 exit /b 1

:terrain
call :compileSM3 terrain_VS vs_3_0 terrain_VS || exit /b 1
call :compileSM3 terrain_VS vs_3_0 terrain_dual_VS /DTERRAIN_DUAL || exit /b 1
call :compileSM3 terrain_PS ps_3_0 terrain_PS || exit /b 1
if /i "%~1"=="terrain" exit /b 0

:sky
call :compileSM3 sky_VS vs_3_0 sky_VS || exit /b 1
call :compileSM3 sky_PS ps_3_0 sky_PS || exit /b 1
call :compileSM3 sky_PS ps_3_0 sky_lo_PS /DSKY_LOW || exit /b 1
if /i "%~1"=="sky" exit /b 0

:grass
call :compileSM3 grass_VS vs_2_0 grass_VS || exit /b 1
call :compileSM3 grass_PS ps_2_0 grass_PS || exit /b 1
exit /b 0

:compileSM3
"%FXC%" /T %2 /nologo /E main %4 /Fo obj\%3.cso %1.hlsl
if errorlevel 1 exit /b 1
rem Match makeinc_hlsl.sh: static array, 12 bytes per line, no length symbol.
pwsh -NoProfile -NonInteractive -Command ^
    "$ErrorActionPreference = 'Stop'; $bytes = [IO.File]::ReadAllBytes('obj\%3.cso');" ^
    "$lines = for ($i = 0; $i -lt $bytes.Length; $i += 12) {" ^
    "    $end = [Math]::Min($i + 12, $bytes.Length);" ^
    "    $row = ($bytes[$i..($end-1)] | ForEach-Object { '0x{0:x2}' -f $_ }) -join ', ';" ^
    "    if ($end -lt $bytes.Length) { $row += ',' }; '  ' + $row" ^
    "}; $text = @('static unsigned char %3_cso[] = {') + $lines + @('};', '');" ^
    "[IO.File]::WriteAllText('obj\%3.inc', ($text -join [char]10), [Text.Encoding]::ASCII)"
exit /b %errorlevel%
