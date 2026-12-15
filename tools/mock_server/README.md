# Mock_Server

A stand-in for the face recognition server, for testing the client without it. It builds
as `Mock_Server.exe` with the client (CMake option `BUILD_MOCK_SERVER`, on by default) and
uses the same WebSocket and JSON libraries.

What it does:

- accepts the client's WebSocket connection (any path; the client uses `/ws`)
- answers every frame with `NO_ACTION / EMPTY`, as the real server does when the right
  user is in front of the camera (turn off with `--no-auto-reply` or `auto off`)
- saves the latest frame of each client to `frames/<user>_latest.jpg`, so you can open it
  and see which camera the picture came from
- prints a status line per client every 5 s, and a note when a client stops sending frames
- logs every close with its code and reason decoded, e.g.
  `code 4000 ... => action 4 (ERROR), reason 14 (UNAUTHORIZED_CAMERA)`, plus a banner for
  an unauthorized camera
- sends actions to the client from console commands (type `help`)
- writes everything to `mock_server.log` too

## Simulation on one PC (Wi-Fi off)

The mock follows the client's `SERVER_ADDRESS` (`Config.hpp`), never the other way round, so the client is the same build that ships.

```powershell
cmake --preset Win_x64-simulation        # the release client with a console for its logs
cmake --build --preset build-Win_x64-simulation --target Client_L3 Mock_Server
tools\simulation\run_simulation.ps1
```

**What the script checks before starting:**
- Wi-Fi is off and the internet is not reachable. The client signs out when it can reach the internet.
- Port 8000 is free.
- The Webcam UC300 is plugged in. A missing camera is only a warning.

**What it starts:**
- `Mock_Server` **as Administrator**, so it can add `192.168.1.24` to this PC; see "Running it".
- The client, in its own window.

The client **really locks and signs out**, so save your work or use a test account.

## Running it

```
Mock_Server.exe [--port <port>] [--frames frames] [--log mock_server.log] [--no-auto-reply]
```

The mock follows the client's `SERVER_ADDRESS` in `include/Config.hpp`, which both programs are built with:

- **Port:** by default it listens on the port in `SERVER_ADDRESS` (`8000`), on every address of the PC.
- **If the host (`192.168.1.24`) is not an address of this PC:**
  - The mock **adds it** to an active network adapter. It prefers one with no gateway, such as the VMware host-only adapter that stays up with Wi-Fi off.
  - The added address is only for reaching the mock: it is not used for this PC's other traffic.
  - It is removed when you type `quit` or close the window. If the mock is killed, it expires on its own after 12 hours.
  - Adding an address needs **Administrator**. Run the mock elevated.
  - Don't do this on the real network while the real server at that address is up.
- **Success:** the mock prints `OK: clients connect to 192.168.1.24:8000 … and this mock is there`. Otherwise it prints a warning that says why.

Allow the port through Windows Firewall on the mock's PC.

Before testing on a client PC:

- **Use a test Windows account.** A release build really signs the user out. A debug build
  never signs out (the countdown repeats) but logs what it finds to its console.
- **The client PC must have no internet access.** The client signs out when it can reach
  the internet (`CONNECT_TO_INTERNET`), which would hide every other result.

## Console commands

| Command | Sends | Effect on the client |
|---|---|---|
| `pause` / `resume` | WARNING / PAUSED_CLIENT, RESUME_CLIENT | stops / restarts sending frames |
| `noface` | LOCK_SCREEN / NO_FACE | counts toward the no-face lock |
| `wronguser` | LOCK_SCREEN / WRONG_USER | counts toward the wrong-user lock |
| `spoof` | SIGN_OUT / SPOOF_IMAGE | counts toward the spoof sign out |
| `phone` | SIGN_OUT / PHONE_DETECTION | |
| `empty` | NO_ACTION / EMPTY | resets the client's counters |
| `send A R` | any action and reason numbers | |
| `auto on\|off` | | answer every frame with NO_ACTION / EMPTY or not |
| `list` | | connected clients and frame counts |
| `kick` | | closes every connection (code 1000) |
| `quit` | | stops the server |

## Testing the camera allowlist

Start the mock, then the client on the test PC with only the Webcam UC300 plugged in.

| Test | What the mock should show |
|---|---|
| Only the UC300 | Client connects, frames every ~1 s, `frames/<user>_latest.jpg` is the UC300's picture |
| Plug a second webcam in while running | Within ~2 s: `Client closed ... code 4000 ... reason 14 (UNAUTHORIZED_CAMERA)` and the banner. The client shows the countdown and signs out after 5 s (release) |
| Unplug that webcam during the countdown | Nothing changes: the client still signs out |
| Log in with a foreign camera (or OBS Virtual Camera installed) | **No connection at all.** The client opens no camera and never connects. The countdown runs on the client |
| `pause`, then plug a second webcam in | Frames stopped by the pause; the countdown still runs. When it ends the client closes with `code 1000 ... action 2 (SIGN_OUT), reason 14` |
| Win+L during the countdown | Client closes with code 1000 "Session locked or inactive". The countdown already started keeps running: the sign out still happens |
| Unplug the UC300 (nothing else plugged in) | Frames stop, then a close with reason 3 (CAMERA_NOT_ATTACH): code 4000 at once, or code 1000 with action 2 (SIGN_OUT) when the countdown ends |
| `CAMERA_ALLOWLIST_ENFORCE false` and a second webcam | Frames keep coming, no close: report-only mode only logs on the client |
