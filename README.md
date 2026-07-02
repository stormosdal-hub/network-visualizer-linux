# netviz — Network Traffic Visualizer

A passive LAN visualizer: a C++ backend sniffs traffic on a network
interface, builds a live model of the devices on your network (and the
conversations between them), and serves a browser UI that draws it all
as an interactive force-directed graph — IP, MAC, vendor, packet/byte
counts and a live packet feed. Think of it as a *visual*, map-first take
on what Wireshark shows as a packet list.

> **Scope & ethics.** This is a passive monitor for a network **you own
> or are authorized to inspect**. It reads frames already on your link;
> it does not inject, scan, or attack anything. Capturing traffic on
> networks you don't control may be illegal.

---

## What it shows

- **Devices** as nodes, keyed by MAC (the way a switch sees a LAN),
  colored as *this machine* / *gateway* / *LAN device*, sized by traffic.
- **Links** between devices that have exchanged packets, weighted by bytes.
- **Per-device details**: MAC, vendor (from the OUI), all observed IPv4/
  IPv6 addresses, packets & bytes sent/received, first/last seen, and the
  list of peers it talks to.
- **A rolling packet feed** (protocol, endpoints, ports, size).
- Live stats: device/link counts, total packets and bytes.

The frontend is plain HTML/CSS/JS (no build step, no CDN — works fully
offline). The graph physics and rendering are hand-rolled on `<canvas>`.

---

## Architecture

```
                 ┌──────────────────────── C++ backend (netviz) ───────────────────────┐
   network   →   │  libpcap capture thread → parse Eth/ARP/IPv4/IPv6/TCP/UDP            │
   interface     │       ↓ Observation                                                 │
                 │  DeviceTable (mutex-guarded): devices + links + recent-packet ring   │
                 │       ↑ toJson()                                                     │
                 │  tiny HTTP server (POSIX sockets) ── serves frontend/ + /api/snapshot│
                 └──────────────────────────────────────────────────────────────────────┘
                                              ↑  HTTP (poll every 1–10s)
                 ┌────────────────────────── browser frontend ─────────────────────────┐
                 │  api.js → graph.js (force layout + canvas) → app.js (UI, panels)     │
                 └──────────────────────────────────────────────────────────────────────┘
```

Source layout:

```
network_visualizer/
├── CMakeLists.txt
├── README.md
├── backend/
│   ├── main.cpp                 # CLI, wiring, signals
│   ├── include/                 # headers (json, net_utils, oui, device,
│   │                            #          packet_capture, http_server)
│   └── src/                     # implementations
└── frontend/
    ├── index.html
    ├── css/style.css
    └── js/{api,graph,app}.js
```

---

## Build

**Dependency:** libpcap development headers. (Detected: g++ 13, CMake 3.28;
`pcap.h` was **not** installed on this machine — install it first.)

```bash
# Debian/Ubuntu
sudo apt install build-essential cmake libpcap-dev
# Fedora/RHEL:  sudo dnf install gcc-c++ cmake libpcap-devel
# Arch:         sudo pacman -S base-devel cmake libpcap
# macOS:        brew install cmake libpcap
```

Then:

```bash
cd network_visualizer
cmake -S . -B build
cmake --build build -j
```

The binary lands at `build/netviz`, and the frontend is copied to
`build/frontend/` so it's found automatically.

---

## Run

Capturing packets needs elevated privileges. Either run with `sudo`:

```bash
sudo ./build/netviz
```

…or (preferred) grant just the capture capabilities once, then run as
your normal user:

```bash
sudo setcap cap_net_raw,cap_net_admin=eip ./build/netviz
./build/netviz
```

Then open <http://127.0.0.1:8067/>.

### Options

```
-i, --iface NAME    Capture interface (default: auto-detect)
-p, --port N        HTTP port (default: 8067)
    --host ADDR     Bind address (default: 127.0.0.1)
-w, --webroot DIR   Frontend directory (default: auto-detect)
-o, --oui FILE      Extra MAC vendor file (Wireshark 'manuf' or IEEE oui.csv)
-f, --filter EXPR   BPF capture filter, e.g. "not port 8067"
-l, --list          List capture interfaces and exit
-h, --help          Show help
```

Examples:

```bash
./build/netviz -l                          # see interface names
sudo ./build/netviz -i wlan0 -p 9000       # specific interface + port
sudo ./build/netviz -f "not arp"           # ignore ARP chatter
sudo ./build/netviz -o /usr/share/wireshark/manuf   # full vendor names
```

> Bind stays on `127.0.0.1` by default. Only use `--host 0.0.0.0` on a
> trusted network — this server is intentionally minimal and unauthenticated.

---

## Notes, limits & ideas

- **MAC-keyed nodes** mean LAN hosts each get a node; traffic to the
  internet collapses onto the **gateway** node (you only ever see the
  router's MAC for off-LAN traffic). That's expected and matches how the
  link layer actually works.
- IPs are attributed to a device only when they're on your **local
  subnet** (or link-local IPv6), so external addresses don't get
  mis-assigned to the router.
- **Vendor lookup** ships with a small built-in OUI table; pass `--oui`
  with Wireshark's `manuf` file or the IEEE `oui.csv` for full coverage.
- **Best on a real Ethernet/Wi-Fi interface.** The Linux `any` pseudo-
  device uses a cooked (non-Ethernet) link type with no destination MAC,
  so device discovery is degraded there (a warning is printed).
- Possible extensions: reverse-DNS hostnames, persistence to disk,
  WebSocket push instead of polling, per-protocol traffic breakdown,
  and active ARP sweeps for quiet hosts.
```
