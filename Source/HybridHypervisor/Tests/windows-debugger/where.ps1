# Prints where this Windows has the parts of its kernel that kd.py needs, in the form kd.py wants.
# It only looks at the file. Nothing is changed, and no administrator is needed.
Add-Type -Namespace Longmode -Name Kernel -MemberDefinition @'
[DllImport("kernel32", CharSet = CharSet.Unicode)] public static extern IntPtr LoadLibraryEx(string name, IntPtr file, uint flags);
[DllImport("kernel32", CharSet = CharSet.Ansi)] public static extern IntPtr GetProcAddress(IntPtr module, string name);
'@
$kernel = [Longmode.Kernel]::LoadLibraryEx("$env:SystemRoot\System32\ntoskrnl.exe", [IntPtr]::Zero, 1)   # 1: map it, don't run it
if ($kernel -eq [IntPtr]::Zero) { throw 'ntoskrnl.exe could not be read' }
$found = foreach ($name in 'NtCreateFile', 'NtBuildNumber', 'KeBugCheckEx') {
    '{0}={1:x}' -f $name, ([Longmode.Kernel]::GetProcAddress($kernel, $name).ToInt64() - $kernel.ToInt64())
}
'KD_RVA=' + ($found -join ',')
