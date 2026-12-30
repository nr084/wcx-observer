# Shared CI/local toolchain bootstrap. The returned path is the LLVM-MinGW bin directory.
[CmdletBinding()]
param()

function Invoke-ToolchainCommand([string]$Program,[string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE) { throw "$Program failed ($LASTEXITCODE)" }
}

function Get-LlvmMingwToolchain {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$ToolchainsRoot)

    $llvmHomePath=Join-Path $ToolchainsRoot 'llvm-mingw'
    $legacyHome=Join-Path (Split-Path -Parent $ToolchainsRoot) 'cache\llvm-mingw'
    if (!(Test-Path -LiteralPath $llvmHomePath) -and (Test-Path -LiteralPath $legacyHome)) {
        New-Item -ItemType Directory -Path $ToolchainsRoot -Force | Out-Null
        Move-Item -LiteralPath $legacyHome -Destination $llvmHomePath
        Write-Verbose 'Migrated the persistent LLVM-MinGW cache to .tools/toolchains'
    }
    $llvmHome=New-Item -ItemType Directory -Path $llvmHomePath -Force
    $llvmManifest=Join-Path $llvmHome.FullName 'latest.json'
    $asset=$null
    try {
        $latestAssets=@((Invoke-RestMethod https://api.github.com/repos/mstorsjo/llvm-mingw/releases/latest).assets |
            Where-Object name -like '*ucrt-x86_64.zip')
        if ($latestAssets.Count -eq 1 -and $latestAssets[0].digest) {
            $asset=$latestAssets[0]
            [pscustomobject]@{
                name=$asset.name
                digest=$asset.digest
                browser_download_url=$asset.browser_download_url
            } | ConvertTo-Json | Set-Content -LiteralPath $llvmManifest -Encoding utf8
        }
    } catch {
        $latestError=$_.Exception.Message
    }
    if (!$asset -and (Test-Path -LiteralPath $llvmManifest -PathType Leaf)) {
        $asset=Get-Content -LiteralPath $llvmManifest -Raw | ConvertFrom-Json
        Write-Verbose 'GitHub is unavailable, using cached LLVM-MinGW metadata'
    }
    if (!$asset -or !$asset.digest -or !$asset.name -or !$asset.browser_download_url) {
        throw 'Missing LLVM-MinGW asset or checksum'
    }

    $llvmArchive=Join-Path $llvmHome.FullName $asset.name
    $llvmRoot=Join-Path $llvmHome.FullName ([IO.Path]::GetFileNameWithoutExtension($asset.name))
    $llvmBin=Get-Item (Join-Path $llvmRoot 'bin\clang.exe') -ErrorAction SilentlyContinue
    $llvmArchiveReady=Test-Path -LiteralPath $llvmArchive -PathType Leaf
    if ($llvmArchiveReady) {
        $llvmArchiveReady=("sha256:$((Get-FileHash -LiteralPath $llvmArchive).Hash)" -ieq $asset.digest)
    }
    if ((Test-Path -LiteralPath $llvmArchive -PathType Leaf) -and !$llvmArchiveReady) {
        $llvmBin=$null
        if (Test-Path -LiteralPath $llvmRoot) {
            Remove-Item -LiteralPath $llvmRoot -Recurse -Force
        }
    }
    if (!$llvmArchiveReady -and !$llvmBin) {
        Invoke-ToolchainCommand curl.exe @('-fsSL','--retry','3',$asset.browser_download_url,'-o',"$llvmArchive")
        if ("sha256:$((Get-FileHash -LiteralPath $llvmArchive).Hash)" -ine $asset.digest) {
            throw 'Bad LLVM-MinGW checksum'
        }
    } elseif ($llvmBin) {
        if ($llvmArchiveReady) {
            Write-Verbose "Reusing cached LLVM-MinGW $($asset.name)"
        } else {
            Write-Verbose "Reusing cached extracted LLVM-MinGW $($asset.name)"
        }
    }
    if (!$llvmBin) {
        if (Test-Path -LiteralPath $llvmRoot) {
            Remove-Item -LiteralPath $llvmRoot -Recurse -Force
        }
        Invoke-ToolchainCommand tar.exe @('-xf',$llvmArchive,'-C',$llvmHome.FullName)
        $llvmBin=Get-Item (Join-Path $llvmRoot 'bin\clang.exe') -ErrorAction Stop
    }
    return $llvmBin.DirectoryName
}
