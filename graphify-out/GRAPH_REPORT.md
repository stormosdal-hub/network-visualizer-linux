# Graph Report - .  (2026-07-03)

## Corpus Check
- 18 files · ~8,870 words
- Verdict: corpus is large enough that graph structure adds value.

## Summary
- 268 nodes · 420 edges · 13 communities (10 shown, 3 thin omitted)
- Extraction: 90% EXTRACTED · 0% INFERRED · 0% AMBIGUOUS · INFERRED: 1 edges (avg confidence: 0.5)
- Token cost: 0 input · 0 output

## Community Hubs (Navigation)
- [[_COMMUNITY_Device Model & STL Types|Device Model & STL Types]]
- [[_COMMUNITY_Project Architecture & Concepts|Project Architecture & Concepts]]
- [[_COMMUNITY_Server & Capture Interfaces|Server & Capture Interfaces]]
- [[_COMMUNITY_Entry Point & Network Utils|Entry Point & Network Utils]]
- [[_COMMUNITY_Frontend UI Components|Frontend UI Components]]
- [[_COMMUNITY_Network Discovery Headers|Network Discovery Headers]]
- [[_COMMUNITY_Force-Directed Graph Engine|Force-Directed Graph Engine]]
- [[_COMMUNITY_Packet Observation & Processing|Packet Observation & Processing]]
- [[_COMMUNITY_Packet Capture Engine|Packet Capture Engine]]
- [[_COMMUNITY_Application Glue & UI Logic|Application Glue & UI Logic]]
- [[_COMMUNITY_HTTP Server Implementation|HTTP Server Implementation]]
- [[_COMMUNITY_API Layer|API Layer]]
- [[_COMMUNITY_Hand-Rolled ForceGraph|Hand-Rolled ForceGraph]]

## God Nodes (most connected - your core abstractions)
1. `DeviceTable` - 32 edges
2. `NetInfo` - 18 edges
3. `PacketCapture` - 18 edges
4. `ForceGraph` - 18 edges
5. `Device` - 16 edges
6. `libpcap Capture Thread` - 14 edges
7. `HttpServer` - 13 edges
8. `Observation` - 13 edges
9. `netviz Executable` - 11 edges
10. `js/app.js` - 11 edges

## Surprising Connections (you probably didn't know these)
- `libpcap Capture Thread` --uses--> `libpcap Dependency`  [EXTRACTED]
  README.md → CMakeLists.txt
- `backend/src/device.cpp` --implements--> `DeviceTable`  [EXTRACTED]
  CMakeLists.txt → README.md
- `backend/src/net_utils.cpp` --implements--> `Local-Subnet IP Attribution`  [INFERRED]
  CMakeLists.txt → README.md
- `backend/src/packet_capture.cpp` --implements--> `libpcap Capture Thread`  [EXTRACTED]
  CMakeLists.txt → README.md
- `backend/src/http_server.cpp` --implements--> `Tiny HTTP Server`  [EXTRACTED]
  CMakeLists.txt → README.md

## Import Cycles
- None detected.

## Hyperedges (group relationships)
- **Poll cycle updates** — concept-polling, concept-snapshot, script-app, component-stats, component-meta, component-canvas, component-details-panel, component-feed-panel, component-status [INFERRED]
- **Script load order** — script-api, script-graph, script-app [INFERRED]
- **Top bar metadata fields** — field-m-iface, field-m-gateway, field-m-subnet, field-m-capture, component-meta [INFERRED]

## Communities (13 total, 3 thin omitted)

### Community 0 - "Device Model & STL Types"
Cohesion: 0.05
Nodes (38): deque, Device, bytesRecv, bytesSent, firstSeen, ipv4, ipv6, isGateway (+30 more)

### Community 1 - "Project Architecture & Concepts"
Cohesion: 0.07
Nodes (38): /api/snapshot endpoint, ARP Protocol, backend/include/, BPF Capture Filter, Browser Frontend, CMake Build System, C++17 Standard, Default HTTP Port 8067 (+30 more)

### Community 2 - "Server & Capture Interfaces"
Cohesion: 0.07
Nodes (30): atomic, HttpServer, error_, handleClient, listen, listenFd_, running_, serveForever (+22 more)

### Community 3 - "Entry Point & Network Utils"
Cohesion: 0.13
Nodes (25): dirOf(), fileExists(), findWebRoot(), listInterfaces(), main(), nowSeconds(), usage(), escape() (+17 more)

### Community 4 - "Frontend UI Components"
Cohesion: 0.13
Nodes (26): #graph (canvas), #canvas-wrap, .controls (control bar), #details (device details), #feed-panel (packet feed), #legend, #meta (metadata bar), #sidebar (+18 more)

### Community 5 - "Network Discovery Headers"
Cohesion: 0.12
Nodes (19): Ipv4Iface, addr, ip, mask, NetInfo, gatewayIp_, gather, iface_ (+11 more)

### Community 7 - "Packet Observation & Processing"
Cohesion: 0.14
Nodes (17): Observation, dstIp, dstMac, dstPort, length, proto, srcIp, srcMac (+9 more)

### Community 8 - "Packet Capture Engine"
Cohesion: 0.22
Nodes (12): OuiDb, pcap_pkthdr, defaultInterface(), handle(), ipProtoName(), ipv4Str(), ipv6Str(), macStr() (+4 more)

### Community 9 - "Application Glue & UI Logic"
Cohesion: 0.35
Nodes (11): ago(), esc(), humanBytes(), humanCount(), poll(), renderDetails(), renderFeed(), renderStats() (+3 more)

### Community 10 - "HTTP Server Implementation"
Cohesion: 0.27
Nodes (8): handleClient(), HttpServer(), listen(), mimeType(), nowSeconds(), sendResponse(), urlDecode(), writeAll()

## Knowledge Gaps
- **105 isolated node(s):** `listen`, `serveForever`, `stop`, `handleClient`, `webRoot_` (+100 more)
  These have ≤1 connection - possible missing edges or undocumented components.
- **3 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `Tiny HTTP Server` connect `Project Architecture & Concepts` to `HTTP Server Implementation`, `Entry Point & Network Utils`?**
  _High betweenness centrality (0.182) - this node is a cross-community bridge._
- **Why does `DeviceTable` connect `Device Model & STL Types` to `Server & Capture Interfaces`, `Entry Point & Network Utils`, `Packet Observation & Processing`, `Packet Capture Engine`, `HTTP Server Implementation`?**
  _High betweenness centrality (0.137) - this node is a cross-community bridge._
- **Why does `NetInfo` connect `Network Discovery Headers` to `Server & Capture Interfaces`, `Entry Point & Network Utils`?**
  _High betweenness centrality (0.073) - this node is a cross-community bridge._
- **What connects `listen`, `serveForever`, `stop` to the rest of the system?**
  _105 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `Device Model & STL Types` be split into smaller, more focused modules?**
  _Cohesion score 0.053426248548199766 - nodes in this community are weakly interconnected._
- **Should `Project Architecture & Concepts` be split into smaller, more focused modules?**
  _Cohesion score 0.06827880512091039 - nodes in this community are weakly interconnected._
- **Should `Server & Capture Interfaces` be split into smaller, more focused modules?**
  _Cohesion score 0.06951871657754011 - nodes in this community are weakly interconnected._