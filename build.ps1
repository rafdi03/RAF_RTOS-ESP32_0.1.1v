# build.ps1 - build RAF Framework with the proper environment
#
# Why this file exists:
#   - On this machine PATH may include a scoop git install that LACKS the
#     `git submodule` command. IDF invokes `git submodule status` during
#     configure (for root and the bootloader sub-project), producing a spurious
#     error:
#       git: 'submodule' is not a git command
#   - This script prepends full Git for Windows to PATH so CMake selects the
#     working git binary for both root and bootloader.
#
# Usage:
#   .\build.ps1                       -> idf.py build
#   .\build.ps1 fullclean             -> idf.py fullclean
#   .\build.ps1 build                 -> idf.py build
#   .\build.ps1 -p COM5 flash monitor -> idf.py -p COM5 flash monitor
#
# All arguments are forwarded verbatim to idf.py.

$ErrorActionPreference = "Stop"

# 1. Prioritize full Git for Windows if present.
$goodGit = "C:\Program Files\Git\cmd"
if (Test-Path (Join-Path $goodGit "git.exe")) {
    if ($env:PATH -notlike "*$goodGit*") {
        $env:PATH = "$goodGit;$env:PATH"
    }
}

# 2. Ensure ESP-IDF has been exported.
if (-not $env:IDF_PATH) {
    $idfCandidates = @("C:\esp\v6.0\esp-idf", "C:\Espressif\frameworks\esp-idf-v5.5.5")
    $idfRoot = $idfCandidates | Where-Object { Test-Path (Join-Path $_ "export.ps1") } | Select-Object -First 1

    if (-not $idfRoot) {
        throw "IDF_PATH is not set and export.ps1 was not found. Run ESP-IDF export.ps1 first."
    }

    . (Join-Path $idfRoot "export.ps1") | Out-Null
}

# 3. Build from project root and forward arguments.
Set-Location $PSScriptRoot
idf.py @args
exit $LASTEXITCODE