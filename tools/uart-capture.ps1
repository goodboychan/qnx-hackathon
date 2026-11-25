<#
.SYNOPSIS
  Capture a serial console (e.g. Raspberry Pi Debug Probe on a Pi 5) to a log file.

.DESCRIPTION
  Opens a COM port at 115200 8N1 and appends every received line, prefixed with
  a host timestamp, to the log file while echoing it to the console. Without
  -Port it lists the available ports and picks the Debug Probe (or the only
  USB serial port) automatically. Stops after -Seconds, or on Ctrl+C.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File tools\uart-capture.ps1 -Seconds 120
  powershell -ExecutionPolicy Bypass -File tools\uart-capture.ps1 -Port COM5 -Out C:\temp\boot.log

  Copyright 2026 Chanseok Kang
  SPDX-License-Identifier: Apache-2.0
#>
param(
    [string]$Port = "",
    [int]$Baud = 115200,
    [string]$Out = "$env:USERPROFILE\Downloads\pi5-uart.log",
    [int]$Seconds = 0
)

$ports = Get-CimInstance Win32_PnPEntity |
    Where-Object { $_.Name -match '\((COM\d+)\)' } |
    ForEach-Object { [pscustomobject]@{ Port = ($_.Name -replace '.*\((COM\d+)\).*', '$1'); Name = $_.Name; Id = $_.DeviceID } }

Write-Host "Serial ports:"
$ports | ForEach-Object { Write-Host ("  {0,-6} {1}  [{2}]" -f $_.Port, $_.Name, $_.Id) }

if (-not $Port) {
    # Raspberry Pi Debug Probe: USB vendor ID 2E8A. FTDI USB-UART adapters: 0403.
    $pick = $ports | Where-Object { $_.Id -match 'VID_(2E8A|0403)' -or $_.Name -match 'Debug Probe|CMSIS-DAP' } | Select-Object -First 1
    if (-not $pick) { Write-Error "No Debug Probe (USB VID 2E8A) or FTDI adapter (0403) found. Plug it in or pass -Port COMx."; exit 1 }
    $Port = $pick.Port
}

$sp = New-Object System.IO.Ports.SerialPort $Port, $Baud, ([System.IO.Ports.Parity]::None), 8, ([System.IO.Ports.StopBits]::One)
$sp.ReadTimeout = 500
$sp.NewLine = "`n"
try {
    $sp.Open()
} catch {
    Write-Error "Cannot open ${Port}: $($_.Exception.Message) (is the adapter plugged in, or is another program using the port?)"
    exit 1
}
Write-Host "Capturing $Port @ $Baud -> $Out (Ctrl+C to stop)"
Add-Content -Path $Out -Value ("==== capture start {0:yyyy-MM-dd HH:mm:ss} {1} @ {2} ====" -f (Get-Date), $Port, $Baud)

$deadline = if ($Seconds -gt 0) { (Get-Date).AddSeconds($Seconds) } else { [datetime]::MaxValue }
try {
    while ((Get-Date) -lt $deadline) {
        try {
            $line = $sp.ReadLine().TrimEnd("`r")
        } catch [System.TimeoutException] {
            continue
        }
        $stamped = "{0:HH:mm:ss.fff} {1}" -f (Get-Date), $line
        Write-Host $stamped
        Add-Content -Path $Out -Value $stamped
    }
} finally {
    $sp.Close()
    Add-Content -Path $Out -Value ("==== capture end {0:yyyy-MM-dd HH:mm:ss} ====" -f (Get-Date))
}
