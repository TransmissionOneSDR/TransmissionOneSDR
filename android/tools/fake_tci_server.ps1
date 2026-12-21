# Test-only stand-in for the PC's TCI server, so the Android app can be tried in an emulator without the radio program:
# it accepts one WebSocket client, announces two receivers, streams synthetic I/Q for both, and logs (and echoes) the
# vfo / modulation / rx_volume commands it receives. It NEVER accepts any transmit command. Usage:
#   powershell -ExecutionPolicy Bypass -File fake_tci_server.ps1 [-Port 50001] [-Log fake_tci.log] [-OneReceiver]
param([int]$Port = 50001, [string]$Log = "fake_tci.log", [switch]$OneReceiver)

$ErrorActionPreference = "Stop"
$rand = New-Object System.Random 7
function Log($m) { Add-Content -Path $Log -Value ("{0:HH:mm:ss.fff} {1}" -f (Get-Date), $m) }

# One synthetic 1024-sample I/Q block per receiver, built from whole-bin tones so consecutive blocks join seamlessly.
function New-IqBlock([int]$rx, [double[]]$tonesBins, [double]$amp) {
    $n = 1024
    $bytes = New-Object byte[] (64 + $n * 8)
    [BitConverter]::GetBytes([int]$rx).CopyTo($bytes, 0)
    [BitConverter]::GetBytes([int]48000).CopyTo($bytes, 4)
    [BitConverter]::GetBytes([int]3).CopyTo($bytes, 8)      # float32
    [BitConverter]::GetBytes([int]($n * 2)).CopyTo($bytes, 20)
    [BitConverter]::GetBytes([int]0).CopyTo($bytes, 24)     # IQ
    [BitConverter]::GetBytes([int]2).CopyTo($bytes, 28)
    for ($i = 0; $i -lt $n; $i++) {
        $re = ($rand.NextDouble() - 0.5) * 0.0004; $im = ($rand.NextDouble() - 0.5) * 0.0004
        foreach ($b in $tonesBins) {
            $ph = 2 * [Math]::PI * $b * $i / $n
            $re += $amp * [Math]::Cos($ph); $im += $amp * [Math]::Sin($ph)
        }
        [BitConverter]::GetBytes([single]$re).CopyTo($bytes, 64 + $i * 8)
        [BitConverter]::GetBytes([single]$im).CopyTo($bytes, 68 + $i * 8)
    }
    return $bytes
}
$iq0 = New-IqBlock 0 @(110, -170, 40) 0.02
$iq1 = New-IqBlock 1 @(-60, 200) 0.006

function Send-Frame($stream, [int]$opcode, [byte[]]$payload) {
    $hdr = New-Object System.Collections.Generic.List[byte]
    $hdr.Add([byte](0x80 -bor $opcode))
    if ($payload.Length -lt 126) { $hdr.Add([byte]$payload.Length) }
    else { $hdr.Add(126); $hdr.Add([byte]($payload.Length -shr 8)); $hdr.Add([byte]($payload.Length -band 255)) }
    $stream.Write($hdr.ToArray(), 0, $hdr.Count); $stream.Write($payload, 0, $payload.Length)
}
function Send-Text($stream, [string]$t) { Send-Frame $stream 1 ([Text.Encoding]::UTF8.GetBytes($t)) }

