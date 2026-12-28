# Makes the policy "only drivers signed by Microsoft or by us" out of Microsoft's own example. Run in Windows as administrator.
param([string]$Dir = 'C:\own', [string]$PolicyCer, [string]$DriverCer, [switch]$Audit)
$ErrorActionPreference = 'Stop'; $ProgressPreference = 'SilentlyContinue'
$x = "$Dir\own.xml"
function Remove-Programs {   # the part about programs (scenario 12) has to go completely when only drivers are checked
    $d = New-Object Xml.XmlDocument; $d.PreserveWhitespace = $true; $d.Load($x)
    $n = New-Object Xml.XmlNamespaceManager $d.NameTable; $n.AddNamespace('s', 'urn:schemas-microsoft-com:sipolicy')
    $u = $d.SelectSingleNode("//s:SigningScenario[@Value='12']", $n); [void]$u.ParentNode.RemoveChild($u); $d.Save($x)
}
Copy-Item "$env:windir\schemas\CodeIntegrity\ExamplePolicies\DefaultWindows_Enforced.xml" $x -Force
(Get-Item $x).IsReadOnly = $false
Set-RuleOption -FilePath $x -Option 6 -Delete    # the policy has to be signed
Set-RuleOption -FilePath $x -Option 0 -Delete    # programs stay free, only drivers are checked
Set-RuleOption -FilePath $x -Option 17 -Delete   # no supplemental policies: this one file is the whole rule
Set-RuleOption -FilePath $x -Option 10           # a refused boot driver leads to audit mode instead of a Windows that won't start
if ($Audit) { Set-RuleOption -FilePath $x -Option 3 } else { Set-RuleOption -FilePath $x -Option 3 -Delete }
Remove-Programs
Add-SignerRule -FilePath $x -CertificatePath $PolicyCer -Update
Add-SignerRule -FilePath $x -CertificatePath $DriverCer -Kernel
[void](Set-CIPolicyIdInfo -FilePath $x -ResetPolicyID -PolicyName 'Longmode own drivers')
Remove-Programs   # Add-SignerRule brings the part back, empty
$id = ([xml](Get-Content $x)).SiPolicy.PolicyID
[void](ConvertFrom-CIPolicy -XmlFilePath $x -BinaryFilePath "$Dir\$id.cip")
"POLICY $id"; Get-Item "$Dir\$id.cip" | ForEach-Object { "$($_.Name) $($_.Length)" }
