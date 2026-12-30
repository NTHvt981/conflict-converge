#include "test_harness.h"

#include "units/AICommander.h"
#include "app/data/Art.h"
#include "app/data/Audio.h"
#include "core/Event.h"
#include "economy/Building.h"
#include "world/FogOfWar.h"
#include "app/ui/GameCamera.h"
#include "core/MathUtils.h"
#include "app/match/Menu.h"
#include "app/ui/Minimap.h"
#include "economy/Nodes.h"
#include "app/ui/Pings.h"
#include "app/ui/Vfx.h"
#include "economy/Production.h"
#include "core/PlayingInput.h"
#include "core/Registry.h"
#include "economy/ResourceSystem.h"
#include "app/save/SaveGame.h"
#include "core/SimClock.h"
#include "core/Simulation.h"
#include "core/Subsystem.h"
#include "world/TileMap.h"
#include "units/Extensions.h"
#include "units/Unit.h"
#include "units/UnitFactory.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace
{

struct Fixture
{
	Subsystems world;
	Subsystems engine;
	MenuFlow menu;
	GameCamera camera;
	WorldState worldState{};
	MenuSettings settings;
	bool sandboxMode = true;
	bool worldIs2v2 = false;
	float shakeTrauma = 0.0f;
	MenuState lastOutcomeState = MenuState::Playing;
	std::optional<PlayingInput> input;
	std::optional<Simulation> sim;

	Registry *registry = nullptr;
	ResourceSystem *resources = nullptr;
	TileMap *map = nullptr;
	OccupancyGrid *occ = nullptr;
	ResourceNodes *nodes = nullptr;
	UnitFactory *factory = nullptr;

	Fixture()
	{
		engine.Add<Art>();
		engine.Add<Audio>();
		engine.Add<EventDispatcher>();
		engine.Add<InputManager>();
		world.Add<Registry>();
		world.Add<ResourceSystem>();
		world.Add<TileMap>(20, 15);
		world.Add<OccupancyGrid>(20, 15);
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
		world.Get<FogOfWar>().Resize(20, 15);
		world.Get<Minimap>().refreshInterval = 1.0e9f;
		registry = &world.Get<Registry>();
		resources = &world.Get<ResourceSystem>();
		map = &world.Get<TileMap>();
		occ = &world.Get<OccupancyGrid>();
		nodes = &world.Get<ResourceNodes>();
		factory = &world.Get<UnitFactory>();
		worldState = WorldState{ registry, resources, map, &camera, nodes,
								 &world.Get<FogOfWar>(), occ };
		input.emplace(*registry, *map, *occ, *nodes, camera, world.Get<Minimap>(),
					  engine.Get<InputManager>(), engine.Get<Audio>(), settings, *resources);
		sim.emplace(world, engine, menu, worldState, *input, sandboxMode, worldIs2v2,
					shakeTrauma, lastOutcomeState);
	}
};

constexpr int kTargetSteps = 120;

struct DeterminismResult
{
	std::string baselineBytes;
	std::string finalBytes;
	int steps = 0;
};

bool ReadFileBytes(const std::string &path, std::string &bytes)
{
	std::ifstream in(path, std::ios::binary);
	if (!in.is_open())
	{
		return false;
	}
	bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	return !in.bad();
}

DeterminismResult RunDeterminismFixture(const std::vector<double> &frameTimes,
										const std::string &baselinePath,
										const std::string &finalPath)
{
	DeterminismResult result;
	Fixture fx;
	TileMap &map = *fx.map;
	const Entity bootcamp =
		PlaceBuilding(*fx.registry, map, BuildingType::Bootcamp, kPlayerTeam, 2, 2);
	const bool bootcampOk = bootcamp != kInvalidEntity;
	CC_CHECK(bootcampOk);
	if (!bootcampOk)
	{
		return result;
	}
	UpdateBuildingConstruction(*fx.registry, 20.0f);
	const bool nodeSpawned =
		fx.nodes->SpawnNode(map, ResourceKind::Iron, { 10, 10 }, 5000.0f, 60.0f);
	CC_CHECK(nodeSpawned);
	if (!nodeSpawned)
	{
		return result;
	}

	struct SpawnSpec
	{
		UnitType type;
		TeamId team;
		float tileX;
		float tileY;
		float goalX;
		float goalY;
	};
	const SpawnSpec specs[] = {
		{ UnitType::RifleInfantry, kPlayerTeam, 7.0f, 7.0f, 17.0f, 13.0f },
		{ UnitType::LightTank, kPlayerTeam, 8.0f, 8.0f, 17.0f, 13.0f },
		{ UnitType::RifleInfantry, kEnemyTeam, 15.0f, 8.0f, 2.0f, 3.0f },
		{ UnitType::LightTank, kEnemyTeam, 14.0f, 7.0f, 2.0f, 3.0f },
	};
	int spawned = 0;
	for (const SpawnSpec &spec : specs)
	{
		const Entity id = fx.factory->SpawnPrepaid(
			spec.type, spec.team,
			cc::ToRaylib(cc::TileToWorld(spec.tileX, spec.tileY)));
		const bool entityOk = id != kInvalidEntity;
		CC_CHECK(entityOk);
		if (!entityOk)
		{
			return result;
		}
		Unit *unit = fx.registry->Get<Unit>(id);
		const bool unitOk = unit != nullptr;
		CC_CHECK(unitOk);
		if (!unitOk)
		{
			return result;
		}
		++spawned;
		IssueAttackMoveOrder(*unit, GetOrders(*fx.registry, id), GetMover(*fx.registry, id), map,
							 cc::ToRaylib(cc::TileToWorld(spec.goalX, spec.goalY)));
	}
	CC_CHECK(spawned == 4);
	if (spawned != 4)
	{
		return result;
	}

	const bool baselineSaved = SaveWorld(fx.worldState, baselinePath);
	CC_CHECK(baselineSaved);
	if (!baselineSaved)
	{
		return result;
	}
	const bool baselineRead = ReadFileBytes(baselinePath, result.baselineBytes);
	CC_CHECK(baselineRead);
	if (!baselineRead)
	{
		return result;
	}

	SimClock clock;
	int totalSteps = 0;
	bool cadenceOk = true;
	for (double frameSeconds : frameTimes)
	{
		const int steps = clock.Advance(frameSeconds);
		if (steps < 0 || steps > SimClock::kMaxStepsPerFrame)
		{
			cadenceOk = false;
		}
		for (int i = 0; i < steps; ++i)
		{
			fx.sim->Step(SimClock::StepSeconds());
		}
		totalSteps += steps;
	}
	CC_CHECK(cadenceOk);
	if (!cadenceOk)
	{
		return result;
	}
	result.steps = totalSteps;

	const bool finalSaved = SaveWorld(fx.worldState, finalPath);
	CC_CHECK(finalSaved);
	if (!finalSaved)
	{
		return result;
	}
	const bool finalRead = ReadFileBytes(finalPath, result.finalBytes);
	CC_CHECK(finalRead);
	return result;
}

} // namespace

