// netviz — passive LAN device visualizer.
//
// Captures traffic on a network interface, builds a live model of the
// devices and the conversations between them, and serves a web UI that
// draws the network as an interactive graph.
//
// Requires privileges to capture (run with sudo, or grant the binary
// CAP_NET_RAW + CAP_NET_ADMIN — see the README).

#include <pcap.h>
#include <sys/stat.h>

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

#include "device.hpp"
#include "http_server.hpp"
#include "net_utils.hpp"
#include "oui.hpp"
#include "packet_capture.hpp"

namespace {

HttpServer*    g_server  = nullptr;
PacketCapture* g_capture = nullptr;

void onSignal(int) {
    // Async-signal-safe enough for shutdown: just break the loops.
    if (g_server) g_server->stop();
}

double nowSeconds() {
    timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return static_cast<double>(ts.tv_sec) + ts.tv_nsec / 1e9;
}

bool fileExists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 && (st.st_mode & S_IFREG);
}

std::string dirOf(const std::string& path) {
    size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? "." : path.substr(0, slash);
}

// Locate the frontend directory by probing a few sensible candidates
// relative to the CWD and the executable.
std::string findWebRoot(const std::string& argv0) {
    const std::string exeDir = dirOf(argv0);
    const std::string candidates[] = {
        "frontend", "../frontend", "./frontend",
        exeDir + "/frontend", exeDir + "/../frontend",
    };
    for (const auto& c : candidates) {
        if (fileExists(c + "/index.html")) return c;
    }
    return "frontend";  // fall back; server will 404 if truly missing
}

void listInterfaces() {
    char errbuf[PCAP_ERRBUF_SIZE] = {0};
    pcap_if_t* devs = nullptr;
    if (pcap_findalldevs(&devs, errbuf) != 0) {
        std::fprintf(stderr, "Could not list interfaces: %s\n", errbuf);
        return;
    }
    std::printf("Available interfaces:\n");
    for (pcap_if_t* d = devs; d; d = d->next) {
        std::printf("  %-16s %s%s\n", d->name,
                    d->description ? d->description : "",
                    (d->flags & PCAP_IF_LOOPBACK) ? " [loopback]" : "");
    }
    pcap_freealldevs(devs);
}

void usage(const char* prog) {
    std::printf(
        "netviz — passive LAN device visualizer\n\n"
        "Usage: %s [options]\n\n"
        "  -i, --iface NAME    Capture interface (default: auto-detect)\n"
        "  -p, --port N        HTTP port (default: 8067)\n"
        "      --host ADDR     Bind address (default: 127.0.0.1)\n"
        "  -w, --webroot DIR   Frontend directory (default: auto-detect)\n"
        "  -o, --oui FILE      Extra MAC vendor file (Wireshark manuf or IEEE oui.csv)\n"
        "  -f, --filter EXPR   BPF capture filter, e.g. \"not port 8067\"\n"
        "  -l, --list          List capture interfaces and exit\n"
        "  -h, --help          Show this help\n\n"
        "Then open http://127.0.0.1:<port>/ in a browser.\n",
        prog);
}

}  // namespace

int main(int argc, char** argv) {
    std::string iface, host = "127.0.0.1", webRoot, ouiFile, bpf;
    uint16_t    port = 8067;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "Missing value for %s\n", name);
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "-h" || a == "--help") { usage(argv[0]); return 0; }
        else if (a == "-l" || a == "--list") { listInterfaces(); return 0; }
        else if (a == "-i" || a == "--iface")   iface   = next("--iface");
        else if (a == "-p" || a == "--port") {
            const std::string val = next("--port");
            try {
                port = static_cast<uint16_t>(std::stoi(val));
            } catch (const std::exception&) {
                std::fprintf(stderr, "Invalid port number: %s\n", val.c_str());
                return 2;
            }
        }
        else if (a == "--host")                 host    = next("--host");
        else if (a == "-w" || a == "--webroot") webRoot = next("--webroot");
        else if (a == "-o" || a == "--oui")     ouiFile = next("--oui");
        else if (a == "-f" || a == "--filter")  bpf     = next("--filter");
        else { std::fprintf(stderr, "Unknown option: %s\n\n", a.c_str()); usage(argv[0]); return 2; }
    }

    if (webRoot.empty()) webRoot = findWebRoot(argv[0]);

    const double startTime = nowSeconds();

    // --- Discover local network facts ---
    NetInfo net;
    net.gather(iface);

    // --- Vendor database ---
    OuiDb oui;
    if (!ouiFile.empty()) {
        long n = oui.loadFile(ouiFile);
        if (n < 0) std::fprintf(stderr, "[oui] could not open %s\n", ouiFile.c_str());
        else       std::printf("[oui] loaded %ld vendor entries\n", n);
    }

    // --- Shared model ---
    DeviceTable table(startTime);

    // --- Packet capture ---
    PacketCapture capture(table, net, oui);
    if (!capture.open(iface, bpf)) {
        std::fprintf(stderr, "Capture init failed: %s\n", capture.lastError().c_str());
        std::fprintf(stderr,
            "Hint: capturing needs privileges. Try 'sudo %s' or grant the\n"
            "binary capabilities: sudo setcap cap_net_raw,cap_net_admin=eip %s\n",
            argv[0], argv[0]);
        return 1;
    }
    // Re-gather now that we know the concrete interface (after auto-detect).
    net.gather(capture.interface());
    table.setMeta(net, capture.interface());

    // --- HTTP server ---
    HttpServer server(table, webRoot, startTime);
    if (!server.listen(host, port)) {
        std::fprintf(stderr, "HTTP listen failed: %s\n", server.lastError().c_str());
        return 1;
    }

    g_server  = &server;
    g_capture = &capture;
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    capture.start();

    std::printf("\n  netviz running\n");
    std::printf("  ├─ interface : %s\n", capture.interface().c_str());
    std::printf("  ├─ gateway   : %s\n", net.gatewayIp().empty() ? "(unknown)" : net.gatewayIp().c_str());
    std::printf("  ├─ subnet    : %s\n", net.subnetCidr().empty() ? "(unknown)" : net.subnetCidr().c_str());
    std::printf("  ├─ web root  : %s\n", webRoot.c_str());
    std::printf("  └─ open      : http://%s:%u/\n\n", host.c_str(), port);
    std::fflush(stdout);

    server.serveForever();  // blocks until SIGINT/SIGTERM

    std::printf("\nShutting down...\n");
    capture.stop();
    return 0;
}
