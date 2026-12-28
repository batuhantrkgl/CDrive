$ErrorActionPreference = "Stop"

$Repo = "batuhantrkgl/CDrive"
$Version = if ($env:CDRIVE_VERSION) { $env:CDRIVE_VERSION } else { "latest" }
$InstallDir = if ($env:CDRIVE_INSTALL_DIR) { $env:CDRIVE_INSTALL_DIR } else { Join-Path $env:LOCALAPPDATA "Programs\CDrive" }

$Arch = if ([Environment]::Is64BitOperatingSystem) { "x86_64" } else { "i386" }
$Asset = "cdrive-windows-$Arch.exe"

if ($Version -eq "latest") {
    $BaseUrl = "https://github.com/$Repo/releases/latest/download"
} else {
    $BaseUrl = "https://github.com/$Repo/releases/download/$Version"
}

$TmpDir = Join-Path ([System.IO.Path]::GetTempPath()) ("cdrive-install-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $TmpDir | Out-Null

try {
    $BinPath = Join-Path $TmpDir $Asset
    $ChecksumPath = Join-Path $TmpDir "checksums.txt"

    Write-Host "Downloading $Asset..."
    Invoke-WebRequest -Uri "$BaseUrl/$Asset" -OutFile $BinPath
    Invoke-WebRequest -Uri "$BaseUrl/checksums.txt" -OutFile $ChecksumPath

    $Expected = (Get-Content $ChecksumPath | Where-Object { $_ -match "\s\*?$([regex]::Escape($Asset))$" } | Select-Object -First 1)
    if (-not $Expected) {
        throw "Checksum entry not found for $Asset"
    }
    $ExpectedHash = ($Expected -split "\s+")[0].ToLower()
    $ActualHash = (Get-FileHash -Path $BinPath -Algorithm SHA256).Hash.ToLower()

    if ($ExpectedHash -ne $ActualHash) {
        throw "SHA-256 checksum mismatch! Expected $ExpectedHash, got $ActualHash"
    }
    Write-Host "SHA-256 verified."

    New-Item -ItemType Directory -Path $InstallDir -Force | Out-Null
    $Dest = Join-Path $InstallDir "cdrive.exe"
    Move-Item -Path $BinPath -Destination $Dest -Force

    $UserPath = [Environment]::GetEnvironmentVariable("Path", "User")
    if ($UserPath -notlike "*$InstallDir*") {
        [Environment]::SetEnvironmentVariable("Path", "$UserPath;$InstallDir", "User")
        Write-Host "Added $InstallDir to User PATH (restart your terminal to use 'cdrive')."
    }

    Write-Host "Installed cdrive to $Dest"
} finally {
    Remove-Item -Path $TmpDir -Recurse -Force -ErrorAction SilentlyContinue
}
