#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

std::string read_file(const fs::path& path) {
    if (!fs::is_regular_file(path)) return "";
    std::ifstream file(path);
    std::string value;
    std::getline(file, value);
    return value;
}

std::string command_output(const std::string& command) {
    std::array<char, 256> buffer{};
    std::string output;
    FILE* pipe = popen(command.c_str(), "r");
    if (!pipe) return output;
    while (fgets(buffer.data(), buffer.size(), pipe)) output += buffer.data();
    pclose(pipe);
    while (!output.empty() && (output.back() == '\n' || output.back() == '\r')) output.pop_back();
    return output;
}

std::string escape_json(const std::string& value) {
    std::string escaped;
    for (char character : value) {
        if (character == '"' || character == '\\') escaped += '\\';
        escaped += character;
    }
    return escaped;
}

std::string pretty_bytes(const std::string& raw) {
    if (raw.empty()) return "";
    try {
        double value = std::stod(raw);
        const char* units[] = {"B", "KiB", "MiB", "GiB"};
        int unit = 0;
        while (value >= 1024 && unit < 3) { value /= 1024; ++unit; }
        std::ostringstream result;
        if (unit == 0) result << static_cast<long long>(value) << ' ' << units[unit];
        else result << std::fixed << std::setprecision(1) << value << ' ' << units[unit];
        return result.str();
    } catch (...) { return ""; }
}

std::string vendor_name(const std::string& id) {
    if (id == "0x1002") return "AMD";
    if (id == "0x10de") return "NVIDIA";
    if (id == "0x8086") return "Intel";
    if (id == "0x1ae0") return "Google";
    return id.empty() ? "Unknown" : id;
}

struct Card {
    std::string name, vendor, driver, status, memory_total, memory_used, pci_name;
    int memory_percent = -1;
};

std::vector<Card> find_cards() {
    std::vector<Card> cards;
    const fs::path drm_root = "/sys/class/drm";
    if (!fs::exists(drm_root)) return cards;
    for (const auto& entry : fs::directory_iterator(drm_root)) {
        const std::string card_name = entry.path().filename().string();
        if (card_name.size() != 5 || card_name.rfind("card", 0) != 0 || card_name[4] < '0' || card_name[4] > '9') continue;
        const fs::path device = entry.path() / "device";
        Card card;
        card.name = card_name;
        card.vendor = vendor_name(read_file(device / "vendor"));
        card.driver = fs::exists(device / "driver") ? fs::read_symlink(device / "driver").filename().string() : "Unknown";
        card.status = read_file(entry.path() / "status");
        card.memory_total = pretty_bytes(read_file(device / "mem_info_vram_total"));
        card.memory_used = pretty_bytes(read_file(device / "mem_info_vram_used"));
        const std::string total = read_file(device / "mem_info_vram_total");
        const std::string used = read_file(device / "mem_info_vram_used");
        if (!total.empty() && !used.empty()) {
            try { card.memory_percent = std::stoi(used) * 100 / std::stoi(total); } catch (...) {}
        }
        card.pci_name = command_output("lspci -s $(sed -n 's/^PCI_SLOT_NAME=//p' \"" + (device / "uevent").string() + "\" | head -1) 2>/dev/null | cut -d: -f3-");
        if (card.pci_name.empty()) card.pci_name = "DRM device";
        cards.push_back(card);
    }
    std::sort(cards.begin(), cards.end(), [](const Card& left, const Card& right) { return left.name < right.name; });
    return cards;
}

std::string snapshot() {
    const auto cards = find_cards();
    struct utsname system{};
    uname(&system);
    std::istringstream load_stream(read_file("/proc/loadavg"));
    std::string load_one, load_five, load_fifteen;
    load_stream >> load_one >> load_five >> load_fifteen;
    std::ostringstream json;
    json << "{\"updated\":\"now\",\"hostname\":\"" << escape_json(system.nodename)
         << "\",\"kernel\":\"" << escape_json(system.release) << "\",\"cardCount\":" << cards.size()
         << ",\"load\":[\"" << load_one << "\",\"" << load_five << "\",\"" << load_fifteen << "\"],\"cards\":[";
    for (size_t index = 0; index < cards.size(); ++index) {
        const auto& card = cards[index];
        if (index) json << ',';
        json << "{\"name\":\"" << escape_json(card.name) << "\",\"vendor\":\"" << escape_json(card.vendor)
             << "\",\"driver\":\"" << escape_json(card.driver) << "\",\"status\":\"" << escape_json(card.status)
             << "\",\"memoryTotal\":\"" << escape_json(card.memory_total) << "\",\"memoryUsed\":\"" << escape_json(card.memory_used)
             << "\",\"memoryPercent\":" << card.memory_percent << ",\"pci\":{\"name\":\"" << escape_json(card.pci_name) << "\"}}";
    }
    return json.str() + "]}";
}

void serve(int client, const fs::path& root) {
    char buffer[4096]{};
    const ssize_t length = recv(client, buffer, sizeof(buffer) - 1, 0);
    if (length <= 0) return;
    const std::string request(buffer, length);
    if (request.rfind("GET ", 0) != 0) {
        const std::string response = "HTTP/1.1 405 Method Not Allowed\r\nConnection: close\r\n\r\n";
        send(client, response.data(), response.size(), 0);
        return;
    }
    const bool api = request.rfind("GET /api/gpus ", 0) == 0;
    const std::string requested_path = request.substr(4, request.find(' ', 4) - 4);
    const std::string path = api ? "" : (requested_path == "/" ? "index.html" : requested_path.substr(1));
    std::string body;
    std::string content_type = "text/html; charset=utf-8";
    if (api) { body = snapshot(); content_type = "application/json"; }
    else {
        const fs::path file_path = root / path;
        if (fs::is_regular_file(file_path)) {
            std::ifstream file(file_path, std::ios::binary);
            body.assign(std::istreambuf_iterator<char>(file), {});
        }
        if (path.ends_with(".css")) content_type = "text/css";
        if (path.ends_with(".js")) content_type = "application/javascript";
    }
    const std::string status = body.empty() ? "404 Not Found" : "200 OK";
    std::ostringstream response;
    response << "HTTP/1.1 " << status << "\r\nContent-Type: " << content_type << "\r\nContent-Length: " << body.size() << "\r\nConnection: close\r\n\r\n" << body;
    const std::string raw_response = response.str();
    send(client, raw_response.data(), raw_response.size(), 0);
}

int main(int argc, char** argv) {
    const int port = argc > 1 ? std::atoi(argv[1]) : 8765;
    const fs::path root = fs::path(argv[0]).parent_path() / "static";
    const int server = socket(AF_INET, SOCK_STREAM, 0);
    int reuse = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<uint16_t>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(server, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0 || listen(server, 8) < 0) return 1;
    std::cout << "GPU Viewer running at http://127.0.0.1:" << port << '\n';
    while (true) {
        const int client = accept(server, nullptr, nullptr);
        if (client >= 0) { serve(client, root); close(client); }
    }
}