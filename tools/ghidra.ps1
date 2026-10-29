<#
.SYNOPSIS
  Headless Ghidra workflow for Rascal (SLUS-00542). See ghidra/instructions.txt.

.EXAMPLE
  tools/ghidra.ps1 import
  tools/ghidra.ps1 functions 0x8008ED00 0x8008EF30
  tools/ghidra.ps1 refs 0x8008EF60

  import     Strip the PS-EXE header and (re)create ghidra/projects/Rascal,
             running RascalImportSetup.java before auto-analysis.
  functions  Decompile the functions containing each address, with callers
             and callees, into ghidra/reports/functions.txt.
  refs       List references to each address into ghidra/reports/refs.txt.
#>
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [ValidateSet('import', 'functions', 'refs')]
    [string]$Command,
    [Parameter(Position = 1, ValueFromRemainingArguments = $true)]
    [string[]]$Addresses = @(),
    [string]$GhidraHome = $(if ($env:GHIDRA_HOME) { $env:GHIDRA_HOME } else { 'C:\tools\ghidra_12.1.4_PUBLIC' })
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$ghidraDir = Join-Path $root 'ghidra'
$scripts = Join-Path $ghidraDir 'scripts'
$projects = Join-Path $ghidraDir 'projects'
$reports = Join-Path $ghidraDir 'reports'
$exe = Join-Path $root 'disc\SLUS_005.42'
$headerless = Join-Path $ghidraDir 'SLUS_005.42_no_header.bin'
$program = 'SLUS_005.42_no_header.bin'
$headless = Join-Path $GhidraHome 'support\analyzeHeadless.bat'

if (-not (Test-Path $headless)) {
    throw "analyzeHeadless not found at $headless (set -GhidraHome or GHIDRA_HOME)"
}

# Java writes warnings to stderr, which Windows PowerShell turns into
# terminating errors under 'Stop'. analyzeHeadless failures are caught by the
# exit-code check at the end instead.
function Invoke-Headless {
    $ErrorActionPreference = 'Continue'
    & $headless @args 2>&1 | ForEach-Object { "$_" }
}

switch ($Command) {
    'import' {
        if (-not (Test-Path $exe)) {
            throw "Boot EXE not found at $exe; prepare the disc first"
        }
        $bytes = [IO.File]::ReadAllBytes($exe)
        [IO.File]::WriteAllBytes($headerless, $bytes[2048..($bytes.Length - 1)])
        New-Item -ItemType Directory -Force $projects | Out-Null

        Invoke-Headless $projects Rascal -import $headerless -overwrite `
            -processor 'MIPS:LE:32:default' -cspec default `
            -loader BinaryLoader -loader-baseAddr 0x80010000 `
            -scriptPath $scripts `
            -preScript RascalImportSetup.java (Join-Path $root 'seeds\ghidra_funcs.txt')
    }
    default {
        if ($Addresses.Count -eq 0) {
            throw "$Command needs at least one address"
        }
        $script = if ($Command -eq 'functions') { 'RascalFunctionReport.java' } else { 'RascalReferenceReport.java' }
        New-Item -ItemType Directory -Force $reports | Out-Null
        $out = Join-Path $reports "$Command.txt"

        Invoke-Headless $projects Rascal -process $program -noanalysis -readOnly `
            -scriptPath $scripts -postScript $script $out @Addresses
        Write-Host "Report: $out"
    }
}
if ($LASTEXITCODE -ne 0) {
    throw "analyzeHeadless exited with $LASTEXITCODE"
}
