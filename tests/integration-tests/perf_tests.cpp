// Simulation performance budget: headless UpdateUnit sweep over 200 mixed
// units (no rendering), printed timing plus a budget check.

#include "../unit-tests/test_harness.h"

#include "units/AICommander.h"
#include "app/data/Art.h"
#include "app/data/Audio.h"
#include "core/Event.h"
#include "economy/Building.h"
#include "world/FogOfWar.h"
#include "app/ui/GameCamera.h"
#include "world/MapFile.h"
#include "app/match/Menu.h"
#include "economy/Nodes.h"
#include "app/ui/Pings.h"
#include "app/ui/Vfx.h"
#include "economy/Production.h"
#include "core/PlayingInput.h"
#include "core/Registry.h"
#include "economy/ResourceSystem.h"
#include "app/save/SaveGame.h"
#include "core/Simulation.h"
#include "app/match/Skirmish.h"
#include "core/Subsystem.h"
#include "world/TileMap.h"
#include "units/Extensions.h"
#include "units/Unit.h"
#include "units/UnitFactory.h"
#include "units/UnitStats.h"
#include "world/Pathfinder.h"
#include "core/MathUtils.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace
{

std::string ShippedMap(const std::string &name)
{
	const std::string candidates[] = { "data/maps/" + name, "../../data/maps/" + name,
									   "../../../data/maps/" + name };
	for (const std::string &path : candidates)
	{
		MapData probe;
		if (ParseMapFile(path, probe))
		{
			return path;
		}
	}
	return "";
}

struct FullStepFixture
{
	Subsystems world;
	Subsystems engine;
	MenuFlow menu;
	GameCamera camera;
	WorldState worldState{};
	MenuSettings settings;
	bool sandboxMode = false;
	bool worldIs2v2 = true;
	float shakeTrauma = 0.0f;
	MenuState lastOutcomeState = MenuState::Playing;
	std::optional<PlayingInput> input;
	std::optional<Simulation> sim;
	SkirmishWorld skirmish{};

	Registry *registry = nullptr;
	ResourceSystem *resources = nullptr;
	TileMap *map = nullptr;
	OccupancyGrid *occ = nullptr;
	ResourceNodes *nodes = nullptr;
	UnitFactory *factory = nullptr;
	AICommander *ai = nullptr;
	AICommander *allyAI = nullptr;
	AICommander *enemyAI2 = nullptr;

	FullStepFixture()
	{
		engine.Add<Art>();
		engine.Add<Audio>();
		engine.Add<EventDispatcher>();
		engine.Add<InputManager>();
		world.Add<Registry>();
		world.Add<ResourceSystem>();
		world.Add<TileMap>(28, 20);
		world.Add<OccupancyGrid>(28, 20);
		world.Add<FogOfWar>();
		world.Add<ResourceNodes>();
		world.AddKeyed<ProductionQueue>("bootcamp", ProductionCategory::Infantry);
		world.AddKeyed<ProductionQueue>("workshop", ProductionCategory::Vehicle);
		EventDispatcher &events = engine.Get<EventDispatcher>();
		world.Add<UnitFactory>(world.Get<Registry>(), world.Get<ResourceSystem>(), events);
		world.AddKeyed<AICommander>("ai", world.Get<Registry>(), world.Get<TileMap>(),
									world.Get<ResourceNodes>(), events, kEnemyTeam,
									AIDifficulty::Medium, cc::IVec2{ 0, 0 },
									cc::IVec2{ 0, 0 });
		world.AddKeyed<AICommander>("ally", world.Get<Registry>(), world.Get<TileMap>(),
									world.Get<ResourceNodes>(), events, kPlayerTeam,
									AIDifficulty::Medium, cc::IVec2{ 0, 0 },
									cc::IVec2{ 0, 0 });
		world.AddKeyed<AICommander>("enemy2", world.Get<Registry>(), world.Get<TileMap>(),
									world.Get<ResourceNodes>(), events, kEnemyTeam,
									AIDifficulty::Medium, cc::IVec2{ 0, 0 },
									cc::IVec2{ 0, 0 });
		world.Add<Pings>();
		world.Add<Vfx>();
		world.Add<Minimap>();
		world.Get<FogOfWar>().Resize(28, 20);
		world.Get<Minimap>().refreshInterval = 1.0e9f;
		registry = &world.Get<Registry>();
		resources = &world.Get<ResourceSystem>();
		map = &world.Get<TileMap>();
		occ = &world.Get<OccupancyGrid>();
		nodes = &world.Get<ResourceNodes>();
		factory = &world.Get<UnitFactory>();
		ai = &world.GetKeyed<AICommander>("ai");
		allyAI = &world.GetKeyed<AICommander>("ally");
		enemyAI2 = &world.GetKeyed<AICommander>("enemy2");
		skirmish = SkirmishWorld{ registry,
								  resources,
								  map,
								  occ,
								  &world.Get<FogOfWar>(),
								  nodes,
								  &world.GetKeyed<ProductionQueue>("bootcamp"),
								  &world.GetKeyed<ProductionQueue>("workshop"),
								  factory,
								  ai,
								  allyAI,
								  enemyAI2,
								  &camera };
		worldState = WorldState{ registry, resources, map, &camera, nodes,
								 &world.Get<FogOfWar>(), occ };
		input.emplace(*registry, *map, *occ, *nodes, camera, world.Get<Minimap>(),
					  engine.Get<InputManager>(), engine.Get<Audio>(), settings, *resources);
		sim.emplace(world, engine, menu, worldState, *input, sandboxMode, worldIs2v2,
					shakeTrauma, lastOutcomeState);
	}
};

void RunFullStepPerf()
{
	const std::string mapPath = ShippedMap("twin_falls_2v2.map");
	CC_CHECK(!mapPath.empty());
	if (mapPath.empty())
	{
		return;
	}

	FullStepFixture fx;
	CC_CHECK(BuildSkirmish(fx.skirmish, mapPath, AIDifficulty::Medium));

	const UnitType mix[] = {
		UnitType::RifleInfantry, UnitType::LightTank, UnitType::Artillery, UnitType::AntiArmorInfantry
	};

	int existing = 0;
	fx.registry->Each<Unit>([&](Entity, const Unit &) { ++existing; });
	constexpr int kTotalUnits = 200;
	const int add = (existing < kTotalUnits) ? (kTotalUnits - existing) : 0;

	const int width = fx.map->Width();
	const int height = fx.map->Height();
	const int totalTiles = width * height;
	std::vector<char> taken(static_cast<std::size_t>(totalTiles), 0);
	auto tileIndex = [width](cc::IVec2 tile) {
		return static_cast<std::size_t>(tile.y) * static_cast<std::size_t>(width) +
			   static_cast<std::size_t>(tile.x);
	};
	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			const cc::IVec2 tile{ x, y };
			if (fx.map->IsBlocked(tile) || fx.occ->GetBuilding(tile) != kOccEmpty ||
				fx.occ->GetUnit(tile).entity != kOccEmpty)
			{
				taken[tileIndex(tile)] = 1;
			}
		}
	}
	fx.registry->Each<Unit>([&](Entity, const Unit &unit) {
		const cc::IVec2 anchor = cc::WorldToTile(cc::ToGlm(unit.position));
		for (int dy = 0; dy < unit.footprintHeight; ++dy)
		{
			for (int dx = 0; dx < unit.footprintWidth; ++dx)
			{
				const cc::IVec2 tile{ anchor.x + dx, anchor.y + dy };
				if (fx.map->InBounds(tile))
				{
					taken[tileIndex(tile)] = 1;
				}
			}
		}
	});

	std::vector<cc::IVec2> slots(static_cast<std::size_t>(add), cc::IVec2{ -1, -1 });
	auto assignSlot = [&](int k) -> bool {
		const cc::IVec2 fp = UnitFootprint(mix[k % 4]);
		const int offset = (k * 131) % totalTiles;
		for (int step = 0; step < totalTiles; ++step)
		{
			const int linear = (offset + step) % totalTiles;
			const cc::IVec2 anchor{ linear % width, linear / width };
			bool free = true;
			for (int dy = 0; dy < fp.y && free; ++dy)
			{
				for (int dx = 0; dx < fp.x && free; ++dx)
				{
					const cc::IVec2 tile{ anchor.x + dx, anchor.y + dy };
					if (!fx.map->InBounds(tile) || taken[tileIndex(tile)] != 0)
					{
						free = false;
					}
				}
			}
			if (!free)
			{
				continue;
			}
			for (int dy = 0; dy < fp.y; ++dy)
			{
				for (int dx = 0; dx < fp.x; ++dx)
				{
					taken[tileIndex(cc::IVec2{ anchor.x + dx, anchor.y + dy })] = 1;
				}
			}
			slots[static_cast<std::size_t>(k)] = anchor;
			return true;
		}
		return false;
	};
	int placed = 0;
	for (int pass = 0; pass < 2; ++pass)
	{
		for (int k = 0; k < add; ++k)
		{
			const cc::IVec2 fp = UnitFootprint(mix[k % 4]);
			const bool big = fp.x * fp.y > 1;
			if ((pass == 0) != big)
			{
				continue;
			}
			if (assignSlot(k))
			{
				++placed;
			}
		}
	}
	CC_CHECK(placed == add);

	std::vector<Entity> spawnedIds(static_cast<std::size_t>(add), kInvalidEntity);
	int badSpawns = 0;
	for (int k = 0; k < add; ++k)
	{
		const cc::IVec2 slot = slots[static_cast<std::size_t>(k)];
		if (slot.x < 0 || slot.y < 0)
		{
			++badSpawns;
			continue;
		}
		const UnitType type = mix[k % 4];
		const TeamId team = (k % 2) == 0 ? kPlayerTeam : kEnemyTeam;
		const Entity id = fx.factory->SpawnPrepaid(
			type, team,
			cc::ToRaylib(cc::TileToWorld(static_cast<float>(slot.x), static_cast<float>(slot.y))));
		Unit *unit = id != kInvalidEntity ? fx.registry->Get<Unit>(id) : nullptr;
		if (unit == nullptr)
		{
			++badSpawns;
			continue;
		}
		spawnedIds[static_cast<std::size_t>(k)] = id;
	}
	CC_CHECK(badSpawns == 0);

	fx.occ->ReleaseAllUnitFootprints();
	int reservedUnits = 0;
	fx.registry->Each<Unit>([&](Entity id, const Unit &unit) {
		if (unit.health <= 0.0f)
		{
			return;
		}
		const cc::IVec2 anchor = cc::WorldToTile(cc::ToGlm(unit.position));
		const int expected = unit.footprintWidth * unit.footprintHeight;
		const int reserved = fx.occ->ReserveFootprintOwned(
			anchor, unit.footprintWidth, unit.footprintHeight, id, fx.registry->Generation(id));
		CC_CHECK(reserved == expected);
		++reservedUnits;
	});
	CC_CHECK(reservedUnits == kTotalUnits);

	for (int k = 0; k < add; ++k)
	{
		const Entity id = spawnedIds[static_cast<std::size_t>(k)];
		Unit *unit = id != kInvalidEntity ? fx.registry->Get<Unit>(id) : nullptr;
		if (unit == nullptr)
		{
			continue;
		}
		const cc::IVec2 slot = slots[static_cast<std::size_t>(k)];
		cc::IVec2 goal{ width - 1 - slot.x, height - 1 - slot.y };
		goal = NearestFreeFootprintTile(*fx.map, fx.occ, goal, unit->footprintWidth,
										unit->footprintHeight);
		IssueAttackMoveOrderFootprint(
			*unit, MakeOrderContext(*fx.registry, id, *fx.map, fx.occ),
			cc::ToRaylib(cc::TileToWorld(static_cast<float>(goal.x), static_cast<float>(goal.y))));
	}

	int unitCount = 0;
	fx.registry->Each<Unit>([&](Entity, const Unit &) { ++unitCount; });
	CC_CHECK(unitCount == kTotalUnits);

	auto countAlive = [&]() {
		int alive = 0;
		fx.registry->Each<Unit>([&](Entity, const Unit &unit) {
			if (unit.health > 0.0f)
			{
				++alive;
			}
		});
		return alive;
	};
	const int aliveBefore = countAlive();
	constexpr int kFrames = 600;
	constexpr float kDt = 1.0f / 60.0f;
	std::vector<double> samples;
	samples.reserve(kFrames);
	double totalMs = 0.0;
	double maxMs = 0.0;
	for (int f = 0; f < kFrames; ++f)
	{
		const auto start = std::chrono::steady_clock::now();
		fx.sim->Step(kDt);
		const double ms =
			std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
				.count();
		samples.push_back(ms);
		totalMs += ms;
		if (ms > maxMs)
		{
			maxMs = ms;
		}
	}
	const int aliveAfter = countAlive();
	std::sort(samples.begin(), samples.end());
	const int rank = (95 * kFrames + 99) / 100;
	const double p95 = samples[static_cast<std::size_t>(rank - 1)];
	const double mean = totalMs / kFrames;
	std::printf(
		"perf: full-step 2v2 AI (%d units, %d frames): total %.0f ms, mean %.3f ms/step, "
		"p95 %.3f ms/step, max %.3f ms/step, alive %d -> %d\n",
		unitCount, kFrames, totalMs, mean, p95, maxMs, aliveBefore, aliveAfter);

	CC_CHECK(totalMs < 60000.0);
}

} // namespace

