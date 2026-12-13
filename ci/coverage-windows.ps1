# SPDX-License-Identifier: GPL-3.0-or-later
# Установка производится только во временном каталоге одноразового раннера.
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$work = Join-Path $env:RUNNER_TEMP ([guid]::NewGuid().ToString())
New-Item -ItemType Directory -Path $work | Out-Null
$installer = Join-Path $work 'setup.exe'
$url = 'https://github.com/OpenCppCoverage/OpenCppCoverage/releases/download/release-0.9.9.0/OpenCppCoverageSetup-x64-0.9.9.0.exe'
Invoke-WebRequest -Uri $url -OutFile $installer
python -I ci/gates.py digest $installer 2295a733da39412c61e4f478677519dd0bb1893d88313ce56b468c9e50517888
$tool = Join-Path $work 'coverage'
$process = Start-Process -FilePath $installer -ArgumentList '/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART',"/DIR=`"$tool`"" -PassThru -Wait
if ($process.ExitCode -ne 0) { throw "OpenCppCoverage setup: $($process.ExitCode)" }
cmake --preset windows-msvc "-DCMAKE_PREFIX_PATH=$env:QT_ROOT_DIR" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON `
    '-DCMAKE_CXX_FLAGS_RELEASE=/Od /Ob0 /Zi /DNDEBUG' '-DCMAKE_EXE_LINKER_FLAGS_RELEASE=/DEBUG:FULL /INCREMENTAL:NO'
cmake --build --preset windows-msvc --parallel
New-Item -ItemType Directory -Path reports | Out-Null
$report = Join-Path $PWD 'reports\coverage.xml'
& "$tool\OpenCppCoverage.exe" --cover_children --sources "$PWD\src\*" --export_type "cobertura:$report" -- `
    (Get-Command ctest.exe).Source --preset windows-msvc --no-tests=error --timeout 180
python -I ci/gates.py coverage $report build/windows-msvc/compile_commands.json
