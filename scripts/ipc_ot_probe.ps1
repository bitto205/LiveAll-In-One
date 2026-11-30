# Direct IPC probe for overtime sim_gift -> ledger
$client = New-Object System.Net.Sockets.TcpClient("127.0.0.1", 19877)
$s = $client.GetStream()
$utf8 = New-Object System.Text.UTF8Encoding $false
$w = New-Object System.IO.StreamWriter($s, $utf8)
$w.NewLine = "`n"
$w.AutoFlush = $true
$r = New-Object System.IO.StreamReader($s, $utf8)
Start-Sleep -Milliseconds 500

$set = '{"op":"tool.overtime.set","settings":{"hours":2,"minutes":0,"seconds":0,"rules":[{"gift":"玫瑰","mode":"sub","value":1,"unit":"m","min":0,"max":0}]}}'
$cmd = '{"op":"tool.overtime.cmd","cmd":"reset"}'
$sim = '{"op":"tool.overtime.sim_gift","gift":"玫瑰","count":1,"user":"tap"}'
$w.WriteLine($set)
$w.WriteLine($cmd)
$w.WriteLine($sim)
Write-Host "sent set/reset/sim"

$s.ReadTimeout = 1500
$end = (Get-Date).AddSeconds(5)
while ((Get-Date) -lt $end) {
  try {
    $line = $r.ReadLine()
    if ($line -and ($line -match "ledger|error|tick")) {
      Write-Host $line
    }
  } catch {}
}
$client.Close()
