#include "enum_material.h"
#include "../enum-desc/enum_desc.h"

extern "C" {
#include "lua.h"
}

namespace cheat::luavm::game {
namespace {
struct Item {
    const char* name;
    int value;
};

const Item k_items[] = {
    { "Plastic", 256 }, { "SmoothPlastic", 272 }, { "Neon", 288 }, { "Wood", 512 }, { "WoodPlanks", 528 },
    { "Marble", 784 }, { "Basalt", 788 }, { "Slate", 800 }, { "CrackedLava", 804 }, { "Concrete", 816 },
    { "Limestone", 820 }, { "Granite", 832 }, { "Pavement", 836 }, { "Brick", 848 }, { "Pebble", 864 },
    { "Cobblestone", 880 }, { "Rock", 896 }, { "Sandstone", 912 }, { "CorrodedMetal", 1040 },
    { "DiamondPlate", 1056 }, { "Foil", 1072 }, { "Metal", 1088 }, { "Grass", 1280 }, { "LeafyGrass", 1284 },
    { "Sand", 1296 }, { "Fabric", 1312 }, { "Snow", 1328 }, { "Mud", 1344 }, { "Ground", 1360 },
    { "Asphalt", 1376 }, { "Salt", 1392 }, { "Ice", 1536 }, { "Glacier", 1552 }, { "Glass", 1568 },
    { "ForceField", 1584 }, { "Air", 1792 }, { "Water", 2048 },
};
} // namespace

void open_enum_material(lua_State* L) {
    if (enum_desc::open(L)) return;
    lua_getglobal(L, "Enum");
    lua_createtable(L, 0, (int)(sizeof(k_items) / sizeof(k_items[0])));
    for (const Item& i : k_items) {
        lua_pushinteger(L, i.value);
        lua_setfield(L, -2, i.name);
    }
    lua_setfield(L, -2, "Material");
    lua_pop(L, 1);
}
} // namespace cheat::luavm::game
