#include "console.h"
#include "../aim/raycast/raycast_hook.h"
#include "../offsets/offsets.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <iomanip>
#include <string>
#include <vector>
#include <windows.h>

namespace cheat::console {
void initialize() {
    if (GetConsoleWindow() == nullptr) AllocConsole();
    FILE* stream = nullptr;
    freopen_s(&stream, "CONOUT$", "w", stdout);
    freopen_s(&stream, "CONOUT$", "w", stderr);
    SetConsoleTitleW(L"Player cache");
}

void shutdown() {
    FreeConsole();
}

void print_offsets_diagnostics() {
    std::cout << "[offsets] header: cheat/offsets/offsets.h\n";
    std::cout << std::hex << std::showbase;
    std::cout << "[offsets] ClientVersion: " << Offsets::ClientVersion << "\n";
    std::cout << "[offsets] FakeDataModel::Pointer: " << Offsets::FakeDataModel::Pointer << "\n";
    std::cout << "[offsets] FakeDataModel::RealDataModel: " << Offsets::FakeDataModel::RealDataModel << "\n";
    std::cout << "[offsets] DataModel::GameLoaded: " << Offsets::DataModel::GameLoaded << "\n";
    std::cout << "[offsets] DataModel::Workspace: " << Offsets::DataModel::Workspace << "\n";
    std::cout << "[offsets] DataModel::ToRenderView1/2/3: " << Offsets::DataModel::ToRenderView1 << "/"
              << Offsets::DataModel::ToRenderView2 << "/" << Offsets::DataModel::ToRenderView3 << "\n";
    std::cout << "[offsets] RenderJob::FakeDataModel: " << Offsets::RenderJob::FakeDataModel << "\n";
    std::cout << "[offsets] RenderJob::RealDataModel: " << Offsets::RenderJob::RealDataModel << "\n";
    std::cout << "[offsets] RenderJob::RenderView: " << Offsets::RenderJob::RenderView << "\n";
    std::cout << "[offsets] RenderView::VisualEngine: " << Offsets::RenderView::VisualEngine << "\n";
    std::cout << "[offsets] VisualEngine::ViewMatrix: " << Offsets::VisualEngine::ViewMatrix << "\n";
    std::cout << "[offsets] Players::LocalPlayer: " << Offsets::Players::LocalPlayer << "\n";
    std::cout << "[offsets] Player::Character/DisplayName/UserId: " << Offsets::Player::Character << "/"
              << Offsets::Player::DisplayName << "/" << Offsets::Player::UserId << "\n";
    std::cout << "[offsets] Humanoid::Health/MaxHealth/DisplayName: " << Offsets::Humanoid::Health << "/"
              << Offsets::Humanoid::MaxHealth << "/" << Offsets::Humanoid::DisplayName << "\n";
    std::cout << std::dec << std::noshowbase;
    std::cout << "[offsets] compile-time probe complete\n\n";
}

void print_runtime_status(const std::string& provider_status) {
    std::cout << "[runtime] provider: GameDataProvider\n";
    std::cout << "[runtime] status: " << provider_status << "\n\n";
}

void print_snapshot(const cache::Snapshot& snapshot) {
    std::vector<std::uint64_t> ids;
    ids.reserve(snapshot.players.size());
    for (const auto& player : snapshot.players) ids.push_back(player.instance);
    std::sort(ids.begin(), ids.end());
    std::string roster;
    for (std::uint64_t id : ids) roster += std::to_string(id) + ";";
    const char* hook = raycast::status();
    static std::string shown_roster;
    static std::string shown_hook;
    if (roster == shown_roster && shown_hook == hook) return;
    shown_roster = roster;
    shown_hook = hook;
    std::system("cls");
    print_offsets_diagnostics();
    print_runtime_status(snapshot.status.empty() ? "empty" : snapshot.status);
    std::cout << "[raycast] " << hook << "\n\n";
    auto hp = [](const cache::Player& player) { return player.max_health > 0.f ? "resolved" : "no"; };
    std::cout << "Local player: " << (snapshot.local_player.username.empty() ? "<not available>" : snapshot.local_player.username)
              << " | display: " << (snapshot.local_player.display_name.empty() ? "<not available>" : snapshot.local_player.display_name)
              << " | health: " << hp(snapshot.local_player) << "\n\n";
    std::cout << "Players: " << snapshot.players.size() << "\n";
    for (const auto& player : snapshot.players) {
        std::cout << "- " << player.username << " | " << player.display_name << " | health: " << hp(player) << '\n';
    }
    std::cout.flush();
}
} // namespace cheat::console
