#include "oui.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <utility>

namespace {

// Normalize a MAC or OUI fragment to bare uppercase hex (no separators).
// Stops after `maxHex` hex digits so we can extract just the 6-digit OUI.
std::string normHex(const std::string& s, size_t maxHex) {
    std::string out;
    for (char c : s) {
        if (std::isxdigit(static_cast<unsigned char>(c))) {
            out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            if (out.size() >= maxHex) break;
        }
    }
    return out;
}

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    size_t b = s.find_last_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    return s.substr(a, b - a + 1);
}

}  // namespace

OuiDb::OuiDb() {
    // A small, hand-picked set covering hardware common on home/office
    // LANs. Load a full IEEE list with loadFile() for complete coverage.
    static const std::pair<const char*, const char*> kBuiltin[] = {
        {"FCFBFB", "Cisco"},        {"000C29", "VMware"},
        {"005056", "VMware"},       {"080027", "VirtualBox"},
        {"525400", "QEMU/KVM"},     {"B827EB", "Raspberry Pi"},
        {"DCA632", "Raspberry Pi"}, {"E45F01", "Raspberry Pi"},
        {"2CCF67", "Raspberry Pi"}, {"D83ADD", "Raspberry Pi"},
        {"3C5AB4", "Google"},       {"F4F5E8", "Google"},
        {"A4775B", "Google Nest"},  {"18B430", "Nest"},
        {"FCA667", "Amazon"},       {"44650D", "Amazon"},
        {"6837E9", "Amazon"},       {"F0272D", "Amazon"},
        {"AC63BE", "Amazon"},       {"DCA4CA", "Apple"},
        {"F0D1A9", "Apple"},        {"A4B197", "Apple"},
        {"3C0754", "Apple"},        {"8866A5", "Apple"},
        {"F82793", "Apple"},        {"D0817A", "Apple"},
        {"BCD074", "Apple"},        {"E0B9BA", "Apple"},
        {"5CF938", "Apple"},        {"001A11", "Google"},
        {"F4F26D", "TP-Link"},      {"5CA6E6", "TP-Link"},
        {"50C7BF", "TP-Link"},      {"AC84C6", "TP-Link"},
        {"C46E1F", "TP-Link"},      {"984827", "TP-Link"},
        {"E894F6", "TP-Link"},      {"A042B8", "TP-Link"},
        {"001599", "Samsung"},      {"D0667B", "Samsung"},
        {"F008F1", "Samsung"},      {"5492BE", "Samsung"},
        {"8425DB", "Samsung"},      {"E8508B", "Samsung"},
        {"002618", "Netgear"},      {"A040A0", "Netgear"},
        {"9C3DCF", "Netgear"},      {"3894ED", "Netgear"},
        {"204E7F", "Netgear"},      {"E091F5", "Netgear"},
        {"0018E7", "D-Link"},       {"1CBDB9", "D-Link"},
        {"C8D3A3", "D-Link"},       {"FC7516", "D-Link"},
        {"002401", "Belkin"},       {"944452", "Belkin"},
        {"EC1A59", "Belkin"},       {"0024B2", "Netgear"},
        {"D8FB5E", "ASUS"},         {"2C56DC", "ASUS"},
        {"AC220B", "ASUS"},         {"04D9F5", "ASUS"},
        {"1C872C", "ASUS"},         {"50465D", "ASUS"},
        {"C03FD5", "Elitegroup"},   {"001B63", "Apple"},
        {"E0286D", "AVM (Fritz!Box)"}, {"3810D5", "AVM (Fritz!Box)"},
        {"C0C9E3", "AVM (Fritz!Box)"}, {"7C2EBD", "Google Fiber"},
        {"FCECDA", "Ubiquiti"},     {"245A4C", "Ubiquiti"},
        {"788A20", "Ubiquiti"},     {"802AA8", "Ubiquiti"},
        {"687251", "Ubiquiti"},     {"F09FC2", "Ubiquiti"},
        {"E063DA", "Ubiquiti"},     {"DC9FDB", "Ubiquiti"},
        {"001D0F", "TP-Link"},      {"30B5C2", "TP-Link"},
        {"AC8112", "Espressif (ESP)"}, {"240AC4", "Espressif (ESP)"},
        {"3C71BF", "Espressif (ESP)"}, {"7CDFA1", "Espressif (ESP)"},
        {"84F3EB", "Espressif (ESP)"}, {"A848FA", "Espressif (ESP)"},
        {"EC94CB", "Espressif (ESP)"}, {"D8BFC0", "Espressif (ESP)"},
        {"500291", "Espressif (ESP)"}, {"246F28", "Espressif (ESP)"},
        {"001132", "Synology"},     {"0011D8", "ASUSTek"},
        {"40B076", "ASUS"},         {"708BCD", "ASUS"},
        {"3C8CF8", "Sonos"},        {"5CAAFD", "Sonos"},
        {"949F3E", "Sonos"},        {"B8E937", "Sonos"},
        {"000E58", "Sonos"},        {"5CE0C5", "Intel"},
        {"3C9863", "Intel"},        {"A0C589", "Intel"},
        {"7C7A91", "Intel"},        {"50EB71", "Intel"},
        {"E4A471", "Intel"},        {"34415D", "Intel"},
        {"94659C", "Intel"},        {"001E58", "WistronNeWeb"},
        {"F4CE46", "HP"},           {"308D99", "HP"},
        {"9C8E99", "HP"},           {"3863BB", "HP"},
        {"D89EF3", "Dell"},         {"B083FE", "Dell"},
        {"18DBF2", "Dell"},         {"D481D7", "Dell"},
        {"F8BC12", "Dell"},         {"A4BB6D", "Dell"},
        {"001E68", "Huawei"},       {"48DB50", "Huawei"},
        {"04BD70", "Huawei"},       {"E0247F", "Huawei"},
        {"781DBA", "Xiaomi"},       {"640980", "Xiaomi"},
        {"F8A45F", "Xiaomi"},       {"286C07", "Xiaomi"},
        {"50EC50", "Xiaomi"},       {"3CBD3E", "Xiaomi"},
        {"7802F8", "Xiaomi"},       {"F005B7", "OnePlus"},
        {"94652D", "OnePlus"},      {"C0EEFB", "OnePlus"},
        {"002586", "Microsoft"},    {"7C1E52", "Microsoft"},
        {"BC8385", "Microsoft"},    {"D89C67", "Hon Hai/Foxconn"},
        {"E4956E", "(Locally Administered)"},
    };
    for (const auto& [oui, vendor] : kBuiltin) table_[oui] = vendor;
}

