Remove-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name PcSwitchAgent -ErrorAction SilentlyContinue
Get-CimInstance Win32_Process -Filter "Name='powershell.exe'" | Where-Object CommandLine -match 'pc-switch\\agent.ps1' | ForEach-Object { Stop-Process -Id $_.ProcessId }
Remove-Item "$env:LOCALAPPDATA\pc-switch" -Recurse -Force -ErrorAction SilentlyContinue
"Agent removed."
