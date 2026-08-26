#include <gtk/gtk.h>
#include <sys/utsname.h>

#include <filesystem>
#include <cstdio>
#include <array>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct Card {
    std::string name, model, vendor, driver, status, memory_total, memory_used;
};

std::string read_file(const fs::path& path) {
    if (!fs::is_regular_file(path)) return "";
    std::ifstream file(path);
    std::string value;
    std::getline(file, value);
    return value;
}

std::string vendor_name(const std::string& id) {
    if (id == "0x1002") return "AMD";
    if (id == "0x10de") return "NVIDIA";
    if (id == "0x8086") return "Intel";
    return id.empty() ? "Unknown" : id;
}

std::string command_output(const char* command) {
    std::array<char, 256> buffer{};
    std::string output;
    FILE* pipe = popen(command, "r");
    if (!pipe) return output;
    while (fgets(buffer.data(), buffer.size(), pipe)) output += buffer.data();
    pclose(pipe);
    while (!output.empty() && (output.back() == '\n' || output.back() == '\r')) output.pop_back();
    return output;
}

std::string pretty_bytes(const std::string& raw) {
    if (raw.empty()) return "Not exposed";
    try {
        double value = std::stod(raw);
        const char* units[] = {"B", "KiB", "MiB", "GiB"};
        int unit = 0;
        while (value >= 1024 && unit < 3) { value /= 1024; ++unit; }
        std::ostringstream result;
        result.setf(std::ios::fixed);
        result.precision(unit ? 1 : 0);
        result << value << ' ' << units[unit];
        return result.str();
    } catch (...) { return "Not exposed"; }
}

std::vector<Card> find_cards() {
    std::vector<Card> cards;
    const fs::path drm_root = "/sys/class/drm";
    if (!fs::exists(drm_root)) return cards;
    for (const auto& entry : fs::directory_iterator(drm_root)) {
        const std::string name = entry.path().filename().string();
        if (name.size() != 5 || name.rfind("card", 0) != 0 || name[4] < '0' || name[4] > '9') continue;
        const fs::path device = entry.path() / "device";
        Card card;
        card.name = name;
        card.vendor = vendor_name(read_file(device / "vendor"));
        card.model = card.vendor + " graphics";
        card.driver = fs::exists(device / "driver") ? fs::read_symlink(device / "driver").filename().string() : "Unknown";
        card.status = read_file(entry.path() / "status");
        card.memory_total = pretty_bytes(read_file(device / "mem_info_vram_total"));
        card.memory_used = pretty_bytes(read_file(device / "mem_info_vram_used"));
        if (card.vendor == "NVIDIA") {
            std::istringstream telemetry(command_output("nvidia-smi --query-gpu=name,memory.total,memory.used --format=csv,noheader,nounits 2>/dev/null"));
            std::string line;
            if (std::getline(telemetry, line)) {
                std::istringstream fields(line);
                std::getline(fields, card.model, ',');
                std::string total, used;
                std::getline(fields, total, ',');
                std::getline(fields, used, ',');
                if (!total.empty()) card.memory_total = total + " MiB";
                if (!used.empty()) card.memory_used = used + " MiB";
            }
        }
        if (card.status.empty()) card.status = "online";
        cards.push_back(card);
    }
    return cards;
}

GtkWidget* label(const char* text, const char* style = nullptr) {
    GtkWidget* widget = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(widget), 0);
    if (style) gtk_widget_add_css_class(widget, style);
    return widget;
}

GtkWidget* metric(const char* title, const char* value, const char* detail) {
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    gtk_widget_add_css_class(box, "metric");
    gtk_box_append(GTK_BOX(box), label(title, "metric-title"));
    gtk_box_append(GTK_BOX(box), label(value, "metric-value"));
    gtk_box_append(GTK_BOX(box), label(detail, "muted"));
    return box;
}

void clear_children(GtkWidget* widget) {
    GtkWidget* child = gtk_widget_get_first_child(widget);
    while (child) {
        GtkWidget* next = gtk_widget_get_next_sibling(child);
        gtk_box_remove(GTK_BOX(widget), child);
        child = next;
    }
}

