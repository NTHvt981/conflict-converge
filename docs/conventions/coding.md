# Coding conventions

Rules for writing code in this repository, derived from the code that is here.
Each idea is one subsection with a Do example and a Don't example. When a
change makes a file disagree with a rule, either the file or this document
changes in the same commit.

## Quick reference

One line per area; the linked section carries the Do/Don't pair.

| Area | One-line rule |
| --- | --- |
| [Build](#language-and-build) | C++23, MSVC, x64; regenerate projects after any file add or remove |
| [Layout](#files-and-folders) | Header in `public/<module>/`, TU in `private/<module>/`, PascalCase file names |
| [Naming](#naming) | PascalCase types/functions; camelCase data in full words; bool names are predicates; `_` class members; `k` constants; `Count` last |
| [Domain types](#name-domain-types-instead-of-bare-ints) | A sentinel or mode gets a named type; wire fields stay `std::int32_t` |
| [Type tables](#keep-one-descriptor-table-per-type-enum) | One descriptor table per type enum; a new enumerator adds a row, not a `case` |
| [Includes](#headers-and-includes) | `#pragma once`; own header first; root-qualified includes; forward-declare cycles |
| [Loops](#enumerate-a-container-rather-than-subscript-it) | Position and element together via `views::enumerate`; per-frame loops keep their subscripts |
| [Format](#formatting) | Tabs; Allman braces; `const T &`; comma-first init lists; 100 columns; LF |
| [Structure](#structure) | Data structs with defaults; free-function systems; `Subsystem` scopes, no globals |
| [Steps](#keep-a-long-function-a-list-of-named-steps) | A screen-long function is a table of contents: one named method per phase |
| [Errors](#error-handling) | `CC_ASSERT` invariants; `expected` from loaders; bool/sentinel in gameplay; throw only while parsing; log what you catch |
| [Comments](#comments) | Only what code cannot carry: invariants, traps, units, wire contracts |
| [Data](#data-saves-and-assets) | camelCase JSON; append-only save wire; version and magic bump on a break |
| [Tests](#tests) | `CC_CHECK`; suite registered in `tests/main.cpp`; headless; Debug and Release |
| [Docs](#docs) | One page per feature, indexed; live docs describe current behavior |

## Language and build

### Use C++23, MSVC, and x64 only

**✅ Do**
```lua
platforms { "x64" }
```

**❌ Don't**
```lua
platforms { "x64", "x32" } -- 32-bit hits the 2 GB limit and weakens the optimizer
```

### Regenerate projects after adding or removing a file

**✅ Do**
```
add src/game/private/units/UnitPatrol.cpp
premake5 vs2022
msbuild prj/ConflictConverge.sln /p:Configuration=Debug /p:Platform=x64
```

**❌ Don't**
```
add src/game/private/units/UnitPatrol.cpp
msbuild prj/ConflictConverge.sln /p:Configuration=Debug /p:Platform=x64
```

The file is not in the generated project yet, so its symbols stay unresolved
until the next regeneration.

### Consume dependencies as vendored static libraries

**✅ Do**
```cpp
#include <glm/glm.hpp>
#include <cereal/cereal.hpp>
#include "raylib.h"
```

**❌ Don't**
```cpp
#include "../../deps/glm/glm/glm.hpp"
#include <SFML/Graphics.hpp> // not in libs_deps.json
```

### Include from the two game roots only

**✅ Do**
```cpp
#include "units/Unit.h"
#include "core/Game.h"
```

**❌ Don't**
```cpp
#include "../units/Unit.h"
#include "../../src/game/public/units/Unit.h"
```

### Keep shared TUs free of main, window, and menu flow

**✅ Do**
```cpp
void UpdateUnit(Entity self, Registry &registry, TileMap &map, float dtSeconds);
```

**❌ Don't**
```cpp
void UpdateUnit(Entity self, Registry &registry, TileMap &map, float dtSeconds)
{
	DrawHud(); // pulls the renderer into headless suites
}
```

## Files and folders

### Keep one header per main type, named after it

**✅ Do**
```
src/game/public/units/Unit.h
src/game/public/units/AICommander.h
src/game/public/app/save/SaveWire.h // wire schema: SaveVec2, SaveUnit, ...
```

**❌ Don't**
```
src/game/public/units/unit.h
src/game/public/units/Units.h
src/game/public/units/Misc.h
```

### Headers in public, implementation in private, paths mirrored

**✅ Do**
```
src/game/public/units/Unit.h
src/game/private/units/Unit.cpp
src/game/public/units/UnitInternal.h
```

**❌ Don't**
```
src/game/private/units/Unit.h
src/game/Unit.cpp
src/game/public/units/Unit.cpp
```

Internal headers such as `UnitInternal.h`, `Extensions.h`, and `SaveWire.h`
live in `public/` too, so other modules and tests can include them.
`UnitInternal.h` is the shared helper header for `Unit.cpp`, `Combat.cpp`,
`Targeting.cpp`, and tests.

### Keep one cpp per header

Every `X.h` has one `X.cpp` (unless it is header-only), and every `X.cpp` has
one same-name `X.h` in `public/`. All code that implements a class lives in
its single cpp file: orders, combat, repair, movement, and transport all live
in `Unit.cpp`; input selection and order dispatch all live in `PlayingInput.cpp`.

### Mirror the app subfolders

**✅ Do**
```
src/game/public/app/ui/Hud.h
src/game/private/app/ui/Hud.cpp
src/game/public/app/input/Hotkeys.h
src/game/private/app/input/Hotkeys.cpp
```

**❌ Don't**
```
src/game/private/app/Hud.cpp
src/game/public/app/Hotkeys.h
```

### Split an oversized class by phase, compose, one header per cpp

**✅ Do**
```
src/game/public/app/data/Art.h         // facade: public API, owns components
src/game/public/app/data/ArtSprites.h  // assets + resolution
src/game/private/app/data/ArtSprites.cpp
src/game/public/app/data/ArtDraw.h     // draw calls, reads ArtSprites
src/game/private/app/data/ArtDraw.cpp
```

Callers outside the Art family include only `Art.h`, whose public API stays
stable while the components carry the phases.

**❌ Don't**
```
src/game/private/core/GameRenderer.cpp // 3000 lines mixing world and HUD
```


### Never name a header like a CRT header

**✅ Do**
```cpp
#include "core/MathUtils.h"
#include "core/CcAssert.h"
```

**❌ Don't**
```cpp
#include "core/Math.h"   // shadows <math.h> on Windows
#include "core/Assert.h" // shadows <assert.h>
```

### Keep third-party implementations out of game folders

**✅ Do**
```
src/thirdparty/raygui_impl.c
src/thirdparty/rini_impl.cpp
```

**❌ Don't**
```
src/game/private/app/ui/raygui_impl.c
src/game/public/rini_impl.cpp
```

### Put tests and tools where the projects expect them

**✅ Do**
```
tests/unit-tests/hud_tests.cpp
tests/integration-tests/integration_tests.cpp
tests/e2e/e2e_main.cpp
tools/unit_editor/
```

**❌ Don't**
```
src/game/private/app/ui/HudTests.cpp
tests/hud_test.cpp
```

## Naming

### Use PascalCase for types

**✅ Do**
```cpp
struct QueuedOrder { };
enum class AIDifficulty { Easy, Medium, Hard };
class RmlUiHost : public Subsystem { };
```

**❌ Don't**
```cpp
struct queued_order { };
enum class ai_difficulty { EASY, HARD };
class rmluiHost { };
```

### Use PascalCase, verb-first function names

**✅ Do**
```cpp
void IssueMoveOrder(Unit &unit, Orders &orders, Mover &mover, Vector2 worldTarget);
void UpdateUnitMovement(Unit &unit, Orders &orders, Mover &mover);
```

**❌ Don't**
```cpp
void move_order(Unit &unit);
void orderIssue(Unit &unit);
```

### Name predicates as questions

**✅ Do**
```cpp
bool IsBlocked(cc::IVec2 tile) const;
bool CanEnter(const TileMap &map, cc::IVec2 tile, int w, int h) const;
template <typename T> bool Has(Entity entity) const;
bool ShouldPlay(SfxId id, double now);
```

**❌ Don't**
```cpp
bool CheckBlocked(cc::IVec2 tile) const;
bool Blocked(cc::IVec2 tile) const;
bool Enter(cc::IVec2 tile) const;
```

Every function that returns `bool` reads as a question, including free
functions, member functions, and `const` queries. A participle or a noun names
a state instead of asking about it, so `FogRevealed` becomes `IsFogRevealed`.

### Use camelCase for variables, parameters, and struct fields

**✅ Do**
```cpp
struct Unit
{
	int footprintWidth = 1;
	Vector2 position = {};
};

void IssueMoveOrder(Unit &unit, Orders &orders, Mover &mover, Vector2 worldTarget);
```

**❌ Don't**
```cpp
struct Unit
{
	int FootprintWidth = 1;
	Vector2 Position = {};
};

void IssueMoveOrder(Unit &unit, Orders &orders, Mover &mover, Vector2 WorldTarget);
```

### Mark class data with a trailing underscore

**✅ Do**
```cpp
class Game
{
	EngineScope engine_;
	WorldScope world_;
	std::function<void()> quitToMenu_;
};
```

**❌ Don't**
```cpp
class Game
{
	EngineScope m_engine;
	WorldScope world;
	std::function<void()> QuitToMenu;
};
```

Struct fields stay plain camelCase: `Unit::health`, `AIDifficultyParams::waveThreshold`.

### Spell variable names as full words

**✅ Do**
```cpp
float low;
float high;
int count;
int attemptNumber;
```

**❌ Don't**
```cpp
float lo;
float hi;
int cnt;
int tmp;
```

`dt`, `id`, `src`, `dst`, `pos`, `fps` and `hud` are the standard term for their concept here; keep those short.

### Name constants with k and keep them constexpr

**✅ Do**
```cpp
inline constexpr Entity kInvalidEntity = 0;
inline constexpr unsigned int kSaveVersion = 3;
inline constexpr float kRetreatHealthFraction = 0.3f;
```

**❌ Don't**
```cpp
#define RETREAT 0.3
const float RETREAT_HEALTH = 0.3f;
static int saveVersion = 3;
```

`cc::TILE_SIZE` is the all-caps exception; leave it that way.

### Name domain types instead of bare ints

**✅ Do**
```cpp
enum class TeamId : int
{
	Any = -1,
	Player = 0,
	Enemy = 1
};

void GatherTick(Registry &registry, ResourceSystem &resources, float dt,
				TeamId teamID = kAnyTeam);
```

**❌ Don't**
```cpp
// teamID < 0 = all teams.
void GatherTick(Registry &registry, ResourceSystem &resources, float dt, int teamID = -1);
```

A sentinel or mode that a comment has to explain becomes a named type (`TeamId`,
`ResourceKind`, `InitMode`, `InteractionMode`); wire fields stay `std::int32_t` and
convert at the save boundary.

### Use cc, save_detail, and anonymous namespaces

**✅ Do**
```cpp
namespace cc
{
Vec2 ToGlm(Vector2 v);
} // namespace cc

namespace
{
StepResult StepToward(cc::Vec2 pos, cc::Vec2 target, float step);
} // namespace
```

**❌ Don't**
```cpp
using namespace std;

namespace utilities
{
static StepResult StepToward(cc::Vec2 pos, cc::Vec2 target, float step);
}
```

### Give enums a Count sentinel, and spell enumerators in PascalCase

**✅ Do**
```cpp
enum class UnitType
{
	RifleInfantry,
	AntiArmorInfantry,
	Engineer,
	Count
};
```

**❌ Don't**
```cpp
enum class UnitType
{
	RIFLE_INFANTRY,
	ANTI_ARMOR_INFANTRY,
	ENGINEER,
	LAST
};
```

Enumerators that are data spellings stay uppercase (`DamageType::KINETIC`,
`ArmorType::STEEL`).

### Append enum values, never insert them

**✅ Do**
```cpp
enum class TerrainType
{
	Grass,
	Water,
	Building,
	Forest,
	Rock,
	Count
};
```

**❌ Don't**
```cpp
enum class TerrainType
{
	Grass,
	Forest, // shifts Water/Building/Rock and breaks every save
	Water,
	Building,
	Rock,
	Count
};
```

### Keep one descriptor table per type enum

**✅ Do**
```cpp
struct UnitTypeInfo
{
	const char *displayName;
	const char *fileStem;
	int ironCost;
};

inline constexpr UnitTypeInfo kUnitTypes[] = {
	{ "Rifle Infantry", "rifle_infantry", 25 },
	{ "Anti-Armor", "antiarmor_infantry", 30 },
};

static_assert(sizeof(kUnitTypes) / sizeof(kUnitTypes[0]) ==
				  static_cast<std::size_t>(UnitType::Count),
			  "one row per UnitType");

const char *UnitTypeName(UnitType type)
{
	return InfoOf(type).displayName;
}
```

**❌ Don't**
```cpp
const char *UnitTypeName(UnitType type)
{
	switch (type)
	{
	case UnitType::RifleInfantry:
		return "Rifle Infantry";
	case UnitType::AntiArmorInfantry:
		return "Anti-Armor";
	}
	return "Unknown"; // a forgotten case compiles into this
}
```

One table holds every per-type fact (name, cost, art stems, footprint); `InfoOf`
is the only reader, so a new enumerator adds a row and the `static_assert` fails
until it does.

### Pass a generation whenever an entity id outlives the call

**✅ Do**
```cpp
occ.ReserveFootprint(at, fp.x, fp.y, entity, registry.Generation(entity));
```

**❌ Don't**
```cpp
occ.ReserveFootprint(at, fp.x, fp.y, entity, 0); // a recycled id now owns this tile
```

### Read booleans as predicates, options as behavior names

**✅ Do**
```cpp
bool isSelected = false;
bool showHints = true;
void IssueOrEnqueue(..., bool shiftQueue, QueuedOrder order);
```

**❌ Don't**
```cpp
bool flag = false;
bool mode = true;
void IssueOrEnqueue(..., bool b, QueuedOrder order);
```

A `bool` name completes `is it true that ___?` or `should we ___?`. That covers
locals, parameters, and struct fields. A bare adjective or noun (`revealed`,
`fog`, `mode`) does not name a predicate.

## Headers and includes

### Use pragma once

**✅ Do**
```cpp
#pragma once

#include <vector>
```

**❌ Don't**
```cpp
#ifndef UNIT_H
#define UNIT_H
#include <vector>
#endif
```

### Include your own header first in a TU

**✅ Do**
```cpp
#include "units/Unit.h"

#include <algorithm>
#include <cmath>

#include "core/MathUtils.h"
#include "world/Pathfinder.h"
```

**❌ Don't**
```cpp
#include <algorithm>
#include <cmath>

#include "units/Unit.h"
#include "core/MathUtils.h"
```

### Qualify project includes from the include root

**✅ Do**
```cpp
#include "units/Unit.h"
#include "world/TileMap.h"
#include "app/ui/RmlUiHost.h"
```

**❌ Don't**
```cpp
#include "Unit.h"
#include "TileMap.h"
#include "RmlUiHost.h"
```

### Never comment on an include line

**✅ Do**
```cpp
#include "units/Unit.h"
#include "units/Extensions.h"
```

**❌ Don't**
```cpp
#include "units/Unit.h"   // the unit component
#include "units/Extensions.h" // orders and movers
```

### Forward-declare to break cycles

**✅ Do**
```cpp
// Unit.h
class TileMap;
class OccupancyGrid;
struct Orders;
struct Mover;
```

**❌ Don't**
```cpp
// Unit.h
#include "world/Pathfinder.h" // Pathfinder.h includes Unit.h
```

### Include what you use

**✅ Do**
```cpp
#include <cstdint> // std::uint32_t
#include <cstddef> // std::size_t
#include <vector>
```

**❌ Don't**
```cpp
// relies on raylib.h or another header to bring in std::uint32_t
```

### Keep raylib types at the boundary, cc types inside

**✅ Do**
```cpp
inline void SnapUnitToTile(Unit &unit)
{
	unit.position = cc::ToRaylib(cc::SnapToTile(cc::ToGlm(unit.position)));
}
```

**❌ Don't**
```cpp
cc::Vec2 mixed = unit.position; // raylib Vector2 into glm without a conversion
```

## Formatting

### Indent with tabs

**✅ Do**
```cpp
void UpdateUnit(Entity self, Registry &registry, float dtSeconds)
{
	if (!registry.IsAlive(self))
	{
		return;
	}
}
```

**❌ Don't**
```cpp
void UpdateUnit(Entity self, Registry &registry, float dtSeconds)
{
    if (!registry.IsAlive(self))
    {
        return;
    }
}
```

### Put braces on their own line (Allman)

**✅ Do**
```cpp
if (map.IsBlocked(tile))
{
	return false;
}
else
{
	return true;
}
```

**❌ Don't**
```cpp
if (map.IsBlocked(tile)) {
	return false;
} else {
	return true;
}
```

### Allow a one-line early exit, brace everything else

**✅ Do**
```cpp
if (!open_)
	return;

if (map.IsBlocked(tile))
{
	return false;
}
```

**❌ Don't**
```cpp
if (!map.IsBlocked(tile)) unit.position = target;

if (!open_) { open_ = true; return; }
```

### Declare one thing per line

**✅ Do**
```cpp
int width = 0;
int height = 0;
template <typename T> void Add(Entity entity, T component);
template <typename T> bool Has(Entity entity) const;
```

**❌ Don't**
```cpp
int width = 0, height = 0;
template <typename T> void Add(Entity entity, T component); template <typename T> bool Has(Entity entity) const;
```

### Bind pointers and references to the name

**✅ Do**
```cpp
float EffectiveSpeed(const Unit &unit, const Mover &mover);
void ResolveStackedUnits(Registry &registry, const TileMap &map, OccupancyGrid &occ);
```

**❌ Don't**
```cpp
float EffectiveSpeed(const Unit& unit, const Mover& mover);
void ResolveStackedUnits(Registry& registry, const TileMap& map, OccupancyGrid& occ);
```

### Follow the spacing rules

**✅ Do**
```cpp
if (map.IsBlocked(tile))
{
	for (int i = 0; i < count; ++i)
	{
		total += i;
	}
}
```

**❌ Don't**
```cpp
if(map.IsBlocked(tile)){
	for(int i=0;i<count;++i){
		total+=i;
	}
}
```

### Put one initializer per line, comma first

**✅ Do**
```cpp
RmlUiHud::RmlUiHud(Registry &registry, ResourceSystem &resources)
	: registry_(registry)
	, resources_(resources)
{
}
```

**❌ Don't**
```cpp
RmlUiHud::RmlUiHud(Registry &registry, ResourceSystem &resources)
	: registry_(registry), resources_(resources)
{
}
```

### Stay within 100 columns and align wrapped arguments

**✅ Do**
```cpp
void IssueAttackMoveOrder(Unit &unit, Orders &orders, Mover &mover, const TileMap &map,
						  Vector2 worldTarget);
```

**❌ Don't**
```cpp
void IssueAttackMoveOrder(Unit &unit, Orders &orders, Mover &mover, const TileMap &map, OccupancyGrid &occ, Entity self, std::uint32_t selfGen, Vector2 worldTarget);
```

### Use float literals with f, int for counts, fixed width on the wire

**✅ Do**
```cpp
float speed = 96.0f;
float health = 100.0f;
int tileCount = 400;
std::uint32_t selfGen = 0;
```

**❌ Don't**
```cpp
float speed = 96;
float health = 100.0; // double narrowed to float
long tileCount = 400;
unsigned int selfGen = 0;
```

### End every file with LF and no trailing whitespace

**✅ Do**
```
file: UTF-8 Unicode text
last byte: 0x0a
```

**❌ Don't**
```
file: ASCII text, with CRLF line terminators
last line: "...   "   (trailing spaces)
```

## Structure

### Give each header one concept

**✅ Do**
```cpp
// Hud.h: HUD text builders only.
const char *UnitTypeName(UnitType type);
std::string SelectionSummary(const Unit &unit);
```

**❌ Don't**
```cpp
// Hud.h
const char *UnitTypeName(UnitType type);
class SaveGame { };        // unrelated
struct ParticleSystem { }; // unrelated
```

### Give component structs in-class defaults

**✅ Do**
```cpp
struct Unit
{
	float health = 100.0f;
	Vector2 position = {};
	bool isSelected = false;
};
```

**❌ Don't**
```cpp
struct Unit
{
	float health;
	Vector2 position;
	bool isSelected;
};
```

### Write systems as free functions that take what they mutate first

**✅ Do**
```cpp
void UpdateUnit(Entity self, Registry &registry, TileMap &map, float dtSeconds);
void ClearOrders(Unit &unit, Orders &orders, Mover &mover);
```

**❌ Don't**
```cpp
class Unit
{
public:
	void Update(Registry &registry, TileMap &map, float dtSeconds);
	void ClearOrders(Orders &orders, Mover &mover);
};
```

### Own services in a Subsystem scope, never globally

**✅ Do**
```cpp
class Audio : public Subsystem
{
public:
	bool Init(bool withDevice);
	void Shutdown();
	bool ShouldPlay(SfxId id, double now);
};
```

**❌ Don't**
```cpp
static Audio &AudioInstance()
{
	static Audio audio;
	return audio;
}
```

### Require dependencies by reference, make optional ones pointers

**✅ Do**
```cpp
void RunUnitMovementFrame(Registry &registry, TileMap &map, OccupancyGrid &occ,
						  const FogOfWar *fog, float dtSeconds);
```

**❌ Don't**
```cpp
void RunUnitMovementFrame(Registry &registry, TileMap &map, OccupancyGrid &occ,
						  const FogOfWar &fog, float dtSeconds); // headless has no fog
```

### Apply const where it is true

**✅ Do**
```cpp
bool IsAlive(Entity entity) const;
std::size_t EntityCount() const;
void ResolveCrush(Registry &registry);
```

**❌ Don't**
```cpp
bool IsAlive(Entity entity);
std::size_t EntityCount();
void ResolveCrush(const Registry &registry);
```

### Delete copy and move on owning services

**✅ Do**
```cpp
Subsystems(const Subsystems &) = delete;
Subsystems &operator=(const Subsystems &) = delete;
Subsystems(Subsystems &&) = delete;
```

**❌ Don't**
```cpp
Subsystems(const Subsystems &) = default; // two owners of the same pools
```

### Do not add a module cycle

**✅ Do**
```cpp
// Pathfinder.h may include units/Unit.h for UnitType.
#include "units/Unit.h"
```

**❌ Don't**
```cpp
// Unit.h must not include Pathfinder.h back.
#include "world/Pathfinder.h"
```

### Keep a long function a list of named steps

A function longer than one screen is a table of contents: one named private
method per phase, and the top level only orders the calls.

**✅ Do**
```cpp
void Simulation::Step(float dt)
{
	fog_.Recompute(registry_);
	RunUnitMovementFrame(registry_, map_, occ_, &fog_, dt);
	ReapDeadUnits();
	UpdateCombatVfx();
	UpdateVfx(dt);
	// ... one named phase per line
	UpdateOutcome();
}
```

**❌ Don't**
```cpp
void Simulation::Step(float dt)
{
	// 260 lines: deaths, VFX, economy, production, replay, AI, minimap and the
	// outcome gate interleaved with their own local state and lambdas
}
```

### Put per-frame work in the owner of that phase

**✅ Do**
```cpp
// Simulation.cpp
void Simulation::Step(float dtSeconds)
{
	UpdateUnit(self, registry, map, dtSeconds);
}
```

**❌ Don't**
```cpp
// main.cpp
int main(void)
{
	Game game;
	game.UpdateParticles(); // bypasses Simulation and the tests
	return game.Run();
}
```

### Enumerate a container rather than subscript it

**✅ Do**
```cpp
for (const auto &[i, type] : order | std::views::enumerate)
{
	SetRowText(i, UnitTypeName(type));
}
```

**❌ Don't**
```cpp
for (std::size_t i = 0; i < order.size(); ++i)
{
	SetRowText(i, UnitTypeName(order[i]));
}
```

`views::enumerate` yields the position and the element together, so a body that
needs both reads each element once. Where only the position matters, the
subscript form says so. Per-frame loops keep the subscript form as well: the
view measures ~38% slower at `/O2` and 8.7x slower at `/Od` than an index loop
over the same container, which the load, build and save paths pay once and the
simulation would pay every frame.

## Error handling

### Use CC_ASSERT for programmer invariants, without side effects

**✅ Do**
```cpp
void TileMap::Set(cc::IVec2 tile, TerrainType terrain)
{
	CC_ASSERT(InBounds(tile));
	tiles_[Index(tile)] = terrain;
}
```

**❌ Don't**
```cpp
CC_ASSERT(TrySpawnWave()); // the spawn disappears under NDEBUG
```

A firing check prints the expression, `file:line` and 12 symbolized frames to
stderr, then hands off to `assert`.

### Return failure for expected errors, with a Can check beside the action

**✅ Do**
```cpp
bool CanRepairTarget(const Registry &registry, const Unit &engineer, Entity target);
void IssueRepairOrder(Unit &engineer, Orders &orders, Mover &mover, Entity target);
```

**❌ Don't**
```cpp
void IssueRepairOrder(Unit &engineer, Entity target)
{
	if (!CanRepairTarget(registry, engineer, target))
	{
		throw std::invalid_argument("bad target"); // gameplay never throws
	}
}
```

### Report why a loader rejected a file

**✅ Do**
```cpp
[[nodiscard]] std::expected<UnitConfig, ConfigError> LoadUnitConfig(const std::string &path);

if (!loaded)
{
	TraceLog(LOG_WARNING, "config %s rejected: %s", path.c_str(), Describe(loaded.error()));
}
```

**❌ Don't**
```cpp
bool LoadUnitConfig(const std::string &path, UnitConfig &out); // why it failed is gone
```

`std::expected` carries the cause out of a data loader, so the caller can log
it and fall back in one place. `ConfigError` and `Describe` live in
`app/data/ConfigError.h` and are shared by every loader under `data/configs/`.
Gameplay code keeps the `bool`/sentinel forms above: a rejected order has no
cause worth reporting.

### Throw only in data parsing, catch at the load boundary

**✅ Do**
```cpp
#define CEREAL_RAPIDJSON_ASSERT(x) \
	do { if (!(x)) throw std::runtime_error("malformed unit-config JSON"); } while (0)

try
{
	config.loadFrom(file);
}
catch (const std::exception &)
{
	return std::unexpected(ConfigError::MalformedJson);
}
```

**❌ Don't**
```cpp
void UpdateUnit(Entity self, Registry &registry, float dtSeconds)
{
	if (!registry.IsAlive(self))
	{
		throw std::runtime_error("dead entity");
	}
}
```

### Log what you catch

**✅ Do**
```cpp
try
{
	value = std::stof(control->GetValue().c_str());
}
catch (const std::exception &error)
{
	TraceLog(LOG_WARNING, "UI range '%s' has a non-numeric value '%s': %s",
			 control->GetId().c_str(), control->GetValue().c_str(), error.what());
}
```

**❌ Don't**
```cpp
try
{
	value = std::stof(control->GetValue().c_str());
}
catch (const std::exception &)
{
}
```

A catch that returns a fallback hides the failure behind a plausible number: the caller cannot tell a valid zero from a parse fault. An empty catch is correct only when the exception is the "field absent" branch of a named probe, as `save_detail::TryLoadValue` does. Every other catch names what it caught.

### Route diagnostics through Log

**✅ Do**
```cpp
Log::Fatal("RmlUi menu documents failed to load from data/ui");
Log::Init("data/logs/conflict-converge.log");
```

**❌ Don't**
```cpp
std::cout << "menu load failed" << std::endl;
printf("menu load failed\n");
```

### Validate before you apply

**✅ Do**
```cpp
char magic[sizeof(kMagic)] = {};
if (!file.read(magic, sizeof(magic)) || std::memcmp(magic, kMagic, sizeof(kMagic)) != 0)
{
	return false;
}
if (version > kSaveVersion || version < kMinSupportedVersion)
{
	return false;
}
// decode into the live state only after the checks pass
```

**❌ Don't**
```cpp
registry.Clear(); // wipes the match before the version check fails
if (version > kSaveVersion)
{
	return false;
}
```

## Comments

### Comment only what code cannot carry

A comment exists only for information the code cannot carry. If a rename, a
constant name, an assert, or a test could carry the information, the code
carries it and the comment does not exist. Comments are the last resort on the
ladder below, not the default documentation layer.

### Keep only these six kinds

1. A non-obvious invariant or trap: code that looks like a bug but is
   required (member-declaration order, "never call X from Y", a deliberately
   skipped check).
2. A hidden consequence absent from the signature: returns empty when the
   map has no tiles; out-of-bounds counts as blocked.
3. A unit or bound a name cannot hold: pixels vs tiles, 8 facing octants,
   seconds.
4. An external-format contract, compressed to the invariant: on-disk NVP
   names, magic string, cereal unnamed-struct wrapper, raylib edge-touch.
5. An external-tool quirk that would otherwise read as a bug: MSVC/CRT
   header shadowing.
6. In tests, what the scenario guards and what a passing value means, at
   most two lines.

### Delete these

- A restatement of the name or signature.
- Per-field echoes after every struct member.
- Section banners and phase separators.
- Plan or history references: `plans/`, dates, commit hashes, milestone
  IDs, "replaced the old", "before the fix".
- API walkthroughs duplicating `docs/MODULE_MAP.md` or a `docs/features`
  page.
- Anything an existing `CC_ASSERT` or `CC_CHECK` already enforces.

### Absorb the note into the code first

Before writing a comment, try the ladder in order; stop at the first rung
that carries the information.

```cpp
// 1. rename so the name carries it
inline constexpr float kTraumaLostPerSecond = 2.0f;
// 2. named constant with the unit in the name
if (replayFrame > kReplayMaxFrames) { Retreat(kRetreatHealthFraction); }
```

```cpp
// 3. assert the stated precondition
CC_ASSERT(InBounds(tile));
// 4. a test or CC_CHECK label carries the behavior promise
CC_CHECK(FormatResources(resources) == "Iron: 380  Oil: 310");
```

At the last rung, move narrative to its doc page and leave only the
invariant in code. An absorption edit stays in the same file or module; a
rename touching more than about three call sites gets its own change
instead of riding along.

### Header why-notes live in a companion file

A header's ownership, ordering, or format rationale goes in
`<Header>.h.context.md` next to the header. Companion files are gitignored
and hidden by `tools/hide_context_files.py`, are not compiled, and keep the
headers declaration-only, so a header diff stays a comment-free diff.

**✅ Do**
```cpp
// Unit.h: declaration-only, one invariant comment
float health = 100.0f; // 0..1 fraction of kHealthMax
```

```
Unit.h.context.md: why Unit owns Mover by value, why the
member order freezes the save layout, and how the
order, combat, repair, and movement sections map to Unit.cpp.
```

**❌ Don't**
```cpp
// Unit.h
// WHY THIS EXISTS: the unit system grew out of ... (ten lines of
// rationale that block the declarations and churn in every diff)
struct Unit { ... };
```

### Rewrite trailing comments as units or drop them

A trailing comment states a unit, a bound, or a range; it never echoes the
name. Name meaningful numbers or state their unit.

**✅ Do**
```cpp
float hitTrauma = 0.0f; // 0..1, 1 is a full-screen jolt
inline constexpr int kReplayMaxFrames = 300; // 10 min at the 2s cadence
```

**❌ Don't**
```cpp
float hitTrauma = 0.0f; // trauma
float attackRange = 0;  // attack range
```

## Data, saves, and assets

### Use camelCase JSON keys that mirror the C++ members

**✅ Do**
```json
{
	"stats": {
		"attackPower": 20,
		"sightRange": 320,
		"armorType": "STEEL"
	}
}
```

**❌ Don't**
```json
{
	"stats": {
		"attack_power": 20,
		"sight_range": 320,
		"armor_type": "STEEL"
	}
}
```

### Default missing data, reject malformed data

**✅ Do**
```cpp
float sightRange = 0.0f; // key absent -> keep the default
// A present but malformed value throws and rejects the whole file.
```

**❌ Don't**
```cpp
if (!json.contains("sightRange"))
{
	throw std::runtime_error("missing sightRange"); // breaks every old config
}
```

### Keep the save wire append-only until a version bump

**✅ Do**
```cpp
ar(cereal::make_nvp("iron", iron),
   cereal::make_nvp("oil", oil),
   cereal::make_nvp("newField", newField)); // appended with a default
```

**❌ Don't**
```cpp
ar(cereal::make_nvp("metal", iron), // renamed: every old save loses iron
   cereal::make_nvp("oil", oil));
```

A break bumps `kSaveVersion` and the magic (`CCJ3`) together.

### Guard enum growth with a save-decode static_assert

**✅ Do**
```cpp
static_assert(static_cast<int>(UnitType::Count) == 9, "UnitType grew: review save decode");
```

**❌ Don't**
```cpp
enum class UnitType { RifleInfantry, Medic, Count }; // Decode not reviewed
```

### Indent RML and RCSS with tabs, one per nesting level

**✅ Do**
```html
<body id="hud-body">
	<div class="hud-panel" id="hud-stockpile">
		<div class="hud-title">Stockpile</div>
		<div class="hud-line" id="res-line"></div>
	</div>
</body>
```

**❌ Don't**
```html
<body id="hud-body">
    <div class="hud-panel" id="hud-stockpile">
        <div class="hud-title">Stockpile</div>
    </div>
</body>
```

### Let the map loader place spawns on valid tiles

**✅ Do**
```cpp
const cc::IVec2 spawn = NearestFreeTile(map, markerTile.x, markerTile.y);
factory.Spawn(type, teamID, cc::ToRaylib(cc::TileToWorld(spawn.x, spawn.y)));
```

**❌ Don't**
```cpp
factory.Spawn(type, teamID, cc::ToRaylib(cc::TileToWorld(markerTile.x, markerTile.y)));
// the marker can sit inside a Building footprint; the unit spawns trapped
```

## Tests

### Give each subsystem a suite file and register it

**✅ Do**
```cpp
// tests/unit-tests/fog_tests.cpp
void RunFogTests()
{
	// ...
}

// tests/main.cpp
void RunFogTests();
RunFogTests();
```

**❌ Don't**
```cpp
// tests/unit-tests/fog_tests.cpp
// never declared or called from tests/main.cpp
```

### Check behavior with CC_CHECK

**✅ Do**
```cpp
CC_CHECK(FormatResources(resources) == "Iron: 380  Oil: 310");
```

**❌ Don't**
```cpp
assert(FormatResources(resources) == "Iron: 380  Oil: 310"); // gone in Release
```

### Keep unit tests headless

**✅ Do**
```cpp
CC_CHECK(SelectionSummary(unit) == "Heavy Tank  HP 320/500  Team 1");
```

**❌ Don't**
```cpp
InitWindow(800, 450, "test"); // no GPU on CI, and the suite must not open windows
```

Extract the logic into a pure function when it lives in a rendered path
(`SelectionSummary`, `FormatResources`, HUD text builders).

### Keep perf checks step-bounded with a loose budget

**✅ Do**
```cpp
constexpr float kDt = 1.0f / 60.0f;
constexpr int kFrames = 600;
const auto start = std::chrono::steady_clock::now();
for (int f = 0; f < kFrames; ++f)
{
	UpdateUnit(id, registry, map, kDt);
}
const double ms = std::chrono::duration<double, std::milli>(
	std::chrono::steady_clock::now() - start).count();
CC_CHECK(ms < 5000.0); // ~8x the observed Debug cost; catches runaway work
```

**❌ Don't**
```cpp
CC_CHECK(ms < 16.7); // ties CI to one machine and one load
```

### Run Debug and Release

**✅ Do**
```
prj/bin/Debug/conflict-converge-test.exe
prj/bin/Release/conflict-converge-test.exe
```

**❌ Don't**
```
prj/bin/Debug/conflict-converge-test.exe
# stop there: NDEBUG-only paths and the assert-compiled test go untested
```

## Docs

### Document each feature once and index it

**✅ Do**
```
docs/features/orders-and-queueing.md
docs/features/README.md -> "- [orders-and-queueing](orders-and-queueing.md) - ..."
```

**❌ Don't**
```
src/game/private/units/Unit.cpp  // the only description of the feature
```

### Describe current behavior in live docs

**✅ Do**
```
Guard units chase targets inside sight range and return to the rally point.
```

**❌ Don't**
```
- M14: reworked retreat so units fall back at 30% HP.
```

History belongs in `docs/history/`, `docs/PROJECT_NOTES.md`, or `plans/`.

### Follow the ASCII diagram convention

**✅ Do**
```
┌─ client ────┐      ┌─ queue ─────┐
│ POST /jobs  │─────▶│ jobs.build  │
└─────────────┘      └─────────────┘
```

**❌ Don't**
```
🚀 client ==> QUEUE ==> worker (a 120-column line with emoji, no legend)
```

Bare fence, at most 70 columns, one box width, legend for every non-edge
symbol. See `docs/conventions/ascii-diagram.md`.

## Checklist

- [ ] x64 + C++23, projects regenerated after file changes
- [ ] header in `public/`, TU in `private/`, `#pragma once`, no new cycle
- [ ] PascalCase types/functions, bool functions and variables read as predicates, camelCase data in full words, `_` class members, `k` constants
- [ ] tabs, Allman braces, `const T &`, `= {}` defaults, LF, 100 columns
- [ ] `CC_ASSERT` invariants, `expected` from loaders, bool/sentinel gameplay, no throwing gameplay, no silent catch
- [ ] JSON camelCase, save wire append-only, version bumped on a break
- [ ] `CC_CHECK` covers the behavior and is registered in `tests/main.cpp`
- [ ] every comment states an invariant, trap, unit, or wire contract; nothing restates the code
- [ ] feature doc and index updated, present tense, diagrams per ASCII convention
