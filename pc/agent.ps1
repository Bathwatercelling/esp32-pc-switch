param([Parameter(Mandatory)][string]$Board)
$key = [Text.Encoding]::ASCII.GetBytes((Get-Content "$env:LOCALAPPDATA\pc-switch\agent.key" -Raw).Trim())
$hmac = [Security.Cryptography.HMACSHA256]::new($key)
$log = "$env:LOCALAPPDATA\pc-switch\agent.log"
$lastError = ''
while ($true) {
    try {
        $n = [guid]::NewGuid().ToString('N')
        $r = Invoke-RestMethod "http://$Board/off?n=$n" -TimeoutSec 3
        $want = -join ($hmac.ComputeHash([Text.Encoding]::ASCII.GetBytes($n + '1')) | ForEach-Object { $_.ToString('x2') })
        if ($r -ceq "1$want") {
            Add-Content $log "$(Get-Date -Format s) shutdown requested"
            shutdown /s /f /t 0
        }
        $lastError = ''
    } catch {
        if ($_.Exception.Message -ne $lastError) {
            $lastError = $_.Exception.Message
            Add-Content $log "$(Get-Date -Format s) $lastError"
        }
    }
    Start-Sleep 5
}
