# Crusader -- genera el instalador para Windows x64.
#
# Uso: .\package.ps1 <carpeta de build> <carpeta de salida>
#
# Requiere windeployqt en el PATH, Inno Setup 6, Visual Studio 2022 y haber
# configurado CMake con el toolchain de vcpkg.
param([Parameter(Mandatory)][string]$Build, [Parameter(Mandatory)][string]$Out)
$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true

$Build = (Resolve-Path $Build).Path
$Out = (New-Item -ItemType Directory -Force $Out).FullName
$cache = @{}
foreach ($line in Get-Content "$Build\CMakeCache.txt") {
  if ($line -match '^([^:#/]+):[^=]*=(.*)$') { $cache[$Matches[1]] = $Matches[2] }
}

$dist = "$Build\dist"
if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
New-Item -ItemType Directory $dist | Out-Null
Copy-Item "$Build\app\Release\crusader_app.exe" "$dist\Crusader.exe"
windeployqt --release --no-translations --no-compiler-runtime --no-system-d3d-compiler `
  --force-openssl `
  --qmldir "$PSScriptRoot\..\qml" "$dist\Crusader.exe"

# --force-openssl copia solo el plugin de Qt: las bibliotecas de OpenSSL las
# carga en tiempo de ejecucion y hay que ponerlas aparte.
$bin = "$($cache['VCPKG_INSTALLED_DIR'])\$($cache['VCPKG_TARGET_TRIPLET'])\bin"
foreach ($dll in "libsodium.dll", "libssl-3-x64.dll", "libcrypto-3-x64.dll") {
  Copy-Item "$bin\$dll" $dist
}

# El runtime de C++ va al lado del .exe: su instalador pide ser administrador.
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
$crt = Get-ChildItem "$vs\VC\Redist\MSVC\14*\x64\Microsoft.VC143.CRT" | Sort-Object FullName | Select-Object -Last 1
Copy-Item "$crt\*.dll" $dist

& "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe" /Qp "/DVersion=$($cache['CMAKE_PROJECT_VERSION'])" `
  "/DSource=$dist" "/O$Out" "$PSScriptRoot\crusader.iss"
