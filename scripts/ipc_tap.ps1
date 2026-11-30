# Dev helper: connect to the running core as an extra client and dump packets.
# Useful to prove a UI action produced the expected IPC traffic.
#   ipc_tap.ps1 -Seconds 10
#   ipc_tap.ps1 -Send '{"op":"tool.overtime.sim_gift","gift":"玫瑰","count":1,"user":"tap"}'
param(
  [int]$Seconds = 10,
  [string]$Addr = "127.0.0.1",
  [int]$Port = 19877,
  [string]$Send = ""
)

$client = New-Object System.Net.Sockets.TcpClient($Addr, $Port)
$stream = $client.GetStream()
$writer = New-Object System.IO.StreamWriter($stream, (New-Object System.Text.UTF8Encoding($false)))
$writer.NewLine = "`n"
$writer.AutoFlush = $true
$reader = New-Object System.IO.StreamReader($stream, (New-Object System.Text.UTF8Encoding($false)))

if ($Send) { $writer.WriteLine($Send); Write-Host ">> $Send" }

$end = (Get-Date).AddSeconds($Seconds)
$stream.ReadTimeout = 1000
while ((Get-Date) -lt $end) {
  try {
    $line = $reader.ReadLine()
    if ($line) { Write-Host ("<< " + $line) }
  } catch [System.IO.IOException] {
    # read timeout: keep waiting until the window closes
  }
}
$client.Close()
