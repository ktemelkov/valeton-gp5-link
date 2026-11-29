param(
    [string]$ReferenceHeader = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$env:GP5_SOURCE = Join-Path $root 'src\preset.c'
$env:GP5_BUTTON_SOURCE = Join-Path $root 'src\button.c'
$env:GP5_SCAN_SOURCE = Join-Path $root 'src\scan_match.c'
$env:GP5_TEST = Join-Path ([System.IO.Path]::GetTempPath()) ([System.IO.Path]::GetRandomFileName())
$env:WSLENV = 'GP5_SOURCE/p:GP5_BUTTON_SOURCE/p:GP5_SCAN_SOURCE/p:GP5_TEST/p'
if ($ReferenceHeader) {
    $env:GP5_ORIGINAL = (Resolve-Path -LiteralPath $ReferenceHeader).Path
    $env:WSLENV += ':GP5_ORIGINAL/p'
}
$testFile = [System.IO.File]::Open($env:GP5_TEST, [System.IO.FileMode]::CreateNew)
$testFile.Close()

try {
    wsl.exe --cd $PSScriptRoot sh -c 'gcc -std=c11 -Wall -Wextra -Werror preset_tests.c "$GP5_SOURCE" -o "$GP5_TEST" && "$GP5_TEST" && gcc -std=c11 -Wall -Wextra -Werror button_tests.c "$GP5_BUTTON_SOURCE" -o "$GP5_TEST" && "$GP5_TEST" && gcc -std=c11 -Wall -Wextra -Werror scan_match_tests.c "$GP5_SCAN_SOURCE" -o "$GP5_TEST" && "$GP5_TEST"'
    if ($LASTEXITCODE -ne 0) {
        throw "Host tests failed with exit code $LASTEXITCODE."
    }
    if ($ReferenceHeader) {
        wsl.exe --cd $PSScriptRoot sh -c 'gcc -std=c11 -Wall -Wextra -Werror -Wno-unused-variable -include "$GP5_ORIGINAL" packet_parity_tests.c "$GP5_SOURCE" -o "$GP5_TEST" && "$GP5_TEST"'
        if ($LASTEXITCODE -ne 0) {
            throw "Reference packet comparison failed with exit code $LASTEXITCODE."
        }
    }
}
finally {
    if (Test-Path -LiteralPath $env:GP5_TEST) {
        Remove-Item -LiteralPath $env:GP5_TEST
    }
}
