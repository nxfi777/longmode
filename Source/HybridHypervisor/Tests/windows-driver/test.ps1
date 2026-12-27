# Signs the test driver with a certificate made here, loads it, asks it three times and removes it again.
# Run it as an administrator, with the files in C:\lm. Windows has to be in test mode (bcdedit /set testsigning on), as it is in Longmode.
# It makes Windows trust the new certificate. Do that in a Windows you can throw away.
$ErrorActionPreference = 'Stop'
$d = 'C:\lm'
$name = 'CN=Longmode test driver'
$cert = Get-ChildItem Cert:\LocalMachine\My | Where-Object Subject -eq $name | Select-Object -First 1
if (!$cert) { $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $name -CertStoreLocation Cert:\LocalMachine\My -HashAlgorithm SHA256 }
foreach ($s in 'Root', 'TrustedPublisher') { $store = Get-Item "Cert:\LocalMachine\$s"; $store.Open('ReadWrite'); $store.Add($cert); $store.Close() }
"signature: " + (Set-AuthenticodeSignature "$d\lmtest.sys" $cert -HashAlgorithm SHA256).Status
sc.exe create lmtest type= kernel binPath= "$d\lmtest.sys" | Out-Null
sc.exe start lmtest | Select-String 'STATE|FAILED|\d+:'
foreach ($i in 1..3) { "--- run $i"; & "$d\ask.exe" }
sc.exe stop lmtest | Select-String 'STATE|FAILED'
sc.exe delete lmtest | Out-Null
