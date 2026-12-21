param([Parameter(Mandatory)][string]$Board)
$dir = "$env:LOCALAPPDATA\pc-switch"
New-Item -ItemType Directory -Force $dir | Out-Null
Copy-Item "$PSScriptRoot\agent.ps1" "$dir\agent.ps1" -Force
$keyFile = "$dir\agent.key"
if (-not (Test-Path $keyFile)) {
    $bytes = [byte[]]::new(32)
    [Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($bytes)
    Set-Content $keyFile (-join ($bytes | ForEach-Object { $_.ToString('x2') })) -NoNewline
}
icacls $keyFile /inheritance:r /grant:r "${env:USERNAME}:F" | Out-Null
$cmd = "conhost.exe --headless powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$dir\agent.ps1`" -Board $Board"
Set-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name PcSwitchAgent -Value $cmd
Get-CimInstance Win32_Process -Filter "Name='powershell.exe'" | Where-Object CommandLine -match 'pc-switch\\agent.ps1' | ForEach-Object { Stop-Process -Id $_.ProcessId }
Start-Process conhost.exe -ArgumentList '--headless', 'powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$dir\agent.ps1`"", '-Board', $Board
"Agent installed and running. Put this line into secrets.h:"
"#define AGENT_KEY `"$((Get-Content $keyFile -Raw).Trim())`""
