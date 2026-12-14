# build.ps1 - build RAF Framework dengan environment yang benar
#
# Kenapa file ini ada:
#   - Di mesin ini PATH memuat git dari scoop yang TIDAK punya perintah
#     `git submodule`. IDF memanggil `git submodule status` saat configure
#     (root dan sub-project bootloader), sehingga muncul error palsu:
#       git: 'submodule' is not a git command
#   - Script ini menaruh Git for Windows lengkap di depan PATH, sehingga
#     CMake memilih git yang benar untuk root maupun bootloader.
#
# Pakai:
#   .\build.ps1                       -> idf.py build
#   .\build.ps1 fullclean             -> idf.py fullclean
#   .\build.ps1 build                 -> idf.py build
#   .\build.ps1 -p COM5 flash monitor -> idf.py -p COM5 flash monitor
#
# Semua argumen diteruskan apa adanya ke idf.py.

$ErrorActionPreference = "Stop"

# 1. Prioritaskan Git for Windows lengkap bila ada.
$goodGit = "C:\Program Files\Git\cmd"
if (Test-Path (Join-Path $goodGit "git.exe")) {
    if ($env:PATH -notlike "*$goodGit*") {
        $env:PATH = "$goodGit;$env:PATH"
    }
}

# 2. Pastikan ESP-IDF sudah di-export.
if (-not $env:IDF_PATH) {
    $idfCandidates = @("C:\esp\v6.0\esp-idf", "C:\Espressif\frameworks\esp-idf-v5.5.5")
    $idfRoot = $idfCandidates | Where-Object { Test-Path (Join-Path $_ "export.ps1") } | Select-Object -First 1

    if (-not $idfRoot) {
        throw "IDF_PATH belum diset dan export.ps1 tidak ditemukan. Jalankan export.ps1 ESP-IDF dulu."
    }

    . (Join-Path $idfRoot "export.ps1") | Out-Null
}

# 3. Build dari root project, teruskan argumen.
Set-Location $PSScriptRoot
idf.py @args
exit $LASTEXITCODE
