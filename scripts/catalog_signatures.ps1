# SPDX-License-Identifier: GPL-2.0-or-later
param([Parameter(Mandatory = $true)][string]$Catalog, [string]$Certificate)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Security

function Read-Sha1Signer([byte[]]$Encoded, [string]$Content, [int]$Depth) {
    if ($Depth -gt 8) { throw 'Nested signature depth exceeded' }
    $cms = New-Object System.Security.Cryptography.Pkcs.SignedCms
    $cms.Decode($Encoded)
    $embedded = [Convert]::ToBase64String($cms.ContentInfo.Content)
    if ($Content -and $Content -ne $embedded) { return }
    $sha256 = [Security.Cryptography.SHA256]::Create()
    try {
        $id = [BitConverter]::ToString($sha256.ComputeHash($Encoded)).Replace('-', '').ToLowerInvariant()
    } finally {
        $sha256.Dispose()
    }
    for ($index = 0; $index -lt $cms.SignerInfos.Count; $index++) {
        $signer = $cms.SignerInfos[$index]
        if ($signer.DigestAlgorithm.Value -eq '1.3.14.3.2.26') {
            try {
                $signer.CheckSignature($true)
                "$id/$index"
            } catch [System.Security.Cryptography.CryptographicException] {
                # An invalid signature supplies no evidence.
            }
        }
        foreach ($attribute in $signer.UnsignedAttributes) {
            if ($attribute.Oid.Value -eq '1.3.6.1.4.1.311.2.4.1') {
                foreach ($value in $attribute.Values) {
                    Read-Sha1Signer $value.RawData $embedded ($Depth + 1)
                }
            }
        }
    }
}

if ($Certificate) {
    # Is one of the catalog's own signatures good and made with this certificate?
    $wanted = [Convert]::ToBase64String([IO.File]::ReadAllBytes($Certificate))
    $cms = New-Object System.Security.Cryptography.Pkcs.SignedCms
    $cms.Decode([IO.File]::ReadAllBytes($Catalog))
    foreach ($signer in $cms.SignerInfos) {
        if ($signer.Certificate -and [Convert]::ToBase64String($signer.Certificate.RawData) -ceq $wanted) {
            $signer.CheckSignature($true)
            'signed'
        }
    }
} else {
    Read-Sha1Signer ([IO.File]::ReadAllBytes($Catalog)) '' 0
}
