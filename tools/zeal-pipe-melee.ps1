# zeal-pipe-melee.ps1: print the Zeal pipe's melee messages (type 11) while you swing.
# Run in PowerShell with EverQuest (a /pipemelee build) logged in:  powershell -ExecutionPolicy Bypass -File zeal-pipe-melee.ps1
# Add -All to print every pipe message instead of only melee.
param([switch]$All)
$eq = Get-Process eqgame -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $eq) { Write-Host "eqgame.exe is not running"; exit 1 }
$pipe = New-Object System.IO.Pipes.NamedPipeClientStream('.', "zeal_$($eq.Id)", [System.IO.Pipes.PipeDirection]::In)
$pipe.Connect(5000)
Write-Host "Connected to zeal_$($eq.Id). Swing at something. Ctrl+C to stop."
$buf = New-Object byte[] 65536
$sb = New-Object System.Text.StringBuilder
$depth = 0; $inStr = $false; $esc = $false
while ($true) {
  $n = $pipe.Read($buf, 0, $buf.Length)
  if ($n -le 0) { Write-Host "Pipe closed"; break }
  foreach ($ch in [System.Text.Encoding]::UTF8.GetString($buf, 0, $n).ToCharArray()) {
    if ($depth -eq 0 -and $ch -ne '{') { continue }
    [void]$sb.Append($ch)
    if ($inStr) { if ($esc) { $esc = $false } elseif ($ch -eq '\') { $esc = $true } elseif ($ch -eq '"') { $inStr = $false }; continue }
    if ($ch -eq '"') { $inStr = $true } elseif ($ch -eq '{') { $depth++ } elseif ($ch -eq '}') {
      $depth--
      if ($depth -eq 0) {
        $obj = $sb.ToString(); [void]$sb.Clear()
        try { $o = $obj | ConvertFrom-Json } catch { continue }
        if ($All -or $o.type -eq 11) {
          $d = $o.data; if ($d -is [string]) { try { $d = $d | ConvertFrom-Json } catch {} }
          if ($o.type -eq 11) {
            '{0,-8} {1,-12} dmg {2,4}  hand {3,-9} ({4})  skill {5}  anim {6}  -> {7}' -f $d.result, ('t=' + $d.t), $d.damage, $d.hand, $d.hand_src, $d.skill_type, $d.anim, $d.target
          } else { "type $($o.type): $obj" }
        }
      }
    }
  }
}
