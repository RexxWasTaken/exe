param(
    [Parameter(Mandatory = $true)]
    [string]$Path,
    [string]$ExpectedMachine
)
if (-not (Test-Path -LiteralPath $Path)) {
    Write-Output "MISSING"
    exit 2
}
try {
    $fs = [System.IO.File]::OpenRead($Path)
    $br = New-Object System.IO.BinaryReader($fs)
    $dos = $br.ReadUInt16()
    if ($dos -ne 0x5A4D) { Write-Output "NOT_PE"; $fs.Close(); exit 3 }
    $fs.Position = 0x3C
    $peOff = $br.ReadInt32()
    $fs.Position = $peOff
    $peSig = $br.ReadUInt32()
    if ($peSig -ne 0x00004550) { Write-Output "NOT_PE"; $fs.Close(); exit 3 }
    $mach = $br.ReadUInt16()
    $fs.Close()
    $actualMachine = "0x{0:X4}" -f $mach
    if ($ExpectedMachine -and $actualMachine -ne $ExpectedMachine.ToUpperInvariant()) {
        Write-Output "ARCH_MISMATCH expected $ExpectedMachine, got $actualMachine"
        exit 4
    }
    switch ($mach) {
        0x8664 { Write-Output "x64 (AMD64 / 0x8664)" }
        0xAA64 { Write-Output "ARM64 (0xAA64)" }
        0xA641 { Write-Output "ARM64EC (0xA641)" }
        0x014c { Write-Output "x86 (0x014c)" }
        default {
            Write-Output ("UNKNOWN (0x{0:X4})" -f $mach)
            if ($ExpectedMachine) { exit 4 }
        }
    }
} catch {
    Write-Output "ERROR: $($_.Exception.Message)"
    exit 1
}
