$ErrorActionPreference = "Stop"

$proxy = $env:PIGEON_PROXY
if ([string]::IsNullOrWhiteSpace($proxy)) {
    $proxy = "http://127.0.0.1:7897"
}

$env:PIGEON_PROXY = $proxy
$env:HTTP_PROXY = $proxy
$env:HTTPS_PROXY = $proxy
$env:ALL_PROXY = $proxy
$env:http_proxy = $proxy
$env:https_proxy = $proxy
$env:all_proxy = $proxy
$env:NO_PROXY = "localhost,127.0.0.1,::1"
$env:no_proxy = "localhost,127.0.0.1,::1"
$env:HF_HUB_DISABLE_SYMLINKS_WARNING = "1"
$env:TOKENIZERS_PARALLELISM = "false"

Remove-Item Env:PIP_NO_INDEX -ErrorAction SilentlyContinue

Write-Host "Pigeon Python environment is ready."
Write-Host "Proxy: $proxy"
Write-Host "PIP_NO_INDEX: cleared for this terminal session"
