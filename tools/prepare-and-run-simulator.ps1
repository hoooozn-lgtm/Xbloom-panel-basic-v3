$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Deps = Join-Path $Root 'sim-deps'
$Build = Join-Path $Root 'sim-build'
New-Item -ItemType Directory -Force -Path $Deps | Out-Null

function Ensure-Repo($Name, $Url, $Tag) {
  $Path = Join-Path $Deps $Name
  if (-not (Test-Path $Path)) {
    git clone --depth 1 --branch $Tag $Url $Path
    if ($LASTEXITCODE -ne 0) { throw "Failed to download $Name" }
  }
  return $Path
}

foreach ($Tool in @('git','cmake','cmake.exe')) {
  if (-not (Get-Command $Tool -ErrorAction SilentlyContinue)) {
    if ($Tool -eq 'cmake.exe') { continue }
    throw "$Tool is required. Install Git for Windows and CMake, then reopen PowerShell."
  }
}

$Lvgl = Ensure-Repo 'lvgl' 'https://github.com/lvgl/lvgl.git' 'v9.1.0'
$Json = Ensure-Repo 'ArduinoJson' 'https://github.com/bblanchon/ArduinoJson.git' 'v7.4.2'
cmake -S (Join-Path $Root 'sim') -B $Build "-DLVGL_DIR=$Lvgl" "-DARDUINOJSON_DIR=$Json"
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed' }
cmake --build $Build --config Release
if ($LASTEXITCODE -ne 0) { throw 'Simulator compilation failed' }
ctest --test-dir $Build -C Release --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'Protocol regression tests failed' }
$Exe = Join-Path $Build 'sim.exe'
if (-not (Test-Path $Exe)) { $Exe = Join-Path (Join-Path $Build 'Release') 'sim.exe' }
if (-not (Test-Path $Exe)) { throw 'Could not find simulator executable' }
$Out = Join-Path $Root 'sim-output'
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Push-Location $Out
try {
  & $Exe
  if ($LASTEXITCODE -ne 0) { throw 'Main simulator run failed' }
  & $Exe detail
  if ($LASTEXITCODE -ne 0) { throw 'Recipe detail simulator run failed' }
  & $Exe settings
  if ($LASTEXITCODE -ne 0) { throw 'Settings simulator run failed' }
  Write-Host "Preview images created in: $Out" -ForegroundColor Green
  Write-Host 'Review 1_home.ppm, 2_recipes.ppm, d1_detail.ppm, st_settings.ppm and st_clock.ppm.'
} finally { Pop-Location }
