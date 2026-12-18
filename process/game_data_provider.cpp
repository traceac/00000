#include "game_data_provider.h"
#include "../offsets/offsets.h"

#include <algorithm>
#include <cstring>

namespace cheat::process {
namespace {
constexpr const wchar_t* kClientProcess = L"RobloxPlayerBeta.exe";
constexpr const wchar_t* kClientModule = L"RobloxPlayerBeta.exe";

bool plausible(std::uintptr_t address) {
    return address >= 0x10000 && address < 0x00007FFFFFFFFFFF;
}

bool limb(const std::string& n) {
    return n == "Head" || n == "UpperTorso" || n == "LowerTorso" || n == "Torso" ||
        n == "LeftHand" || n == "RightHand" || n == "LeftFoot" || n == "RightFoot" ||
        n == "Left Arm" || n == "Right Arm" || n == "Left Leg" || n == "Right Leg" ||
        n == "LeftArm" || n == "RightArm" || n == "LeftLeg" || n == "RightLeg" ||
        n == "LeftUpperArm" || n == "RightUpperArm" || n == "LeftLowerArm" || n == "RightLowerArm" ||
        n == "LeftUpperLeg" || n == "RightUpperLeg" || n == "LeftLowerLeg" || n == "RightLowerLeg" ||
        n == "pfLimbs1" || n == "pfLimbs2" || n == "pfLimbs3" || n == "pfLimbs4" || n == "pfLimbs5" ||
        n.rfind("pfLimb", 0) == 0;
}

struct Size3 {
    float x, y, z;
};
}

GameDataProvider::GameDataProvider() {
    if (!reader_.attach(kClientProcess)) {
        status_ = "RobloxPlayerBeta.exe not found or PROCESS_VM_READ denied";
        return;
    }
    module_base_ = reader_.module_base(kClientModule);
    if (!module_base_) {
        status_ = "Roblox process attached, module base not found";
        return;
    }
    status_ = "attached; waiting for FakeDataModel";
}

GameDataProvider::~GameDataProvider() = default;

bool GameDataProvider::valid(std::uintptr_t address) const { return plausible(address); }

bool GameDataProvider::read_roblox_string(std::uintptr_t string_object, std::string& output) {
    output.clear();
    if (!valid(string_object)) return false;
    std::uint64_t length = 0;
    std::uint64_t capacity = 0;
    if (!reader_.read(string_object + 0x10, length) || !reader_.read(string_object + 0x18, capacity)) return false;
    if (length == 0 || length > 2048) return false;
    std::uintptr_t text = string_object;
    if (capacity >= 16 || length >= 16) {
        if (!reader_.read(string_object, text) || !valid(text)) return false;
    }
    output.resize(static_cast<std::size_t>(length));
    if (!reader_.read_bytes(text, output.data(), static_cast<std::size_t>(length))) {
        output.clear();
        return false;
    }
    return true;
}

bool GameDataProvider::read_name(std::uintptr_t instance, std::string& output) {
    std::uintptr_t name_container = 0;
    if (!reader_.read(instance + Offsets::Instance::NameContainer, name_container) || !valid(name_container)) return false;
    return read_roblox_string(name_container + Offsets::Instance::Name, output);
}

bool GameDataProvider::read_class_name(std::uintptr_t instance, std::string& output) {
    std::uintptr_t descriptor = 0;
    if (!reader_.read(instance + Offsets::Instance::ClassDescriptor, descriptor) || !valid(descriptor)) return false;
    std::uintptr_t name_object = 0;
    if (!reader_.read(descriptor + Offsets::Instance::ClassName, name_object) || !valid(name_object)) return false;
    return read_roblox_string(name_object, output);
}

bool GameDataProvider::collect_children(std::uintptr_t parent, std::vector<std::uintptr_t>& out) {
    out.clear();
    std::uintptr_t kids = 0;
    if (!reader_.read(parent + Offsets::Instance::ChildrenStart, kids) || !valid(kids)) return false;
    std::uintptr_t start = 0;
    std::uintptr_t finish = 0;
    if (!reader_.read(kids, start) || !reader_.read(kids + Offsets::Instance::ChildrenEnd, finish)) return false;
    if (!valid(start) || !valid(finish) || start >= finish || (finish - start) > 0x100000) return false;
    std::size_t n = (finish - start) / Offsets::Instance::ChildrenStride;
    if (n > 512) n = 512;
    for (std::size_t i = 0; i < n; ++i) {
        std::uintptr_t inst = 0;
        if (!reader_.read(start + i * Offsets::Instance::ChildrenStride, inst) || !valid(inst)) continue;
        out.push_back(inst);
    }
    return !out.empty();
}

bool GameDataProvider::find_child_class(std::uintptr_t parent, const char* class_name, std::uintptr_t& child) {
    child = 0;
    std::vector<std::uintptr_t> kids;
    if (!collect_children(parent, kids)) return false;
    for (std::uintptr_t inst : kids) {
        std::string cls;
        if (!read_class_name(inst, cls) || cls != class_name) continue;
        child = inst;
        return true;
    }
    return false;
}

bool GameDataProvider::find_child_name(std::uintptr_t parent, const char* name, std::uintptr_t& child) {
    child = 0;
    std::vector<std::uintptr_t> kids;
    if (!collect_children(parent, kids)) return false;
    for (std::uintptr_t inst : kids) {
        std::string nm;
        if (!read_name(inst, nm) || nm != name) continue;
        child = inst;
        return true;
    }
    return false;
}

bool GameDataProvider::is_datamodel(std::uintptr_t address) {
    if (!valid(address)) return false;
    std::uintptr_t workspace = 0;
    if (reader_.read(address + Offsets::DataModel::Workspace, workspace) && valid(workspace)) return true;
    std::string cls;
    if (read_class_name(address, cls) && cls == "DataModel") return true;
    std::string nm;
    if (!read_name(address, nm)) return false;
    return nm == "Game" || nm == "Ugc" || nm == "LuaApp" || nm == "DataModel";
}

std::uintptr_t GameDataProvider::resolve_datamodel() {
    std::uintptr_t front = 0;
    if (reader_.read(module_base_ + Offsets::FakeDataModel::Pointer, front) && valid(front)) {
        std::uintptr_t dm = 0;
        reader_.read(front + Offsets::FakeDataModel::RealDataModel, dm);
        if (is_datamodel(dm)) return dm;
        if (is_datamodel(front)) return front;
    }
    std::uintptr_t visual = 0;
    if (reader_.read(module_base_ + Offsets::VisualEngine::Pointer, visual) && valid(visual)) {
        std::uintptr_t fake = 0;
        if (reader_.read(visual + Offsets::VisualEngine::FakeDataModel, fake) && valid(fake)) {
            std::uintptr_t dm = 0;
            reader_.read(fake + Offsets::FakeDataModel::RealDataModel, dm);
            if (is_datamodel(dm)) return dm;
            if (is_datamodel(fake)) return fake;
        }
    }
    std::uintptr_t ts = 0;
    if (reader_.read(module_base_ + Offsets::TaskScheduler::Pointer, ts) && valid(ts)) {
        std::uintptr_t job_start = 0;
        std::uintptr_t job_end = 0;
        reader_.read(ts + Offsets::TaskScheduler::JobStart, job_start);
        reader_.read(ts + Offsets::TaskScheduler::JobEnd, job_end);
        if (valid(job_start) && job_end > job_start && (job_end - job_start) < 0x10000) {
            std::size_t count = (job_end - job_start) / sizeof(std::uintptr_t);
            for (std::size_t i = 0; i < count && i < 128; ++i) {
                std::uintptr_t job = 0;
                if (!reader_.read(job_start + i * sizeof(std::uintptr_t), job) || !valid(job)) continue;
                std::string job_name;
                if (!read_roblox_string(job + Offsets::TaskScheduler::JobName, job_name) || job_name.find("Render") == std::string::npos) continue;
                std::uintptr_t fake_dm = 0;
                reader_.read(job + Offsets::RenderJob::FakeDataModel, fake_dm);
                if (valid(fake_dm)) {
                    std::uintptr_t dm = 0;
                    reader_.read(fake_dm + Offsets::FakeDataModel::RealDataModel, dm);
                    if (is_datamodel(dm)) return dm;
                    if (is_datamodel(fake_dm)) return fake_dm;
                }
                std::uintptr_t real_dm = 0;
                reader_.read(job + Offsets::RenderJob::RealDataModel, real_dm);
                if (is_datamodel(real_dm)) return real_dm;
            }
        }
    }
    return 0;
}

cache::Player GameDataProvider::read_player(std::uintptr_t instance, std::uintptr_t local_player) {
    cache::Player player;
    player.instance = instance;
    player.local = instance == local_player && instance != 0;
    read_name(instance, player.username);
    read_roblox_string(instance + Offsets::Player::DisplayName, player.display_name);
    std::uintptr_t model = 0;
    if (!reader_.read(instance + Offsets::Player::ModelInstance, model) || !valid(model)) return player;
    std::uintptr_t humanoid = 0;
    if (!find_child_class(model, "Humanoid", humanoid) && !find_child_name(model, "Humanoid", humanoid)) return player;
    reader_.read(humanoid + Offsets::Humanoid::Health, player.health);
    reader_.read(humanoid + Offsets::Humanoid::MaxHealth, player.max_health);
    std::uintptr_t root_part = 0;
    if (!find_child_name(model, "HumanoidRootPart", root_part) && !find_child_name(model, "Torso", root_part) && !find_child_name(model, "UpperTorso", root_part))
        find_child_name(model, "Head", root_part);
    if (root_part) {
        std::uintptr_t prim = 0;
        if (reader_.read(root_part + Offsets::BasePart::Primitive, prim) && valid(prim)) player.root = prim;
    }
    if (!player.local) collect_parts(model, player);
    return player;
}

void GameDataProvider::collect_parts(std::uintptr_t model, cache::Player& player) {
    std::vector<std::uintptr_t> kids;
    if (!collect_children(model, kids)) return;
    for (std::uintptr_t inst : kids) {
        std::string n;
        if (!read_name(inst, n) || n == "HumanoidRootPart" || !limb(n)) continue;
        std::uintptr_t prim = 0;
        if (!reader_.read(inst + Offsets::BasePart::Primitive, prim) || !valid(prim)) continue;
        Size3 sz{};
        reader_.read(prim + Offsets::Primitive::Size, sz);
        if (sz.x < 0.05f || sz.y < 0.05f || sz.z < 0.05f || sz.x > 30.f || sz.y > 30.f || sz.z > 30.f) {
            if (n == "Head") { sz.x = 1.2f; sz.y = 1.2f; sz.z = 1.2f; }
            else if (n == "Torso" || n == "UpperTorso" || n == "LowerTorso") { sz.x = 2.f; sz.y = 2.f; sz.z = 1.f; }
            else { sz.x = 1.f; sz.y = 2.f; sz.z = 1.f; }
        }
        cache::Part p{};
        p.primitive = prim;
        p.name = n;
        p.size[0] = sz.x;
        p.size[1] = sz.y;
        p.size[2] = sz.z;
        player.parts.push_back(p);
    }
}

cache::Snapshot GameDataProvider::collect() {
    cache::Snapshot result;
    if (!reader_.attached() || !module_base_) {
        result.status = status_;
        return result;
    }

    data_model_ = resolve_datamodel();
    if (!data_model_) {
        status_ = "DataModel resolve failed";
        result.status = status_;
        return result;
    }

    std::uintptr_t players_service = 0;
    if (!find_child_class(data_model_, "Players", players_service))
        find_child_name(data_model_, "Players", players_service);
    if (!players_service) {
        status_ = "Players service not found";
        result.status = status_;
        return result;
    }

    std::uintptr_t local_player = 0;
    reader_.read(players_service + Offsets::Player::LocalPlayer, local_player);

    std::vector<std::uintptr_t> kids;
    if (!collect_children(players_service, kids)) {
        status_ = "Players children read failed";
        result.status = status_;
        return result;
    }
    for (std::uintptr_t inst : kids) {
        cache::Player player = read_player(inst, local_player);
        if (player.local) result.local_player = player;
        result.players.push_back(player);
    }
    if (valid(local_player) && !result.local_player.root)
        result.local_player = read_player(local_player, local_player);

    status_ = result.players.empty() ? "Players service found, no children" : "ok";
    result.status = status_;
    return result;
}
} // namespace cheat::process
