#Requires -Version 5.1
<#
.SYNOPSIS
    Firma Authenticode los binarios e instalador de Dvarc Launcher.

.DESCRIPTION
    Windows SmartScreen y algunos antivirus muestran advertencias para
    ejecutables sin firma digital. Este script firma los ejecutables con
    signtool.exe usando un certificado de firma de código.

    El certificado puede ser:
      * Un archivo .pfx (parametros -PfxPath y -PfxPassword).
      * Un certificado instalado en el almacen de Windows, por ejemplo en un
        token USB de una CA (parametro -Thumbprint).

    Por defecto firma:
      * build-msvc\Release\*.exe
      * dist\windows-*\*.exe
      * dist\*-Setup.exe

    IMPORTANTE: el ZIP de Windows debe generarse despues de firmar, porque
    contiene los .exe. Si ya existe, volve a crearlo.

.EXAMPLE
    .\tools\sign-windows.ps1 -PfxPath .\dvarc-codesign.pfx -PfxPassword 'secreto'

.EXAMPLE
    .\tools\sign-windows.ps1 -Thumbprint 0123456789ABCDEF0123456789ABCDEF01234567
#>
[CmdletBinding(DefaultParameterSetName = 'Pfx')]
param(
    [Parameter(Mandatory, ParameterSetName = 'Pfx')]
    [string]$PfxPath,

    [Parameter(Mandatory, ParameterSetName = 'Pfx')]
    [string]$PfxPassword,

    [Parameter(Mandatory, ParameterSetName = 'Store')]
    [string]$Thumbprint,

    [string]$TimestampUrl = 'http://timestamp.digicert.com',

    [string[]]$Paths
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repoRoot = Split-Path -Parent $PSScriptRoot

function Find-SignTool {
    $command = Get-Command signtool.exe -ErrorAction SilentlyContinue
    if ($command) {
        return $command.Source
    }

    $roots = @(
        "${env:ProgramFiles(x86)}\Windows Kits\10\bin",
        "$env:ProgramFiles\Windows Kits\10\bin"
    ) | Where-Object { $_ -and (Test-Path $_) }

    foreach ($root in $roots) {
        $candidate = Get-ChildItem $root -Recurse -Filter signtool.exe -ErrorAction SilentlyContinue |
            Where-Object { $_.FullName -match '\\x64\\signtool\.exe$' } |
            Sort-Object FullName -Descending |
            Select-Object -First 1
        if ($candidate) {
            return $candidate.FullName
        }
    }

    throw 'No se encontro signtool.exe. Instala el Windows SDK.'
}

function Resolve-Targets {
    if ($Paths) {
        return $Paths | ForEach-Object {
            if (-not (Test-Path $_)) {
                throw "No existe el archivo: $_"
            }
            (Resolve-Path $_).Path
        }
    }

    $targets = @()
    $targets += Get-ChildItem (Join-Path $repoRoot 'build-msvc\Release') -Filter '*.exe' -ErrorAction SilentlyContinue
    $targets += Get-ChildItem (Join-Path $repoRoot 'dist') -Directory -Filter 'windows-*' -ErrorAction SilentlyContinue |
        ForEach-Object { Get-ChildItem $_.FullName -Filter '*.exe' -Recurse -ErrorAction SilentlyContinue }
    $targets += Get-ChildItem (Join-Path $repoRoot 'dist') -Filter '*-Setup.exe' -ErrorAction SilentlyContinue

    $targets |
        Where-Object { $_ -and $_.FullName -notmatch '\\dist\\AppDir\\' } |
        Select-Object -ExpandProperty FullName -Unique
}

$signTool = Find-SignTool
$targets = @(Resolve-Targets)

if ($targets.Count -eq 0) {
    throw 'No se encontraron ejecutables para firmar.'
}

Write-Host "signtool: $signTool"
Write-Host "Firmando $($targets.Count) archivo(s)..."

foreach ($file in $targets) {
    Write-Host "  -> $file"
    $arguments = @('sign', '/fd', 'SHA256', '/tr', $TimestampUrl, '/td', 'SHA256')

    if ($PSCmdlet.ParameterSetName -eq 'Pfx') {
        $arguments += @('/f', (Resolve-Path $PfxPath).Path, '/p', $PfxPassword)
    } else {
        $arguments += @('/sha1', $Thumbprint)
    }

    $arguments += $file

    & $signTool @arguments
    if ($LASTEXITCODE -ne 0) {
        throw "signtool fallo al firmar $file (codigo $LASTEXITCODE)."
    }
}

Write-Host 'Verificando firmas...'
foreach ($file in $targets) {
    & $signTool verify /pa /q $file
    if ($LASTEXITCODE -ne 0) {
        throw "La firma de $file no es valida."
    }
}

Write-Host "Listo: $($targets.Count) archivo(s) firmados y verificados."
Write-Host 'Recorda regenerar el ZIP de Windows para incluir los .exe firmados.'
