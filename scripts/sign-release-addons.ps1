param(
    [Parameter(Mandatory)]
    [string]$ReleaseDirectory
)

$ErrorActionPreference = 'Stop'

if (-not $env:RENODX_SIGNING_PFX_BASE64 -or -not $env:RENODX_SIGNING_PFX_PASSWORD) {
    throw 'Set both RENODX_SIGNING_PFX_BASE64 and RENODX_SIGNING_PFX_PASSWORD in the renodx-signing environment.'
}

$addons = @(Get-ChildItem -LiteralPath $ReleaseDirectory -File | Where-Object {
    $_.Extension -in '.addon32', '.addon64'
})
if ($addons.Count -eq 0) {
    throw "No RenoDX addons found in $ReleaseDirectory."
}

$sdkBin = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin'
$signTool = Get-ChildItem -LiteralPath $sdkBin -Directory |
    Where-Object { $_.Name -as [version] } |
    Sort-Object { [version]$_.Name } -Descending |
    ForEach-Object { Join-Path $_.FullName 'x64\signtool.exe' } |
    Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } |
    Select-Object -First 1
if (-not $signTool) {
    throw 'Windows SDK SignTool was not found.'
}

$pfxPath = Join-Path $env:RUNNER_TEMP "$([guid]::NewGuid()).pfx"
$importedCertificates = @()
$trustedCertificate = $null
try {
    $password = ConvertTo-SecureString $env:RENODX_SIGNING_PFX_PASSWORD -AsPlainText -Force
    [IO.File]::WriteAllBytes($pfxPath, [Convert]::FromBase64String($env:RENODX_SIGNING_PFX_BASE64))
    $importedCertificates = @(Import-PfxCertificate -FilePath $pfxPath -Password $password -CertStoreLocation Cert:\CurrentUser\My)
    Remove-Item -LiteralPath $pfxPath

    $signers = @($importedCertificates | Where-Object { $_.HasPrivateKey })
    if ($signers.Count -ne 1 -or $signers[0].Subject -ne $signers[0].Issuer) {
        throw 'The signing PFX must contain one self-signed code-signing certificate with its private key.'
    }
    $signer = $signers[0]

    # Trust only the public certificate on this runner so SignTool can verify the embedded signatures.
    $rootStore = [Security.Cryptography.X509Certificates.X509Store]::new('Root', 'LocalMachine')
    $rootStore.Open('ReadWrite')
    $publicCertificate = [Security.Cryptography.X509Certificates.X509Certificate2]::new($signer.RawData)
    if (-not $rootStore.Certificates.Contains($publicCertificate)) {
        $rootStore.Add($publicCertificate)
        $trustedCertificate = $publicCertificate
    }

    foreach ($addon in $addons) {
        & $signTool sign /fd SHA256 /sha1 $signer.Thumbprint $addon.FullName
        if ($LASTEXITCODE -ne 0) {
            throw "SignTool could not sign $($addon.Name) (exit $LASTEXITCODE)."
        }
        & $signTool verify /pa $addon.FullName
        if ($LASTEXITCODE -ne 0) {
            throw "SignTool could not verify $($addon.Name) (exit $LASTEXITCODE)."
        }
    }
}
finally {
    Remove-Item -LiteralPath $pfxPath -ErrorAction SilentlyContinue
    if ($rootStore) {
        try {
            if ($trustedCertificate) {
                $rootStore.Remove($trustedCertificate)
            }
        }
        finally {
            $rootStore.Dispose()
        }
    }
    foreach ($certificate in $importedCertificates) {
        Remove-Item -LiteralPath "Cert:\CurrentUser\My\$($certificate.Thumbprint)" -DeleteKey
    }
}
