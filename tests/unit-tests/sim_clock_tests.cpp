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

std::string RunDeterminismFixture(const std::string &savePath)
{
	Fixture fx;
	TileMap &map = *fx.map;
	PlaceBuilding(*fx.registry, map, BuildingType::Bootcamp, kPlayerTeam, 2, 2);
	UpdateBuildingConstruction(*fx.registry, 20.0f);
	fx.nodes->SpawnNode(map, ResourceKind::Iron, { 10, 10 }, 5000.0f, 60.0f);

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
	for (const SpawnSpec &spec : specs)
	{
		const Entity id = fx.factory->SpawnPrepaid(
			spec.type, spec.team,
			cc::ToRaylib(cc::TileToWorld(spec.tileX, spec.tileY)));
		if (id == kInvalidEntity)
		{
			continue;
		}
		Unit *unit = fx.registry->Get<Unit>(id);
		if (unit == nullptr)
		{
			continue;
		}
		IssueAttackMoveOrder(*unit, GetOrders(*fx.registry, id), GetMover(*fx.registry, id), map,
							 cc::ToRaylib(cc::TileToWorld(spec.goalX, spec.goalY)));
	}

	constexpr int kSteps = 120;
	for (int i = 0; i < kSteps; ++i)
	{
		fx.sim->Step(SimClock::StepSeconds());
	}
	SaveWorld(fx.worldState, savePath);
	std::ifstream in(savePath, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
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
		const std::string pathA = (dir / "cc_simclock_det_a.ccpb").string();
		const std::string pathB = (dir / "cc_simclock_det_b.ccpb").string();
		const std::string bytesA = RunDeterminismFixture(pathA);
		const std::string bytesB = RunDeterminismFixture(pathB);
		CC_CHECK(!bytesA.empty());
		CC_CHECK(bytesA == bytesB);
		std::error_code ec;
		std::filesystem::remove(pathA, ec);
		std::filesystem::remove(pathB, ec);
	}
}
