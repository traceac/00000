#include "explorer.h"
#include "decompiler.h"

#include "../../luavm/core/link.h"
#include "../../offsets/offsets.h"

#include "../../../gui/imgui/imgui.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace cheat::explorer {
namespace {

struct Node {
    std::uintptr_t address = 0;
    std::string name;
    std::string cls;
    std::vector<Node> children;
    bool loaded = false;
    bool open = false;
};

struct Hit {
    std::uintptr_t address = 0;
    std::string name;
    std::string cls;
    std::string path;
};

Node g_root;
std::uintptr_t g_dm = 0;
std::uintptr_t g_sel = 0;
std::string g_sel_name;
std::string g_sel_cls;
char g_search[128]{};
int g_filter = 0;
bool g_search_on = false;
std::vector<Hit> g_hits;
std::uintptr_t g_menu_addr = 0;
std::string g_menu_name;
std::string g_menu_cls;
bool g_menu_open = false;

bool ok_ptr(std::uintptr_t p) {
    return p >= 0x10000 && p < 0x7FFFFFFEFFFFull;
}

bool read_rstr(std::uintptr_t addr, std::string& out) {
    out.clear();
    if (!ok_ptr(addr)) return false;
    std::uint64_t len = 0;
    std::uint64_t cap = 0;
    auto& io = luavm::io();
    if (!io.read(addr + 0x10, len) || !io.read(addr + 0x18, cap)) return false;
    if (len == 0 || len > 200) return false;
    std::uintptr_t text = addr;
    if (cap >= 16 || len >= 16) {
        if (!io.read(addr, text) || !ok_ptr(text)) return false;
    }
    out.resize(static_cast<std::size_t>(len));
    if (!io.read_bytes(text, out.data(), out.size())) {
        out.clear();
        return false;
    }
    return true;
}

bool inst_name(std::uintptr_t inst, std::string& out) {
    std::uintptr_t box = 0;
    if (!luavm::io().read(inst + Offsets::Instance::NameContainer, box) || !ok_ptr(box)) return false;
    return read_rstr(box, out);
}

bool class_name(std::uintptr_t inst, std::string& out) {
    std::uintptr_t desc = 0;
    std::uintptr_t name = 0;
    if (!luavm::io().read(inst + Offsets::Instance::ClassDescriptor, desc) || !ok_ptr(desc)) return false;
    if (!luavm::io().read(desc + Offsets::Instance::ClassName, name) || !ok_ptr(name)) return false;
    return read_rstr(name, out);
}

void children(std::uintptr_t parent, std::vector<std::uintptr_t>& out) {
    out.clear();
    std::uintptr_t kids = 0;
    auto& io = luavm::io();
    if (!io.read(parent + Offsets::Instance::ChildrenStart, kids) || !ok_ptr(kids)) return;
    std::uintptr_t start = 0;
    std::uintptr_t finish = 0;
    if (!io.read(kids, start) || !io.read(kids + Offsets::Instance::ChildrenEnd, finish)) return;
    if (!ok_ptr(start) || finish <= start || finish - start > 0x20000) return;
    const std::size_t n = (finish - start) / Offsets::Instance::ChildrenStride;
    out.reserve(n > 512 ? 512 : n);
    for (std::size_t i = 0; i < n && i < 512; ++i) {
        std::uintptr_t inst = 0;
        if (!io.read(start + i * Offsets::Instance::ChildrenStride, inst) || !ok_ptr(inst)) continue;
        out.push_back(inst);
    }
}

bool is_script(const std::string& c) {
    return c == "Script" || c == "LocalScript" || c == "ModuleScript";
}

bool is_part(const std::string& c) {
    if (c.size() >= 4 && c.compare(c.size() - 4, 4, "Part") == 0) return true;
    return c == "UnionOperation" || c == "NegateOperation" || c == "SpawnLocation" || c == "Seat" || c == "VehicleSeat" || c == "TrussPart";
}

bool is_gui(const std::string& c) {
    if (c.find("Gui") != std::string::npos) return true;
    return c == "Frame" || c == "ScrollingFrame" || c == "TextLabel" || c == "TextButton" || c == "TextBox" || c == "ImageLabel" || c == "ImageButton";
}

bool is_value(const std::string& c) {
    return c == "BoolValue" || c == "IntValue" || c == "NumberValue" || c == "StringValue" || c == "ObjectValue" || c == "Vector3Value";
}

bool is_folder(const std::string& c) {
    return c == "Folder" || c == "Configuration" || c == "Model" || c == "Tool" || c == "Accessory";
}

bool pass_filter(const std::string& c) {
    if (g_filter == 1) return is_script(c);
    if (g_filter == 2) return is_part(c);
    if (g_filter == 3) return is_gui(c);
    if (g_filter == 4) return is_value(c);
    if (g_filter == 5) return is_folder(c);
    return true;
}

void load_children(Node& n);

bool show_node(Node& n) {
    if (g_filter == 0) return true;
    if (n.cls == "DataModel" || n.cls == "Workspace" || n.cls == "Players") return true;
    if (pass_filter(n.cls)) return true;
    if (n.cls != "Folder" && n.cls != "Model" && n.cls != "Player" && n.cls != "Tool" && n.cls != "Accessory" && n.cls != "Configuration") return false;
    load_children(n);
    for (Node& c : n.children) {
        if (pass_filter(c.cls)) return true;
        if (c.cls != "Folder" && c.cls != "Model" && c.cls != "Tool" && c.cls != "Accessory") continue;
        load_children(c);
        for (Node& g : c.children)
            if (pass_filter(g.cls)) return true;
    }
    return false;
}

int service_rank(const std::string& c) {
    const char* order[] = {
        "Workspace", "Players", "Lighting", "MaterialService", "ReplicatedFirst", "ReplicatedStorage",
        "ServerStorage", "ServerScriptService", "StarterGui", "StarterPack", "StarterPlayer",
        "Teams", "SoundService", "Chat", "TextChatService",
    };
    for (int i = 0; i < (int)(sizeof(order) / sizeof(order[0])); ++i)
        if (c == order[i]) return i;
    return 1000;
}

bool name_less(const std::string& a, const std::string& b) {
    const std::size_t n = a.size() < b.size() ? a.size() : b.size();
    for (std::size_t i = 0; i < n; ++i) {
        const unsigned char ca = (unsigned char)std::tolower((unsigned char)a[i]);
        const unsigned char cb = (unsigned char)std::tolower((unsigned char)b[i]);
        if (ca != cb) return ca < cb;
    }
    return a.size() < b.size();
}

void sort_children(Node& n) {
    const bool services = n.cls == "DataModel";
    std::sort(n.children.begin(), n.children.end(), [&](const Node& a, const Node& b) {
        if (services) {
            const int ra = service_rank(a.cls);
            const int rb = service_rank(b.cls);
            if (ra != rb) return ra < rb;
        }
        if (a.name != b.name) return name_less(a.name, b.name);
        return a.cls < b.cls;
    });
}

void load_children(Node& n) {
    if (!n.loaded) {
        std::vector<std::uintptr_t> kids;
        children(n.address, kids);
        n.children.clear();
        n.children.reserve(kids.size());
        for (std::uintptr_t addr : kids) {
            Node c;
            c.address = addr;
            inst_name(addr, c.name);
            class_name(addr, c.cls);
            n.children.push_back(std::move(c));
        }
        n.loaded = true;
    }
    sort_children(n);
}

void ensure_root() {
    if (!luavm::open()) {
        g_dm = 0;
        g_root = {};
        return;
    }
    const std::uintptr_t dm = luavm::datamodel();
    if (dm == g_dm && g_root.address) return;
    g_dm = dm;
    g_root = {};
    g_sel = 0;
    g_search_on = false;
    g_hits.clear();
    if (!ok_ptr(dm)) return;
    g_root.address = dm;
    g_root.name = "game";
    g_root.cls = "DataModel";
    g_root.open = true;
}

std::string value_text(std::uintptr_t addr, const std::string& cls) {
    auto& io = luavm::io();
    const std::uintptr_t f = addr + Offsets::Misc::Value;
    char buf[96];
    if (cls == "BoolValue") {
        std::uint8_t v = 0;
        io.read(f, v);
        return v ? "true" : "false";
    }
    if (cls == "IntValue") {
        std::int32_t v = 0;
        io.read(f, v);
        std::snprintf(buf, sizeof(buf), "%d", v);
        return buf;
    }
    if (cls == "NumberValue") {
        double v = 0;
        io.read(f, v);
        std::snprintf(buf, sizeof(buf), "%.6g", v);
        return buf;
    }
    if (cls == "StringValue") {
        std::string s;
        read_rstr(f, s);
        if (s.size() > 40) s.resize(40);
        return "\"" + s + "\"";
    }
    if (cls == "Vector3Value") {
        float v[3]{};
        io.read_bytes(f, v, sizeof(v));
        std::snprintf(buf, sizeof(buf), "%.3g, %.3g, %.3g", v[0], v[1], v[2]);
        return buf;
    }
    if (cls == "ObjectValue") {
        std::uintptr_t obj = 0;
        io.read(f, obj);
        if (!ok_ptr(obj)) return "nil";
        std::string nm;
        std::string c;
        inst_name(obj, nm);
        class_name(obj, c);
        return (nm.empty() ? "?" : nm) + " (" + c + ")";
    }
    return {};
}

void select_node(const Node& n) {
    g_sel = n.address;
    g_sel_name = n.name;
    g_sel_cls = n.cls;
}

void draw_node(Node& n) {
    if (!show_node(n)) return;
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    const bool leaf = n.loaded && n.children.empty();
    if (leaf) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    if (g_sel == n.address) flags |= ImGuiTreeNodeFlags_Selected;
    const std::string label = (n.name.empty() ? "?" : n.name) + " [" + n.cls + "]";
    const bool open = ImGui::TreeNodeEx((void*)(std::intptr_t)n.address, flags, "%s", label.c_str());
    if (ImGui::IsItemClicked()) select_node(n);
    if (is_script_class(n.cls) && ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        select_node(n);
        g_menu_addr = n.address;
        g_menu_name = n.name;
        g_menu_cls = n.cls;
        g_menu_open = true;
    }
    if (open && !leaf) {
        load_children(n);
        const int shown = (int)n.children.size() > 800 ? 800 : (int)n.children.size();
        for (int i = 0; i < shown; ++i) draw_node(n.children[i]);
        if ((int)n.children.size() > shown) ImGui::TextDisabled("... %d more", (int)n.children.size() - shown);
        ImGui::TreePop();
    }
}

void walk_search(std::uintptr_t addr, const std::string& path, const std::string& needle, int depth, int& left) {
    if (left <= 0 || depth > 8 || !ok_ptr(addr)) return;
    std::vector<std::uintptr_t> kids;
    children(addr, kids);
    for (std::uintptr_t c : kids) {
        if (left <= 0) return;
        std::string name;
        std::string cls;
        inst_name(c, name);
        class_name(c, cls);
        std::string low = name;
        for (char& ch : low) ch = (char)std::tolower((unsigned char)ch);
        if (low.find(needle) != std::string::npos && pass_filter(cls)) {
            g_hits.push_back({ c, name, cls, path.empty() ? name : path + "." + name });
            --left;
        }
        walk_search(c, path.empty() ? name : path + "." + name, needle, depth + 1, left);
    }
}

void start_search() {
    g_hits.clear();
    g_search_on = g_search[0] != 0;
    if (!g_search_on || !g_root.address) return;
    std::string needle = g_search;
    for (char& ch : needle) ch = (char)std::tolower((unsigned char)ch);
    int left = 400;
    walk_search(g_root.address, "", needle, 0, left);
    std::sort(g_hits.begin(), g_hits.end(), [](const Hit& a, const Hit& b) { return name_less(a.path, b.path); });
}

std::uintptr_t prim_of(std::uintptr_t inst) {
    std::uintptr_t prim = 0;
    if (!luavm::io().read(inst + Offsets::BasePart::Primitive, prim) || !ok_ptr(prim)) return 0;
    return prim;
}

void prop_vec(const char* label, std::uintptr_t addr) {
    float v[3]{};
    luavm::io().read_bytes(addr, v, sizeof(v));
    if (ImGui::InputFloat3(label, v, "%.3f")) luavm::io().write_bytes(addr, v, sizeof(v));
}

void prop_flag(const char* label, std::uintptr_t prim, std::uint8_t mask) {
    std::uint8_t bits = 0;
    luavm::io().read(prim + Offsets::Primitive::Flags, bits);
    bool on = (bits & mask) != 0;
    if (ImGui::Checkbox(label, &on)) {
        bits = on ? (std::uint8_t)(bits | mask) : (std::uint8_t)(bits & ~mask);
        luavm::io().write_bytes(prim + Offsets::Primitive::Flags, &bits, 1);
    }
}

void draw_props() {
    if (!g_sel) {
        ImGui::TextDisabled("Select an instance");
        return;
    }
    std::string name;
    std::string cls;
    if (!class_name(g_sel, cls)) {
        ImGui::TextDisabled("Instance gone");
        g_sel = 0;
        return;
    }
    inst_name(g_sel, name);
    g_sel_name = name;
    g_sel_cls = cls;
    std::uintptr_t parent = 0;
    luavm::io().read(g_sel + Offsets::Instance::Parent, parent);
    std::string parent_name = "-";
    if (ok_ptr(parent)) inst_name(parent, parent_name);
    std::vector<std::uintptr_t> kids;
    children(g_sel, kids);
    ImGui::Text("Name");
    ImGui::SameLine();
    ImGui::TextUnformatted(name.empty() ? "?" : name.c_str());
    ImGui::Text("Class");
    ImGui::SameLine();
    ImGui::TextUnformatted(cls.c_str());
    ImGui::Text("Parent");
    ImGui::SameLine();
    ImGui::TextUnformatted(parent_name.c_str());
    ImGui::Text("Address");
    ImGui::SameLine();
    ImGui::Text("0x%llX", (unsigned long long)g_sel);
    ImGui::Text("Children");
    ImGui::SameLine();
    ImGui::Text("%d", (int)kids.size());
    if (is_value(cls)) {
        ImGui::Separator();
        ImGui::Text("Value");
        ImGui::SameLine();
        ImGui::TextUnformatted(value_text(g_sel, cls).c_str());
    }
    if (!is_part(cls)) return;
    const std::uintptr_t prim = prim_of(g_sel);
    if (!prim) return;
    ImGui::Separator();
    prop_vec("Position", prim + Offsets::Primitive::Position);
    prop_vec("Size", prim + Offsets::Primitive::Size);
    float t = 0.f;
    luavm::io().read(g_sel + Offsets::BasePart::Transparency, t);
    if (ImGui::SliderFloat("Transparency", &t, 0.f, 1.f)) luavm::io().write_bytes(g_sel + Offsets::BasePart::Transparency, &t, sizeof(t));
    prop_flag("Anchored", prim, (std::uint8_t)Offsets::PrimitiveFlags::Anchored);
    prop_flag("CanCollide", prim, (std::uint8_t)Offsets::PrimitiveFlags::CanCollide);
    if (cls == "MeshPart") {
        std::string id;
        read_rstr(g_sel + Offsets::MeshPart::MeshId, id);
        ImGui::TextWrapped("MeshId: %s", id.c_str());
    }
}

}