long OuiDb::loadFile(const std::string& path) {
    std::ifstream f(path);
    if (!f) return -1;
    long count = 0;
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;

        if (line.find(',') != std::string::npos &&
            line.find(':') == std::string::npos) {
            // Likely IEEE oui.csv: Registry,Assignment,Org Name,...
            std::istringstream ss(line);
            std::string registry, assignment, org;
            std::getline(ss, registry, ',');
            std::getline(ss, assignment, ',');
            std::getline(ss, org, ',');
            std::string oui = normHex(assignment, 6);
            org = trim(org);
            if (!org.empty() && org.front() == '"' && org.back() == '"')
                org = org.substr(1, org.size() - 2);
            if (oui.size() == 6 && !org.empty()) {
                table_[oui] = org;
                ++count;
            }
        } else {
            // Wireshark "manuf": AA:BB:CC[/36] <tab> Short [<tab> Long]
            std::istringstream ss(line);
            std::string prefix, shortName, longName;
            ss >> prefix >> shortName;
            std::getline(ss, longName);
            longName = trim(longName);
            std::string oui = normHex(prefix, 6);
            const std::string& name = !longName.empty() ? longName : shortName;
            if (oui.size() == 6 && !name.empty()) {
                table_[oui] = name;
                ++count;
            }
        }
    }
    return count;
}

std::string OuiDb::lookup(const std::string& mac) const {
    std::string oui = normHex(mac, 6);
    if (oui.size() < 6) return {};
    auto it = table_.find(oui);
    return it != table_.end() ? it->second : std::string{};
}
