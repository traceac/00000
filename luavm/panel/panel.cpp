#include "panel.h"
#include "editor.h"
#include "output.h"
#include "../core/vm.h"
#include "../game/remote-spy/remote_spy.h"
#include "../mcp/mcp.h"
#include "../../ui/imgui_ui.h"

#include "../../../gui/imgui/imgui.h"

#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>

namespace cheat::luavm::panel {
namespace {
bool show_output = true;
Output output;
std::mutex g_ed_mu;
std::string g_pending;
std::string g_mirror;
bool g_pending_on = false;
std::atomic<bool> g_focus{ false };

std::wstring scripts_dir() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir(exe);
    dir.resize(dir.find_last_of(L"\\/") + 1);
    dir += L"scripts";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

void save(const char* file, const std::string& text) {
    std::string name;
    for (const char* c = file; *c; ++c)
        if (!std::strchr("\\/:*?\"<>|", *c)) name.push_back(*c);
    if (name.empty()) name = "script";
    if (name.find('.') == std::string::npos) name += ".lua";
    const int n = MultiByteToWideChar(CP_UTF8, 0, name.c_str(), -1, nullptr, 0);
    std::wstring wide(n > 0 ? (std::size_t)n - 1 : 0, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, name.c_str(), -1, wide.data(), n);
    std::ofstream out(scripts_dir() + L"\\" + wide, std::ios::binary);
    if (!out.write(text.data(), (std::streamsize)text.size())) {
        log(Level::err, "save failed: " + name);
        return;
    }
    log(Level::out, "saved scripts\\" + name);
}

void editor_tab(Editor& editor, char* file, std::size_t file_size) {
    {
        std::string pending;
        bool has = false;
        {
            std::lock_guard<std::mutex> lock(g_ed_mu);
            if (g_pending_on) {
                pending = std::move(g_pending);
                g_pending_on = false;
                has = true;
            }
        }
        if (has) editor.set(pending);
    }
    bool mcp_on = mcp::enabled();
    if (ImGui::Checkbox("mcp", &mcp_on)) mcp::set_enabled(mcp_on);
    ImGui::SameLine();
    const std::string mcp_st = mcp::status();
    ImGui::TextUnformatted(mcp_st.c_str());
    if (ImGui::Button("execute")) run(editor.text());
    ImGui::SameLine();
    if (ImGui::Button("open")) ShellExecuteW(nullptr, L"open", scripts_dir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    ImGui::SameLine();
    if (ImGui::Button("clear")) editor.clear();
    ImGui::SameLine();
    if (ImGui::Button("save")) save(file, editor.text());
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150.f);
    ImGui::InputText("##file", file, file_size);
    ImGui::SameLine();
    ImGui::Checkbox("output window", &show_output);
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    editor.draw("##editor", avail.x, std::max(120.f, avail.y));
    {
        std::lock_guard<std::mutex> lock(g_ed_mu);
        if (!g_pending_on) g_mirror = editor.text();
    }
    ui::typing = editor.active() || ImGui::GetIO().WantTextInput;
}

void active_tab() {
    const std::vector<ScriptInfo> list = scripts();
    ImGui::Text("running: %d", (int)list.size());
    ImGui::SameLine();
    ImGui::BeginDisabled(list.empty());
    if (ImGui::Button("unhook all")) kill_all();
    ImGui::EndDisabled();
    if (!ImGui::BeginTable("##active", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) return;
    ImGui::TableSetupColumn("id", ImGuiTableColumnFlags_WidthFixed, 28.f);
    ImGui::TableSetupColumn("script", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("time", ImGuiTableColumnFlags_WidthFixed, 52.f);
    ImGui::TableSetupColumn("##unhook", ImGuiTableColumnFlags_WidthFixed, 64.f);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();
    for (const ScriptInfo& s : list) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::Text("%d", s.id);
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(s.name.c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%us", s.seconds);
        ImGui::TableNextColumn();
        ImGui::PushID(s.id);
        ImGui::BeginDisabled(s.stopping);
        if (ImGui::SmallButton(s.stopping ? "..." : "unhook")) kill(s.id);
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    ImGui::EndTable();
}
} // namespace

void set_source(const std::string& text) {
    std::lock_guard<std::mutex> lock(g_ed_mu);
    g_pending = text;
    g_pending_on = true;
    g_focus.store(true);
}

std::string source() {
    std::lock_guard<std::mutex> lock(g_ed_mu);
    if (g_pending_on) return g_pending;
    return g_mirror;
}

void reveal() { g_focus.store(true); }

bool take_focus() { return g_focus.exchange(false); }

void draw() {
    static Editor editor;
    static char file[64] = "script.lua";
    if (!ImGui::BeginTabBar("##luavm")) return;
    if (ImGui::BeginTabItem("editor")) {
        editor_tab(editor, file, sizeof(file));
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("active scripts")) {
        active_tab();
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("remotes")) {
        if (ImGui::Button("copy")) ImGui::SetClipboardText(game::spy::text().c_str());
        ImGui::SameLine();
        if (ImGui::Button("clear")) game::spy::clear();
        const std::string body = game::spy::text();
        ImGui::BeginChild("##remotes", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);
        ImGui::TextUnformatted(body.c_str());
        ImGui::EndChild();
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
}

void output_window(float x, float y) {
    if (!show_output) return;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(std::clamp(x, 0.f, std::max(0.f, screen.x - 660.f)), std::clamp(y, 0.f, std::max(0.f, screen.y - 280.f))), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(640.f, 260.f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("lua output", &show_output)) {
        if (ImGui::Button("copy")) output.copy();
        ImGui::SameLine();
        if (ImGui::Button("clear all")) output.clear();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        output.draw("##log", avail.x, avail.y);
    }
    ImGui::End();
}
} // namespace cheat::luavm::panel