$listener = New-Object Net.Sockets.TcpListener ([Net.IPAddress]::Any), $Port
$listener.Start()
Log "listening on $Port"
while ($true) {
    $client = $listener.AcceptTcpClient()
    $stream = $client.GetStream()
    try {
        # WebSocket handshake
        $buf = New-Object byte[] 4096
        $n = $stream.Read($buf, 0, $buf.Length)
        $req = [Text.Encoding]::ASCII.GetString($buf, 0, $n)
        $key = ([regex]::Match($req, "Sec-WebSocket-Key:\s*(\S+)", "IgnoreCase")).Groups[1].Value
        $sha = [Security.Cryptography.SHA1]::Create()
        $accept = [Convert]::ToBase64String($sha.ComputeHash([Text.Encoding]::ASCII.GetBytes($key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11")))
        $resp = "HTTP/1.1 101 Switching Protocols`r`nUpgrade: websocket`r`nConnection: Upgrade`r`nSec-WebSocket-Accept: $accept`r`n`r`n"
        $rb = [Text.Encoding]::ASCII.GetBytes($resp); $stream.Write($rb, 0, $rb.Length)
        Log "client connected"

        $state = @{ f0 = 7146000; m0 = "lsb"; v0 = 55; f1 = 14074000; m1 = "usb"; v1 = 40 }
        $rx2 = -not $OneReceiver
        Send-Text $stream ("trx_count:{0};vfo:0,0,{1};modulation:0,{2};rx_volume:0,0,{3};" -f $(if ($rx2) { 2 } else { 1 }), $state.f0, $state.m0, $state.v0)
        if ($rx2) { Send-Text $stream ("vfo:1,0,{0};modulation:1,{1};rx_volume:1,0,{2};" -f $state.f1, $state.m1, $state.v1) }
        Send-Text $stream "spot:JA1XYZ,FT8,7146800,0,test;spot:G4ABC,SSB,7145200,0,test;ready;"
        $tick = 0
        while ($client.Connected) {
            # read whatever the app sent (client frames are masked)
            while ($stream.DataAvailable) {
                $h = New-Object byte[] 2; [void]$stream.Read($h, 0, 2)
                $op = $h[0] -band 15; $len = $h[1] -band 127; $masked = ($h[1] -band 128) -ne 0
                if ($len -eq 126) { $e = New-Object byte[] 2; [void]$stream.Read($e, 0, 2); $len = ($e[0] -shl 8) + $e[1] }
                elseif ($len -eq 127) { throw "frame too large" }
                $mask = New-Object byte[] 4; if ($masked) { [void]$stream.Read($mask, 0, 4) }
                $p = New-Object byte[] $len; $got = 0
                while ($got -lt $len) { $got += $stream.Read($p, $got, $len - $got) }
                if ($masked) { for ($i = 0; $i -lt $len; $i++) { $p[$i] = $p[$i] -bxor $mask[$i % 4] } }
                if ($op -eq 8) { throw "closed by client" }
                if ($op -eq 1) {
                    $text = [Text.Encoding]::UTF8.GetString($p); Log "rx: $text"
                    if ($text -match "^(trx|tune)\b") { Log "REFUSED transmit command (test server never transmits)"; continue }
                    if ($text -match "^vfo:(\d),0,(\d+);") { $r = $matches[1]; $state["f$r"] = [long]$matches[2]; Send-Text $stream ("vfo:{0},0,{1};" -f $r, $matches[2]) }
                    elseif ($text -match "^modulation:(\d),(\w+);") { Send-Text $stream ("modulation:{0},{1};" -f $matches[1], $matches[2]) }
                    elseif ($text -match "^rx_volume:(\d),0,(\d+);") { Send-Text $stream ("rx_volume:{0},0,{1};" -f $matches[1], $matches[2]) }
                }
            }
            Send-Frame $stream 2 $iq0
            if ($rx2) { Send-Frame $stream 2 $iq1 }
            $tick++
            if ($tick % 10 -eq 0) {
                $s0 = -79 + 6 * [Math]::Sin($tick / 40.0); $s1 = -95 + 4 * [Math]::Sin($tick / 25.0)
                $t = "rx_channel_sensors:0,0,{0:N1};" -f $s0
                if ($rx2) { $t += "rx_channel_sensors:1,0,{0:N1};" -f $s1 }
                Send-Text $stream ($t + "tx_sensors:0,-100.0,0.0,0.0,1.0;")
            }
            Start-Sleep -Milliseconds 18
        }
    } catch { Log "session ended: $($_.Exception.Message)" }
    finally { $client.Close(); Log "client closed" }
}