void draw() {
    ensure_root();
    ImGui::SetNextWindowSize(ImVec2(720.f, 480.f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Explorer")) {
    const char* filters[] = { "All", "Scripts", "Parts", "GUI", "Values", "Folders" };
    ImGui::SetNextItemWidth(220.f);
    ImGui::InputText("Search", g_search, sizeof(g_search));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.f);
    ImGui::Combo("Filter", &g_filter, filters, 6);
    static int seen_filter = -1;
    static std::string seen_search;
    if (seen_filter != g_filter || seen_search != g_search) {
        seen_filter = g_filter;
        seen_search = g_search;
        if (g_search[0]) start_search();
        else {
            g_search_on = false;
            g_hits.clear();
        }
    }
    const float h = ImGui::GetContentRegionAvail().y;
    ImGui::BeginChild("##ex_tree", ImVec2(ImGui::GetContentRegionAvail().x * 0.55f, h), true);
    if (!g_root.address) ImGui::TextDisabled("not attached");
    else if (g_search_on) {
        if (g_hits.empty()) ImGui::TextDisabled("no matches");
        for (int i = 0; i < (int)g_hits.size(); ++i) {
            const Hit& hit = g_hits[i];
            const std::string label = (hit.name.empty() ? "?" : hit.name) + " [" + hit.cls + "]";
        if (ImGui::Selectable((label + "##" + std::to_string(i)).c_str(), g_sel == hit.address)) {
                g_sel = hit.address;
                g_sel_name = hit.name;
                g_sel_cls = hit.cls;
            }
            if (is_script_class(hit.cls) && ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                g_sel = hit.address;
                g_sel_name = hit.name;
                g_sel_cls = hit.cls;
                g_menu_addr = hit.address;
                g_menu_name = hit.name;
                g_menu_cls = hit.cls;
                g_menu_open = true;
            }
        }
    } else {
        load_children(g_root);
        for (Node& c : g_root.children) draw_node(c);
    }
    if (g_menu_open) {
        ImGui::OpenPopup("##script_menu");
        g_menu_open = false;
    }
    if (ImGui::BeginPopup("##script_menu")) {
        if (ImGui::MenuItem("decompile")) decompile_script(g_menu_addr, g_menu_name, g_menu_cls);
        ImGui::EndPopup();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##ex_props", ImVec2(0.f, h), true);
    draw_props();
    ImGui::EndChild();
    }
    ImGui::End();
    draw_decomp_windows();
}

std::vector<std::string> split_path(const std::string& path) {
    std::string s = path;
    while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\n' || s.back() == '\t')) s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    s.erase(0, i);
    std::vector<std::string> parts;
    if (s.empty() || s == "game" || s == "Game") return parts;
    if (s.size() >= 5 && (s.compare(0, 5, "game.") == 0 || s.compare(0, 5, "Game.") == 0)) s.erase(0, 5);
    std::string cur;
    for (char c : s) {
        if (c == '.') {
            parts.push_back(cur);
            cur.clear();
        } else cur.push_back(c);
    }
    if (!cur.empty()) parts.push_back(cur);
    return parts;
}

bool datamodel(std::uintptr_t& dm, std::string& err) {
    if (!luavm::open()) { err = "not attached"; return false; }
    dm = luavm::datamodel();
    if (!ok_ptr(dm)) { err = "no game"; return false; }
    return true;
}

bool resolve_path(const std::string& path, Inst& out, std::string& err) {
    std::uintptr_t dm = 0;
    if (!datamodel(dm, err)) return false;
    out.address = dm;
    out.name = "game";
    out.cls = "DataModel";
    out.path = "game";
    for (const std::string& part : split_path(path)) {
        if (part.empty()) { err = "empty path part"; return false; }
        std::vector<std::uintptr_t> kids;
        children(out.address, kids);
        int n = 0;
        Inst hit;
        for (std::uintptr_t a : kids) {
            std::string name;
            inst_name(a, name);
            if (name != part) continue;
            ++n;
            hit.address = a;
            hit.name = name;
            class_name(a, hit.cls);
            hit.path = out.path + "." + name;
        }
        if (n == 0) { err = "missing " + part + " under " + out.path; return false; }
        if (n != 1) { err = "ambiguous " + part + " under " + out.path; return false; }
        out = hit;
    }
    return true;
}

bool list_children(const std::string& path, std::vector<Inst>& out, std::string& err) {
    Inst parent;
    if (!resolve_path(path, parent, err)) return false;
    std::vector<std::uintptr_t> kids;
    children(parent.address, kids);
    out.clear();
    out.reserve(kids.size());
    for (std::uintptr_t a : kids) {
        Inst c;
        c.address = a;
        inst_name(a, c.name);
        class_name(a, c.cls);
        c.path = parent.path + "." + c.name;
        out.push_back(std::move(c));
    }
    return true;
}

void walk_find(std::uintptr_t addr, const std::string& path, const std::string& needle, const std::string& cls, int depth, int& left, std::vector<Inst>& out) {
    if (left <= 0 || depth > 8) return;
    std::vector<std::uintptr_t> kids;
    children(addr, kids);
    for (std::uintptr_t c : kids) {
        if (left <= 0) return;
        Inst hit;
        hit.address = c;
        inst_name(c, hit.name);
        class_name(c, hit.cls);
        hit.path = path.empty() ? hit.name : path + "." + hit.name;
        std::string low = hit.name;
        for (char& ch : low) ch = (char)std::tolower((unsigned char)ch);
        const bool name_ok = needle.empty() || low.find(needle) != std::string::npos;
        const bool cls_ok = cls.empty() || hit.cls == cls;
        if (name_ok && cls_ok) {
            out.push_back(hit);
            --left;
        }
        walk_find(c, hit.path, needle, cls, depth + 1, left, out);
    }
}

bool find_inst(const std::string& name, const std::string& cls, int limit, std::vector<Inst>& out, std::string& err) {
    if (name.empty() && cls.empty()) { err = "need name or class"; return false; }
    std::uintptr_t dm = 0;
    if (!datamodel(dm, err)) return false;
    if (limit < 1) limit = 1;
    if (limit > 80) limit = 80;
    std::string needle = name;
    for (char& ch : needle) ch = (char)std::tolower((unsigned char)ch);
    int left = limit;
    out.clear();
    walk_find(dm, "game", needle, cls, 0, left, out);
    return true;
}

}
