#Requires -Version 5.1
<#
.SYNOPSIS
    Compila y empaqueta ProtoboardAnalyzer.exe como aplicación nativa portable de Windows (64 bits)
    sin depender de Docker ni servidores X11.
#>

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $PSScriptRoot
Set-Location $ProjectRoot

Write-Host "=== [1/5] Localizando Visual Studio (MSVC), Qt 6 y CMake ===" -ForegroundColor Cyan

$VsWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $VsWhere)) {
    throw "No se encontró Visual Studio Installer (vswhere.exe). Instala Visual Studio 2022 con Desarrollo para el escritorio con C++."
}
$VsPath = & $VsWhere -latest -property installationPath
$VcVars = Join-Path $VsPath "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path $VcVars)) {
    throw "No se encontró vcvars64.bat en $VsPath"
}

$QtCandidates = Get-ChildItem "C:\Qt" -Directory -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -match '^\d+\.\d+' } |
    Sort-Object Name -Descending
$QtMsvcDir = $null
foreach ($cand in $QtCandidates) {
    $msvcSub = Get-ChildItem $cand.FullName -Directory -Filter "msvc*_64" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($msvcSub) {
        $QtMsvcDir = $msvcSub.FullName
        break
    }
}
if (-not $QtMsvcDir) {
    throw "No se encontró un kit Qt 6 MSVC de 64 bits en C:\Qt (ej. C:\Qt\6.11.2\msvc2022_64)."
}

$NinjaExe = if (Test-Path "C:\Qt\Tools\Ninja\ninja.exe") { "C:\Qt\Tools\Ninja\ninja.exe" } else { "ninja" }
$CMakeExe = if (Test-Path "C:\Qt\Tools\CMake_64\bin\cmake.exe") { "C:\Qt\Tools\CMake_64\bin\cmake.exe" } else { "cmake" }
$WinDeployQt = Join-Path $QtMsvcDir "bin\windeployqt.exe"

Write-Host "  Visual Studio : $VsPath"
Write-Host "  Qt 6 MSVC     : $QtMsvcDir"

Write-Host "`n=== [2/5] Verificando SDK OpenCV 4.10.0 para Windows ===" -ForegroundColor Cyan
$OpenCvDll = Join-Path $ProjectRoot "build\deps\opencv\build\x64\vc16\bin\opencv_world4100.dll"
if (-not (Test-Path $OpenCvDll)) {
    New-Item -ItemType Directory -Force -Path "build\deps" | Out-Null
    $InstallerPath = Join-Path $ProjectRoot "build\deps\opencv-4.10.0-windows.exe"
    Write-Host "  Descargando OpenCV 4.10.0 oficial..."
    curl.exe -L --fail -o $InstallerPath "https://github.com/opencv/opencv/releases/download/4.10.0/opencv-4.10.0-windows.exe"
    Write-Host "  Extrayendo OpenCV..."
    Start-Process -FilePath $InstallerPath -ArgumentList '-o"build\deps" -y' -Wait -NoNewWindow
}
$OpenCvDir = Join-Path $ProjectRoot "build\deps\opencv\build"

Write-Host "`n=== [3/5] Compilando ProtoboardAnalyzer.exe (Release x64) ===" -ForegroundColor Cyan
$BuildDir = Join-Path $ProjectRoot "build\win_release"
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

$BuildCmd = @"
call "$VcVars" >nul
"$CMakeExe" -S "$ProjectRoot" -B "$BuildDir" -G "Ninja" -DCMAKE_MAKE_PROGRAM="$NinjaExe" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QtMsvcDir" -DOpenCV_DIR="$OpenCvDir"
if errorlevel 1 exit /b 1
"$CMakeExe" --build "$BuildDir" --config Release -j 6
"@