void RunSimClockTests()
{
	{
		SimClock clock;
		bool oneEach = true;
		for (int i = 0; i < 120; ++i)
		{
			if (clock.Advance(1.0 / 60.0) != 1)
			{
				oneEach = false;
			}
		}
		CC_CHECK(oneEach);
		CC_CHECK(clock.Alpha() == 0.0);
	}
	{
		SimClock clock;
		int totalSteps = 0;
		bool ok = true;
		for (int i = 0; i < 1440; ++i)
		{
			const int steps = clock.Advance(1.0 / 144.0);
			if (steps < 0 || steps > 1)
			{
				ok = false;
			}
			totalSteps += steps;
		}
		CC_CHECK(ok);
		CC_CHECK(totalSteps >= 599 && totalSteps <= 601);
		CC_CHECK(clock.Alpha() >= 0.0 && clock.Alpha() < 1.0);
	}
	{
		SimClock clock;
		CC_CHECK(clock.Advance(1.0 / 30.0) == 2);
		CC_CHECK(clock.Alpha() == 0.0);
	}
	{
		SimClock clock;
		CC_CHECK(clock.Advance(10.0) == 4);
		CC_CHECK(clock.Alpha() < 1.0);
		CC_CHECK(clock.Advance(1.0 / 60.0) == 1);
		CC_CHECK(clock.Alpha() < 1.0);
	}
	{
		SimClock clock;
		CC_CHECK(clock.Advance(1.0 / 60.0) == 1);
		bool noneWhilePaused = true;
		for (int i = 0; i < 300; ++i)
		{
			if (clock.Advance(0.0) != 0)
			{
				noneWhilePaused = false;
			}
		}
		CC_CHECK(noneWhilePaused);
		CC_CHECK(clock.Advance(1.0 / 60.0) == 1);
	}
	{
		SimClock clock;
		CC_CHECK(clock.Advance(1.0 / 120.0) == 0);
		CC_CHECK(clock.Alpha() > 0.0 && clock.Alpha() < 1.0);
		clock.Reset();
		CC_CHECK(clock.Alpha() == 0.0);
		CC_CHECK(clock.Advance(1.0 / 60.0) == 1);
		CC_CHECK(clock.Alpha() == 0.0);
	}
	{
		SimClock clock;
		CC_CHECK(clock.Advance(-1.0) == 0);
		CC_CHECK(clock.Alpha() == 0.0);
		CC_CHECK(clock.Advance(1.0 / 60.0) == 1);
	}
	{
		const std::filesystem::path dir = std::filesystem::temp_directory_path();
		const std::string baseA = (dir / "cc_simclock_det_a_base.ccpb").string();
		const std::string pathA = (dir / "cc_simclock_det_a.ccpb").string();
		const std::string baseB = (dir / "cc_simclock_det_b_base.ccpb").string();
		const std::string pathB = (dir / "cc_simclock_det_b.ccpb").string();
		const std::string baseC = (dir / "cc_simclock_det_c_base.ccpb").string();
		const std::string pathC = (dir / "cc_simclock_det_c.ccpb").string();
		const std::vector<double> cadenceA(120, 1.0 / 60.0);
		const std::vector<double> cadenceB(240, 1.0 / 120.0);
		const std::vector<double> cadenceC(60, 1.0 / 30.0);

		const DeterminismResult resultA = RunDeterminismFixture(cadenceA, baseA, pathA);
		const DeterminismResult resultB = RunDeterminismFixture(cadenceB, baseB, pathB);
		const DeterminismResult resultC = RunDeterminismFixture(cadenceC, baseC, pathC);

		CC_CHECK(!resultA.baselineBytes.empty());
		CC_CHECK(!resultA.finalBytes.empty());
		CC_CHECK(resultA.steps == kTargetSteps);
		CC_CHECK(resultA.finalBytes != resultA.baselineBytes);
		CC_CHECK(!resultB.baselineBytes.empty());
		CC_CHECK(!resultB.finalBytes.empty());
		CC_CHECK(resultB.steps == kTargetSteps);
		CC_CHECK(resultB.finalBytes != resultB.baselineBytes);
		CC_CHECK(!resultC.baselineBytes.empty());
		CC_CHECK(!resultC.finalBytes.empty());
		CC_CHECK(resultC.steps == kTargetSteps);
		CC_CHECK(resultC.finalBytes != resultC.baselineBytes);
		CC_CHECK(resultA.finalBytes == resultB.finalBytes);
		CC_CHECK(resultA.finalBytes == resultC.finalBytes);

		const std::string tempPaths[] = { baseA, pathA, baseB, pathB, baseC, pathC };
		std::error_code ec;
		for (const std::string &path : tempPaths)
		{
			std::filesystem::remove(path, ec);
		}
	}
}