void refresh(GtkButton*, gpointer user_data) {
    GtkWidget* window = GTK_WIDGET(user_data);
    GtkWidget* content = GTK_WIDGET(g_object_get_data(G_OBJECT(window), "cards"));
    GtkWidget* count = GTK_WIDGET(g_object_get_data(G_OBJECT(window), "count"));
    const auto cards = find_cards();
    const std::string count_text = std::to_string(cards.size()) + (cards.size() == 1 ? " adapter" : " adapters");
    gtk_label_set_text(GTK_LABEL(count), count_text.c_str());
    clear_children(content);
    if (cards.empty()) {
        gtk_box_append(GTK_BOX(content), label("No DRM graphics adapters found.", "muted"));
    }
    for (const auto& card : cards) {
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 18);
        gtk_widget_add_css_class(row, "gpu-row");
        GtkWidget* title = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
        gtk_widget_set_hexpand(title, TRUE);
        gtk_box_append(GTK_BOX(title), label(card.model.c_str(), "gpu-name"));
        gtk_box_append(GTK_BOX(title), label((card.name + "  ·  " + card.driver + " driver").c_str(), "muted"));
        gtk_box_append(GTK_BOX(row), title);
        gtk_box_append(GTK_BOX(row), label(("VRAM used\n" + card.memory_used).c_str(), "gpu-data"));
        gtk_box_append(GTK_BOX(row), label(("VRAM capacity\n" + card.memory_total).c_str(), "gpu-data"));
        gtk_box_append(GTK_BOX(row), label(("Status\n" + (card.status.empty() ? "unknown" : card.status)).c_str(), "gpu-data"));
        gtk_box_append(GTK_BOX(content), row);
    }
}

gboolean timed_refresh(gpointer data) {
    refresh(nullptr, data);
    return G_SOURCE_CONTINUE;
}

void activate(GtkApplication* application, gpointer) {
    GtkWidget* window = gtk_application_window_new(application);
    gtk_window_set_title(GTK_WINDOW(window), "GPU Viewer");
    gtk_window_set_default_size(GTK_WINDOW(window), 900, 590);
    gtk_window_set_resizable(GTK_WINDOW(window), TRUE);

    GtkWidget* outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(outer, "window-root");
    gtk_window_set_child(GTK_WINDOW(window), outer);
    GtkWidget* header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(header, "header");
    gtk_box_append(GTK_BOX(header), label("▦  GPU VIEWER", "brand"));
    GtkWidget* refresh_button = gtk_button_new_with_label("Refresh");
    gtk_widget_set_halign(refresh_button, GTK_ALIGN_END);
    gtk_widget_set_hexpand(refresh_button, TRUE);
    gtk_box_append(GTK_BOX(header), refresh_button);
    gtk_box_append(GTK_BOX(outer), header);

    GtkWidget* intro = gtk_box_new(GTK_ORIENTATION_VERTICAL, 7);
    gtk_widget_add_css_class(intro, "intro");
    gtk_box_append(GTK_BOX(intro), label("SYSTEM OBSERVABILITY / LINUX", "eyebrow"));
    gtk_box_append(GTK_BOX(intro), label("Graphics at a glance.", "headline"));
    gtk_box_append(GTK_BOX(intro), label("A quiet, local readout of the hardware doing the heavy lifting.", "lede"));
    gtk_box_append(GTK_BOX(outer), intro);

    GtkWidget* metrics = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(metrics, "metrics");
    GtkWidget* adapter_metric = metric("ADAPTERS", "scanning", "detected via DRM");
    GtkWidget* count = gtk_widget_get_next_sibling(gtk_widget_get_first_child(adapter_metric));
    gtk_box_append(GTK_BOX(metrics), adapter_metric);
    gtk_box_append(GTK_BOX(metrics), metric("SOURCE", "/sys/class/drm", "local kernel interface"));
    gtk_box_append(GTK_BOX(metrics), metric("REFRESH", "5 seconds", "automatic polling"));
    gtk_box_append(GTK_BOX(outer), metrics);

    GtkWidget* section = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_add_css_class(section, "section");
    gtk_box_append(GTK_BOX(section), label("Detected hardware", "section-title"));
    GtkWidget* cards = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_box_append(GTK_BOX(section), cards);
    gtk_box_append(GTK_BOX(outer), section);
    g_object_set_data(G_OBJECT(window), "cards", cards);
    g_object_set_data(G_OBJECT(window), "count", count);
    g_signal_connect(refresh_button, "clicked", G_CALLBACK(refresh), window);
    g_timeout_add_seconds(5, timed_refresh, window);
    refresh(nullptr, window);
    gtk_window_present(GTK_WINDOW(window));
}

int main(int argc, char** argv) {
    GtkApplication* application = gtk_application_new("local.gpu.viewer", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(application, "activate", G_CALLBACK(activate), nullptr);
    const int status = g_application_run(G_APPLICATION(application), argc, argv);
    g_object_unref(application);
    return status;
}