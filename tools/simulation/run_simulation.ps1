<#
.SYNOPSIS
    Runs the client against Mock_Server on this PC (simulation build).
.DESCRIPTION
    Build first:
        cmake --preset Win_x64-simulation
        cmake --build --preset build-Win_x64-simulation --target Client_L3 Mock_Server

    The simulation client is the release client with a console for its logs: it connects to
    SERVER_ADDRESS from Config.hpp (192.168.1.24:8000) and REALLY locks and signs out this
    Windows session. Save your work, or use a test account.
    Mock_Server follows that address: it adds 192.168.1.24 to this PC while it runs, so it
    is started as Administrator (UAC prompt).

    Checks before starting:
      - Wi-Fi off and internet not reachable (the client signs out when it can reach the
        internet: CONNECT_TO_INTERNET)
      - port 8000 free (another Mock_Server or server already listening would get the client)
      - the allowed camera (Webcam UC300) is plugged in (only a warning)
    Then it starts Mock_Server (as Administrator) and Client_L3, each in its own console window.
#>

param(
    [string]$BuildDir = (Join-Path $PSScriptRoot "..\..\build\Win_x64-simulation\Release"),
    [int]$Port = 8000
)

$ErrorActionPreference = "Stop"
$BuildDir = (Resolve-Path $BuildDir).Path
$mock = Join-Path $BuildDir "Mock_Server.exe"
$client = Join-Path $BuildDir "Client_L3.exe"
foreach ($exe in $mock, $client) {
    if (-not (Test-Path $exe)) { throw "$exe not found: build the Win_x64-simulation preset first." }
}

function Fail($msg) { Write-Host "STOP: $msg" -ForegroundColor Red; exit 1 }

# 1. No internet: Wi-Fi off and nothing reachable
$wifiUp = Get-NetAdapter -ErrorAction SilentlyContinue |
    Where-Object { ($_.Name -match 'Wi-?Fi|Wireless' -or $_.InterfaceDescription -match 'Wireless|Wi-?Fi') -and $_.Status -eq 'Up' }
if ($wifiUp) { Fail "Wi-Fi is on ($($wifiUp.Name -join ', ')). Turn it off: the client signs out when the internet is reachable." }

$internet = $false
try {
    $tcp = New-Object Net.Sockets.TcpClient
    $internet = $tcp.ConnectAsync("8.8.8.8", 53).Wait(2000) -and $tcp.Connected
    $tcp.Close()
} catch { $internet = $false }
if ($internet) { Fail "The internet is reachable (another network is connected). Disconnect it first." }
Write-Host "[OK] Wi-Fi off, no internet" -ForegroundColor Green

# 2. Port free
$listener = Get-NetTCPConnection -LocalPort $Port -State Listen -ErrorAction SilentlyContinue | Select-Object -First 1
if ($listener) {
    $p = Get-Process -Id $listener.OwningProcess -ErrorAction SilentlyContinue
    Fail "Port $Port is already used by $($p.Path) (PID $($listener.OwningProcess)). Close it (type 'quit' in a Mock_Server) and run again."
}
Write-Host "[OK] Port $Port free" -ForegroundColor Green

# 3. Allowed camera (warning only: the client signs out without it)
$uc300 = Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue |
    Where-Object { $_.InstanceId -like 'USB\VID_2E03&PID_2205&MI_00*' -and $_.Status -eq 'OK' }
if ($uc300) { Write-Host "[OK] Webcam UC300 present" -ForegroundColor Green }
else { Write-Host "[WARN] Webcam UC300 not found: the client will count down and SIGN OUT." -ForegroundColor Yellow }

Write-Host ""
Write-Host "The client REALLY locks and signs out this session. Save your work." -ForegroundColor Yellow
if ((Read-Host "Start the simulation? (y/n)") -ne 'y') { exit 0 }

# 4. Mock first, then wait until it listens
# As Administrator: it adds SERVER_ADDRESS's IP to this PC while it runs
Start-Process -FilePath $mock -WorkingDirectory $BuildDir -Verb RunAs
$deadline = (Get-Date).AddSeconds(15)
while (-not (Get-NetTCPConnection -LocalPort $Port -State Listen -ErrorAction SilentlyContinue)) {
    if ((Get-Date) -gt $deadline) { Fail "Mock_Server did not start listening on port $Port." }
    Start-Sleep -Milliseconds 300
}
Write-Host "[OK] Mock_Server listening on port $Port (frames and log in $BuildDir). Check its window shows 'OK: clients connect to ...'" -ForegroundColor Green

# 5. Client
Start-Process -FilePath $client -WorkingDirectory $BuildDir
Write-Host "[OK] Client_L3 started. Type 'help' in the Mock_Server window for commands." -ForegroundColor Green