$TempBat = Join-Path $BuildDir "run_msvc_build.bat"
Set-Content -Path $TempBat -Value $BuildCmd -Encoding ASCII
& cmd.exe /c $TempBat
if ($LASTEXITCODE -ne 0) {
    throw "Falló la compilación CMake/MSVC en Windows."
}

Write-Host "`n=== [4/5] Ejecutando pruebas automatizadas nativas en Windows ===" -ForegroundColor Cyan
$env:PATH = "$(Join-Path $QtMsvcDir 'bin');$(Split-Path $OpenCvDll);$env:PATH"
& (Join-Path $BuildDir "ProtoboardTests.exe")
if ($LASTEXITCODE -ne 0) {
    throw "Fallaron las pruebas nativas ProtoboardTests.exe en Windows."
}

Write-Host "`n=== [5/5] Empaquetando aplicación portable en dist\ProtoboardAnalyzer_Windows ===" -ForegroundColor Cyan
$DistDir = Join-Path $ProjectRoot "dist\ProtoboardAnalyzer_Windows"
if (Test-Path $DistDir) {
    Remove-Item -Recurse -Force $DistDir
}
New-Item -ItemType Directory -Force -Path $DistDir | Out-Null

Copy-Item (Join-Path $BuildDir "ProtoboardAnalyzer.exe") -Destination $DistDir
Copy-Item $OpenCvDll -Destination $DistDir

& $WinDeployQt --release --no-translations --no-system-d3d-compiler --no-opengl-sw --compiler-runtime (Join-Path $DistDir "ProtoboardAnalyzer.exe")
if ($LASTEXITCODE -ne 0) {
    throw "Falló windeployqt.exe al empaquetar dependencias de Qt."
}

$VcRedist = Get-ChildItem (Join-Path $VsPath "VC\Redist\MSVC\*\x64\Microsoft.VC14*.CRT\*.dll") -ErrorAction SilentlyContinue
if ($VcRedist) {
    Copy-Item $VcRedist.FullName -Destination $DistDir -Force
}

# Incluir modelo entrenado best.onnx (raíz y carpeta dataset), configuración data.yaml y circuitos de validación
$DistDataset = Join-Path $DistDir "dataset\roboflow_breadboard"
New-Item -ItemType Directory -Force -Path $DistDataset | Out-Null
$BestOnnxSrc = if (Test-Path "best.onnx") { "best.onnx" } else { "dataset\roboflow_breadboard\best.onnx" }
Copy-Item $BestOnnxSrc -Destination (Join-Path $DistDir "best.onnx") -Force
Copy-Item $BestOnnxSrc -Destination (Join-Path $DistDataset "best.onnx") -Force
Copy-Item "dataset\roboflow_breadboard\data.yaml" -Destination $DistDataset -Force
Copy-Item "dataset\roboflow_breadboard\README.dataset.txt" -Destination $DistDataset -Force
Copy-Item -Recurse "dataset\roboflow_breadboard\valid" -Destination (Join-Path $DistDataset "valid") -Force

New-Item -ItemType Directory -Force -Path (Join-Path $DistDir "Resultados") | Out-Null
if (Test-Path "MANUAL_USUARIO.md") {
    Copy-Item "MANUAL_USUARIO.md" -Destination $DistDir
}

$ZipPath = Join-Path $ProjectRoot "dist\ProtoboardAnalyzer_Windows_Portable.zip"
if (Test-Path $ZipPath) {
    Remove-Item -Force $ZipPath
}
Compress-Archive -Path "$DistDir\*" -DestinationPath $ZipPath -CompressionLevel Optimal

Write-Host "`n============================================================" -ForegroundColor Green
Write-Host " EJECUTABLE PORTABLE DE WINDOWS GENERADO CON ÉXITO" -ForegroundColor Green
Write-Host " Ejecutable directo : $DistDir\ProtoboardAnalyzer.exe" -ForegroundColor Green
Write-Host " Paquete ZIP        : $ZipPath" -ForegroundColor Green
Write-Host "============================================================" -ForegroundColor Green