void RunPerfTests()
{
	Registry registry;
	ResourceSystem resources;
	resources.AddIron(1000000);
	resources.AddOil(1000000);
	EventDispatcher events;
	UnitFactory factory(registry, resources, events);
	TileMap map(40, 30);

	const UnitType mix[] = {
		UnitType::RifleInfantry, UnitType::LightTank, UnitType::Artillery, UnitType::AntiArmorInfantry
	};
	for (int i = 0; i < 200; ++i)
	{
		const cc::Vec2 corner = cc::TileToWorld(i % 40, (i / 40) % 30);
		factory.Spawn(mix[i % 4], (i % 2) == 0 ? kPlayerTeam : kEnemyTeam,
					  cc::ToRaylib(corner));
	}
	CC_CHECK(registry.EntityCount() == 200);

	constexpr float kDt = 1.0f / 60.0f;
	constexpr int kFrames = 600;
	const auto start = std::chrono::steady_clock::now();
	for (int f = 0; f < kFrames; ++f)
	{
		registry.Each<Unit>([&](Entity id, Unit &unit) { UpdateUnit(id, registry, map, kDt); });
		std::vector<Entity> dead;
		registry.Each<Unit>([&](Entity id, const Unit &unit) {
			if (unit.health <= 0.0f)
			{
				dead.push_back(id);
			}
		});
		for (Entity id : dead)
		{
			factory.DestroyUnit(id);
		}
	}
	const double ms =
		std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	std::printf("perf: 200 units x %d frames: %.0f ms (%.3f ms/frame)\n", kFrames, ms,
				ms / kFrames);

	// Budget: 5s total (~8x the observed ~0.66s in Debug) — sim cost stays
	// an order of magnitude inside the 16.7ms frame budget at 60 FPS.
	CC_CHECK(ms < 5000.0);

	RunFullStepPerf();
}
