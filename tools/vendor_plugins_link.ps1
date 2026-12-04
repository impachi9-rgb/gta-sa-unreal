# Links a build slot or worktree to the main checkout's local vendor plugins, or removes the link.
#
#   tools\vendor_plugins_link.ps1 -Link <checkout> -From <main checkout>
#   tools\vendor_plugins_link.ps1 -Unlink <checkout>
#
# Plugins/Vendor (DLSS, Streamline: their licences keep them out of Git, docs/notes/upscalers.ru.md)
# exists only in the main checkout. A slot of tools\build_branch.ps1 without it builds an exe whose
# packaged content expects the plugins, and the run stops at start. A junction costs no disk (the
# plugins are about 3.3 GB). -Unlink must run before a slot is deleted: a recursive delete follows a
# junction and would empty the main checkout's plugins. Nothing happens when the main checkout has
# no vendor plugins or the checkout already has a real Plugins/Vendor folder.
param([string]$Link = '', [string]$From = '', [string]$Unlink = '')
$ErrorActionPreference = 'Stop'

function VendorOf([string]$checkout) { Join-Path (Join-Path $checkout 'Plugins') 'Vendor' }
function IsJunction([string]$path) {
    (Test-Path -LiteralPath $path) -and ((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)
}

if ($Unlink) {
    $vendor = VendorOf $Unlink
    if (IsJunction $vendor) {
        (Get-Item -LiteralPath $vendor -Force).Delete()   # removes the link, not the target
        Write-Output "vendor plugins: unlinked $vendor"
    }
    exit 0
}
if ($Link) {
    $source = VendorOf $From
    $vendor = VendorOf $Link
    if (-not (Test-Path -LiteralPath $source)) { exit 0 }
    if (Test-Path -LiteralPath $vendor) { exit 0 }    # a junction already, or the checkout's own folder
    New-Item -ItemType Directory -Force (Split-Path -Parent $vendor) | Out-Null
    New-Item -ItemType Junction -Path $vendor -Target $source | Out-Null
    Write-Output "vendor plugins: linked $vendor -> $source (local only, do not publish a package built with them)"
    exit 0
}
Write-Output 'usage: vendor_plugins_link.ps1 -Link <checkout> -From <main checkout> | -Unlink <checkout>'
exit 2
