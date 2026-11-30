# Listen-only IPC tap (does not send).
param(
  [int]$Seconds = 20,
  [string]$Filter = "ledger|sim_gift|overtime|error|tick"
)
$client = New-Object System.Net.Sockets.TcpClient("127.0.0.1", 19877)
$s = $client.GetStream()
$utf8 = New-Object System.Text.UTF8Encoding $false
$r = New-Object System.IO.StreamReader($s, $utf8)
$s.ReadTimeout = 1000
$end = (Get-Date).AddSeconds($Seconds)
while ((Get-Date) -lt $end) {
  try {
    $line = $r.ReadLine()
    if ($line -and ($line -match $Filter)) { Write-Host $line }
  } catch {}
}
$client.Close()
