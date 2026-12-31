#include "units/Unit.h"

#include "units/UnitInternal.h"
#include "units/Combat.h"
#include "units/Extensions.h"
#include "world/FogOfWar.h"
#include "core/MathUtils.h"
#include "world/Pathfinder.h"
#include "units/Targeting.h"
#include "world/TileMap.h"
#include "economy/Building.h"
#include "units/UnitStats.h"
#include <unordered_map>
#include "app/data/UnitConfig.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include "units/UnitTypeInfo.h"
#include "world/MapFile.h"

namespace
{

bool ReissueDriverOrder(Unit &unit, Mover &mover, TileMap &map, OccupancyGrid *occ, Vector2 dest,
						Entity self, Registry &registry)
{
	const OrderContext ctx = MakeOrderContext(registry, self, map, occ);
	const cc::IVec2 wantTile = cc::WorldToTile(cc::ToGlm(dest));
	const cc::IVec2 goalTile =
		(occ != nullptr) ? NearestEnterableTile(map, *occ, wantTile, unit.footprintWidth,
												unit.footprintHeight, self, ctx.selfGen)
						 : wantTile;
	if (mover.hasPath && cc::WorldToTile(cc::ToGlm(mover.moveTarget)) == goalTile)
	{
		return false;
	}
	if (ctx.occ != nullptr)
	{
		IssuePathOrderFootprint(unit, ctx, dest);
	}
	else
	{
		IssuePathOrder(unit, ctx.orders, ctx.mover, ctx.map, dest);
	}
	return true;
}

}

constexpr float kLoadRange = 2.0f * cc::TILE_SIZE;

constexpr float kRepairRange = 2.0f * cc::TILE_SIZE;
constexpr float kRepairRate = 15.0f;

void UpdateUnit(Entity self, Registry &registry, TileMap &map, float dtSeconds,
				const FogOfWar *fog, OccupancyGrid *occ,
				const std::unordered_map<Entity, float> *reserved)
{
	Unit *unit = registry.Get<Unit>(self);
	if (unit == nullptr || unit->health <= 0.0f)
	{
		return;
	}
	if (IsEmbarked(registry, self))
	{
		return; // inside a carrier: no cooldowns, orders, or attacks
	}
	Orders &orders = GetOrders(registry, self);
	Mover &mover = GetMover(registry, self);
	CombatState &combat = GetCombatState(registry, self);
	const OrderContext ctx = MakeOrderContext(registry, self, map, occ);

	if (combat.cooldown > 0.0f)
	{
		combat.cooldown -= dtSeconds;
		if (combat.cooldown < 0.0f)
		{
			combat.cooldown = 0.0f;
		}
	}
	if (combat.hitFlashTime > 0.0f)
	{
		combat.hitFlashTime -= dtSeconds;
		if (combat.hitFlashTime < 0.0f)
		{
			combat.hitFlashTime = 0.0f;
		}
	}

	if (unit->type == UnitType::Engineer && orders.autoRepair && !orders.hasRepairOrder &&
		!mover.hasMoveOrder && !mover.hasPath && !orders.hasLoadOrder && !orders.hasUnloadOrder &&
		!orders.hasPatrol && orders.orderQueue.empty() && combat.target == kInvalidEntity)
	{
		AcquireAutoRepair(registry, self, *unit, orders);
	}
	if (orders.hasRepairOrder)
	{
		Vector2 aim = {};
		const bool healing = unit->type == UnitType::Medic;
		if (!(healing ? HealAim(registry, *unit, orders.repairTarget, aim)
					  : RepairAim(registry, *unit, orders.repairTarget, aim)))
		{
			orders.hasRepairOrder = false;
			orders.repairTarget = kInvalidEntity;
			OnOrderFinished(*unit, ctx);
		}
		else if (glm::distance(cc::ToGlm(unit->position), cc::ToGlm(aim)) > kRepairRange)
		{
			const cc::IVec2 goalTile = RepairApproachTile(map, cc::WorldToTile(cc::ToGlm(aim)));
			ReissueDriverOrder(*unit, mover, map, occ,
							   cc::ToRaylib(cc::TileToWorld(goalTile.x, goalTile.y)), self,
							   registry);
			UpdateUnitMovement(*unit, ctx, combat, EffectiveSpeed(*unit, mover), dtSeconds);
			unit->state = UnitState::Moving;
			return;
		}
		else
		{
			const float step = kRepairRate * dtSeconds;
			if (Unit *patient = registry.Get<Unit>(orders.repairTarget))
			{
				const float max = BaseStats(patient->type).health;
				patient->health = patient->health + step >= max ? max : patient->health + step;
			}
			else if (Building *site = registry.Get<Building>(orders.repairTarget))
			{
				site->health =
					site->health + step >= site->maxHealth ? site->maxHealth : site->health + step;
			}
			unit->state = UnitState::Idle;
			unit->velocity = { 0.0f, 0.0f };
			return;
		}
	}

	if (orders.hasLoadOrder)
	{
		if (!CanLoadTarget(registry, self, *unit, orders.loadTarget))
		{
			orders.hasLoadOrder = false;
			orders.loadTarget = kInvalidEntity;
			OnOrderFinished(*unit, ctx);
			return;
		}
		const Unit *rider = registry.Get<Unit>(orders.loadTarget);
		if (rider != nullptr &&
			glm::distance(cc::ToGlm(unit->position), cc::ToGlm(rider->position)) > kLoadRange)
		{
			ReissueDriverOrder(*unit, mover, map, occ, rider->position, self, registry);
			UpdateUnitMovement(*unit, ctx, combat, EffectiveSpeed(*unit, mover), dtSeconds);
			unit->state = UnitState::Moving;
			return;
		}
		BoardTransport(registry, self, orders.loadTarget);
		orders.hasLoadOrder = false;
		orders.loadTarget = kInvalidEntity;
		unit->state = UnitState::Idle;
		unit->velocity = { 0.0f, 0.0f };
		OnOrderFinished(*unit, ctx);
		return;
	}

	if (orders.hasUnloadOrder)
	{
		const Cargo *cargo = registry.Get<Cargo>(self);
		if (cargo == nullptr || cargo->passengers.empty())
		{
			orders.hasUnloadOrder = false;
			OnOrderFinished(*unit, ctx);
			return;
		}
		if (glm::distance(cc::ToGlm(unit->position), cc::ToGlm(orders.unloadPos)) > kLoadRange)
		{
			ReissueDriverOrder(*unit, mover, map, occ, orders.unloadPos, self, registry);
			UpdateUnitMovement(*unit, ctx, combat, EffectiveSpeed(*unit, mover), dtSeconds);
			unit->state = UnitState::Moving;
			return;
		}
		UnloadTransport(registry, map, self, orders.unloadPos);
		orders.hasUnloadOrder = false;
		unit->state = UnitState::Idle;
		unit->velocity = { 0.0f, 0.0f };
		OnOrderFinished(*unit, ctx);
		return;
	}

	if (orders.hasAttackGroundOrder)
	{
		const float dist =
			glm::distance(cc::ToGlm(unit->position), cc::ToGlm(orders.attackGroundPos));
		if (dist > static_cast<float>(unit->attackRange))
		{
			ReissueDriverOrder(*unit, mover, map, occ, orders.attackGroundPos, self, registry);
			UpdateUnitMovement(*unit, ctx, combat, EffectiveSpeed(*unit, mover), dtSeconds);
			unit->state = UnitState::Moving;
			return;
		}
		unit->state = UnitState::Attacking;
		unit->velocity = { 0.0f, 0.0f };
		if (combat.phase == AttackPhase::Ready &&
			!TurretAimed(registry, self, unit->position, orders.attackGroundPos, dtSeconds))
		{
			return; // traversing: visible aim, no free hits
		}
		TurretAimed(registry, self, unit->position, orders.attackGroundPos, dtSeconds);
		UpdateAttackPhases(*unit, combat, dtSeconds, [&] {
			ResolveStrikeGround(registry, self, *unit, combat, orders.attackGroundPos);
		});
		return;
	}

	if (mover.hasMoveOrder || mover.hasPath)
	{
		if (orders.attackMove)
		{
			combat.target = AcquireTarget(registry, self, fog, reserved);
			if (combat.target == kInvalidEntity)
			{
				combat.target = AcquireBuildingTarget(registry, self, fog);
			}
			if (combat.target != kInvalidEntity &&
				ValidateTarget(registry, *unit, combat.target, fog))
			{
				if (EngageTarget(self, *unit, combat, registry, map, combat.target, fog, dtSeconds))
				{
					return;
				}
				if (ctx.occ != nullptr)
				{
					IssuePathOrderFootprint(*unit, ctx,
											TargetPosition(registry, combat.target));
				}
				else
				{
					IssuePathOrder(*unit, ctx.orders, ctx.mover, ctx.map,
								   TargetPosition(registry, combat.target));
				}
				UpdateUnitMovement(*unit, ctx, combat, EffectiveSpeed(*unit, mover), dtSeconds);
				unit->state = UnitState::Moving;
				return;
			}
			combat.target = kInvalidEntity;
			ReissueDriverOrder(*unit, mover, map, occ, orders.attackMoveDest, self, registry);
		}
		if (combat.target != kInvalidEntity)
		{
			if (!ValidateTarget(registry, *unit, combat.target, fog))
			{
				LoseTarget(*unit, combat);
			}
			else if (EngageTarget(self, *unit, combat, registry, map, combat.target, fog,
								  dtSeconds))
			{
				StopMoving(*unit, mover);
				return;
			}
		}
				UpdateUnitMovement(*unit, ctx, combat, EffectiveSpeed(*unit, mover), dtSeconds);
		return;
	}

	if (combat.target != kInvalidEntity && !ValidateTarget(registry, *unit, combat.target, fog))
	{
		LoseTarget(*unit, combat);
	}
	if (combat.target == kInvalidEntity)
	{
		combat.target = AcquireTarget(registry, self, fog, reserved);
		if (combat.target != kInvalidEntity && orders.stance == Stance::Hold)
		{
			const Unit *sighting = registry.Get<Unit>(combat.target);
			if (sighting == nullptr || !InAttackRange(*unit, *sighting))
			{
				LoseTarget(*unit, combat);
			}
		}
	}
	if (combat.target == kInvalidEntity && orders.stance != Stance::Hold)
	{
		combat.target = AcquireBuildingTarget(registry, self, fog);
	}
	if (combat.target == kInvalidEntity)
	{
		if (orders.stance == Stance::Patrol && orders.hasPatrol && !mover.hasMoveOrder &&
			!mover.hasPath)
		{
			const Vector2 leg = orders.patrolToB ? orders.patrolB : orders.patrolA;
			orders.patrolToB = !orders.patrolToB;
			ReissueDriverOrder(*unit, mover, map, occ, leg, self, registry);
			unit->state = UnitState::Moving;
			return;
		}
		unit->state = UnitState::Idle;
		unit->velocity = { 0.0f, 0.0f };
		return;
	}

	if (EngageTarget(self, *unit, combat, registry, map, combat.target, fog, dtSeconds))
	{
		return;
	}
	if (orders.stance == Stance::Hold)
	{
		LoseTarget(*unit, combat);
		unit->state = UnitState::Idle;
		unit->velocity = { 0.0f, 0.0f };
		return;
	}

	ReissueDriverOrder(*unit, mover, map, occ, TargetPosition(registry, combat.target), self, registry);
	UpdateUnitMovement(*unit, ctx, combat, EffectiveSpeed(*unit, mover), dtSeconds);
}




void RunUnitMovementFrame(Registry &registry, TileMap &map, OccupancyGrid &occ,
						  const FogOfWar *fog, float dtSeconds)
{
	ResolveCrush(registry);

	occ.ReleaseAllUnitFootprints();

	registry.Each<Unit>([&](Entity id, Unit &unit) {
		if (unit.health <= 0.0f)
		{
			return;
		}

		if (IsEmbarked(registry, id))
		{
			return;
		}

		if (Mover* mover = registry.Get<Mover>(id); mover != nullptr)
		{
			if (mover->hasPath && unit.speed > 0)
			{
				const cc::IVec2 moveTargetAnchor = cc::WorldToTile(cc::ToGlm(mover->moveTarget));

				(void) occ.ReserveFootprintOwned(moveTargetAnchor, unit.footprintWidth, unit.footprintHeight, id,
					registry.Generation(id));

				return;
			}
		}

		const cc::IVec2 anchor = cc::WorldToTile(cc::ToGlm(unit.position));

		(void) occ.ReserveFootprintOwned(anchor, unit.footprintWidth, unit.footprintHeight, id,
			registry.Generation(id));
	});

	ReservedDamageMap reservedDamage;
	registry.Each<Unit>([&](Entity id, const Unit &unit) {
		const CombatState *combat = registry.Get<CombatState>(id);
		if (unit.health > 0.0f && combat != nullptr && combat->target != kInvalidEntity &&
			(combat->phase == AttackPhase::WindUp || combat->phase == AttackPhase::Recover))
		{
			reservedDamage[combat->target] += static_cast<float>(unit.attackPower);
		}
	});

	PumpYieldHandshake(registry, map, occ, dtSeconds);

	registry.Each<Unit>([&](Entity id, Unit &) {
		UpdateUnit(id, registry, map, dtSeconds, fog, &occ, &reservedDamage);
	});

	ResolveStackedUnits(registry, map, occ);
	UpdateProjectiles(registry, map, dtSeconds);
}

OrderContext MakeOrderContext(Registry &registry, Entity self, const TileMap &map,
							  const OccupancyGrid *occ)
{
	return OrderContext{ GetOrders(registry, self), GetMover(registry, self), map, occ, self,
						 registry.Generation(self) };
}

void IssueMoveOrder(Unit &unit, Orders &orders, Mover &mover, Vector2 worldTarget)
{
	mover.moveTarget = cc::ToRaylib(cc::SnapToTile(cc::ToGlm(worldTarget)));
	mover.hasMoveOrder = true;
	mover.blockedTime = 0.0f;
	mover.blockedRepaths = 0;
	ClearOrders(unit, orders, mover);
}

void IssueAttackMoveOrder(Unit &unit, Orders &orders, Mover &mover, const TileMap &map,
						  Vector2 worldTarget)
{
	ClearOrders(unit, orders, mover);
	IssuePathOrder(unit, orders, mover, map, worldTarget);
	orders.attackMove = true;
	orders.attackMoveDest = mover.moveTarget;
}

void IssueAttackMoveOrderFootprint(Unit &unit, const OrderContext &ctx, Vector2 worldTarget)
{
	ClearOrders(unit, ctx.orders, ctx.mover);
	IssuePathOrderFootprint(unit, ctx, worldTarget);
	ctx.orders.attackMove = true;
	ctx.orders.attackMoveDest = ctx.mover.moveTarget;
}

void SetStance(Unit &unit, Orders &orders, CombatState &combat, Stance stance)
{
	orders.stance = stance;
	if (stance != Stance::Patrol)
	{
		orders.hasPatrol = false;
	}
	if (stance == Stance::Hold)
	{
		LoseTarget(unit, combat);
	}
}

void IssuePatrolOrder(Unit &unit, Orders &orders, Mover &mover, const TileMap &map, Vector2 pointA,
					  Vector2 pointB)
{
	ClearOrders(unit, orders, mover);
	orders.stance = Stance::Patrol;
	orders.hasPatrol = true;
	orders.patrolA = cc::ToRaylib(cc::SnapToTile(cc::ToGlm(pointA)));
	orders.patrolB = cc::ToRaylib(cc::SnapToTile(cc::ToGlm(pointB)));
	orders.patrolToB = true;
	IssuePathOrder(unit, orders, mover, map, orders.patrolB);
}

void IssueRepairOrder(Unit &engineer, Orders &orders, Mover &mover, Entity target)
{
	if (engineer.type != UnitType::Engineer)
	{
		return;
	}
	StopMoving(engineer, mover);
	ClearOrders(engineer, orders, mover);
	orders.hasRepairOrder = true;
	orders.repairTarget = target;
}

void IssueHealOrder(Unit &medic, Orders &orders, Mover &mover, Entity target)
{
	if (medic.type != UnitType::Medic)
	{
		return;
	}
	StopMoving(medic, mover);
	ClearOrders(medic, orders, mover);
	orders.hasRepairOrder = true;
	orders.repairTarget = target;
}

void ClearOrders(Unit &unit, Orders &orders, Mover &mover)
{
	(void)unit;
	orders.attackMove = false;
	orders.hasPatrol = false;
	orders.hasRepairOrder = false;
	orders.repairTarget = kInvalidEntity;
	orders.hasAttackGroundOrder = false;
	orders.hasLoadOrder = false;
	orders.loadTarget = kInvalidEntity;
	orders.hasUnloadOrder = false;
	mover.speedCapPixelsPerSec = -1.0f;
	mover.yieldRequestBlocker = kInvalidEntity;
	mover.yieldRequestTile = { -1, -1 };
	mover.awaitingClearBlocker = kInvalidEntity;
	mover.awaitingClearTile = { -1, -1 };
	mover.awaitingClearTime = 0.0f;
	mover.yieldDeclined = kInvalidEntity;
}

void IssueAttackGroundOrder(Unit &unit, Orders &orders, Mover &mover, const TileMap &map,
							Vector2 worldPos)
{
	ClearOrders(unit, orders, mover);
	orders.hasAttackGroundOrder = true;
	orders.attackGroundPos = cc::ToRaylib(cc::SnapToTile(cc::ToGlm(worldPos)));
	IssuePathOrder(unit, orders, mover, map, orders.attackGroundPos);
}

void IssueAttackGroundOrderFootprint(Unit &unit, const OrderContext &ctx, Vector2 worldPos)
{
	ClearOrders(unit, ctx.orders, ctx.mover);
	ctx.orders.hasAttackGroundOrder = true;
	ctx.orders.attackGroundPos = cc::ToRaylib(cc::SnapToTile(cc::ToGlm(worldPos)));
	IssuePathOrderFootprint(unit, ctx, ctx.orders.attackGroundPos);
}

namespace
{

void DispatchQueuedOrder(Unit &unit, const OrderContext &ctx, const QueuedOrder &order)
{
	ClearOrders(unit, ctx.orders, ctx.mover);
	switch (order.kind)
	{
	case QueuedOrderKind::Move:
		if (ctx.occ != nullptr)
		{
			IssuePathOrderFootprint(unit, ctx, order.pointA);
		}
		else
		{
			IssuePathOrder(unit, ctx.orders, ctx.mover, ctx.map, order.pointA);
		}
		break;
	case QueuedOrderKind::AttackMove:
		if (ctx.occ != nullptr)
		{
			IssueAttackMoveOrderFootprint(unit, ctx, order.pointA);
		}
		else
		{
			IssueAttackMoveOrder(unit, ctx.orders, ctx.mover, ctx.map, order.pointA);
		}
		break;
	case QueuedOrderKind::Patrol:
		IssuePatrolOrder(unit, ctx.orders, ctx.mover, ctx.map, order.pointA, order.pointB);
		break;
	case QueuedOrderKind::Repair:
		if (unit.type == UnitType::Medic)
		{
			IssueHealOrder(unit, ctx.orders, ctx.mover, order.target);
		}
		else
		{
			IssueRepairOrder(unit, ctx.orders, ctx.mover, order.target);
		}
		break;
	case QueuedOrderKind::AttackGround:
		if (ctx.occ != nullptr)
		{
			IssueAttackGroundOrderFootprint(unit, ctx, order.pointA);
		}
		else
		{
			IssueAttackGroundOrder(unit, ctx.orders, ctx.mover, ctx.map, order.pointA);
		}
		break;
	case QueuedOrderKind::Load:
		IssueLoadOrder(unit, ctx.orders, ctx.mover, order.target);
		break;
	case QueuedOrderKind::Unload:
		IssueUnloadOrder(unit, ctx.orders, ctx.mover, ctx.map, order.pointA);
		break;
	case QueuedOrderKind::Count:
		break;
	}
}

}

void OnOrderFinished(Unit &unit, const OrderContext &ctx)
{
	if (ctx.orders.hasPatrol || ctx.orders.orderQueue.empty())
	{
		return;
	}
	const QueuedOrder next = ctx.orders.orderQueue.front();
	ctx.orders.orderQueue.erase(ctx.orders.orderQueue.begin());
	DispatchQueuedOrder(unit, ctx, next);
}

void OnOrderCancelled(Orders &orders)
{
	orders.orderQueue.clear();
}

void IssueOrEnqueue(Unit &unit, const OrderContext &ctx, bool shiftQueue, QueuedOrder order)
{
	if (!shiftQueue)
	{
		ctx.orders.orderQueue.clear();
		DispatchQueuedOrder(unit, ctx, order);
		return;
	}
	if (!ctx.mover.hasMoveOrder && !ctx.mover.hasPath && !ctx.orders.hasRepairOrder &&
		!ctx.orders.hasLoadOrder && !ctx.orders.hasUnloadOrder && !ctx.orders.hasPatrol &&
		ctx.orders.orderQueue.empty())
	{
		DispatchQueuedOrder(unit, ctx, order);
		return;
	}
	ctx.orders.orderQueue.push_back(order);
}

void UpdateAttack(Entity self, Registry &registry, Unit &attacker, CombatState &combat,
				  Entity targetId, float dtSeconds)
{
	// M3 strike dispatch: WindUp ends in launch for arcing units, not damage.
	UpdateAttackPhases(attacker, combat, dtSeconds,
					   [&] { ResolveStrike(registry, self, attacker, combat, targetId); });
}

namespace
{

// G1 turret: radians of aim tolerance before a turreted unit may open fire.
inline constexpr float kTurretAimTolerance = 0.15f;

float WrapAngle(float angle)
{
	constexpr float kPi = 3.141592653589793f;
	while (angle > kPi)
	{
		angle -= 2.0f * kPi;
	}
	while (angle < -kPi)
	{
		angle += 2.0f * kPi;
	}
	return angle;
}

bool LostToFog(const Unit &unit, const Unit &target, const FogOfWar *fog)
{
	return fog != nullptr && unit.type != UnitType::Artillery &&
		   !fog->IsVisible(unit.teamID, cc::WorldToTile(cc::ToGlm(target.position)));
}

}

// Units without turrets always aim true.
bool TurretAimed(Registry &registry, Entity self, Vector2 fromPos, Vector2 aimPos,
				 float dtSeconds)
{
	Turret *turret = registry.Get<Turret>(self);
	if (turret == nullptr)
	{
		return true;
	}
	const float desired =
		std::atan2(aimPos.y - fromPos.y, aimPos.x - fromPos.x);
	const float diff = WrapAngle(desired - turret->facing);
	const float step = std::clamp(diff, -turret->turnRate * dtSeconds,
								  turret->turnRate * dtSeconds);
	turret->facing = WrapAngle(turret->facing + step);
	return std::fabs(WrapAngle(desired - turret->facing)) <= kTurretAimTolerance;
}

void StopMoving(Unit &unit, Mover &mover)
{
	mover.hasMoveOrder = false;
	mover.hasPath = false;
	mover.path.clear();
	mover.pathNext = 0;
	unit.velocity = { 0.0f, 0.0f };
}

void LoseTarget(Unit &unit, CombatState &combat)
{
	(void)unit;
	combat.target = kInvalidEntity;
	combat.phase = AttackPhase::Ready;
	combat.phaseTime = 0.0f;
}

bool ValidateTarget(Registry &registry, const Unit &seeker, Entity id, const FogOfWar *fog)
{
	const bool seesThroughFog =
		(fog == nullptr) || seeker.type == UnitType::Artillery;
	if (Unit *target = registry.Get<Unit>(id))
	{
		if (target->health <= 0.0f || target->teamID == seeker.teamID ||
			IsEmbarked(registry, id) || LostToFog(seeker, *target, fog))
		{
			return false;
		}
		return true;
	}
	if (Building *building = registry.Get<Building>(id))
	{
		if (building->state != BuildingState::Operational || building->teamID == seeker.teamID)
		{
			return false;
		}
		return seesThroughFog ||
			   fog->IsVisible(seeker.teamID,
							  cc::WorldToTile(cc::ToGlm(BuildingCenter(*building))));
	}
	return false;
}

Vector2 TargetPosition(Registry &registry, Entity id)
{
	if (Unit *target = registry.Get<Unit>(id))
	{
		return target->position;
	}
	if (Building *building = registry.Get<Building>(id))
	{
		return BuildingCenter(*building);
	}
	return { 0.0f, 0.0f };
}

bool EngageTarget(Entity self, Unit &attacker, CombatState &combat, Registry &registry,
				  TileMap &map, Entity id, const FogOfWar *fog, float dtSeconds)
{
	if (!ValidateTarget(registry, attacker, id, fog))
	{
		return false;
	}
	if (Unit *target = registry.Get<Unit>(id))
	{
		if (!InAttackRange(attacker, *target))
		{
			TurretAimed(registry, self, attacker.position, target->position, dtSeconds);
			return false;
		}
		attacker.state = UnitState::Attacking;
		attacker.velocity = { 0.0f, 0.0f };
		if (combat.phase == AttackPhase::Ready &&
			!TurretAimed(registry, self, attacker.position, target->position, dtSeconds))
		{
			return true; // traversing: visible aim, no free hits
		}
		TurretAimed(registry, self, attacker.position, target->position, dtSeconds);
		UpdateAttack(self, registry, attacker, combat, id, dtSeconds);
		return true;
	}
	if (Building *building = registry.Get<Building>(id))
	{
		const Vector2 center = BuildingCenter(*building);
		if (glm::distance(cc::ToGlm(attacker.position), cc::ToGlm(center)) >
			static_cast<float>(attacker.attackRange))
		{
			return false;
		}
		attacker.state = UnitState::Attacking;
		attacker.velocity = { 0.0f, 0.0f };
		if (combat.phase == AttackPhase::Ready &&
			!TurretAimed(registry, self, attacker.position, center, dtSeconds))
		{
			return true; // traversing: visible aim, no free hits
		}
		TurretAimed(registry, self, attacker.position, center, dtSeconds);
		UpdateAttackPhases(attacker, combat, dtSeconds, [&] {
			ResolveBuildingAttack(attacker, combat, *building);
			if (building->health <= 0.0f)
			{
				DemolishBuilding(registry, map, id);
			}
		});
		return true;
	}
	return false;
}

Vector2 ResolvePlayerRetreatHome(Registry &registry)
{
	Vector2 armyCentroid = { 0.0f, 0.0f };
	int aliveCount = 0;
	registry.Each<Unit>([&](Entity, const Unit &unit) {
		if (unit.teamID == kPlayerTeam && unit.health > 0.0f)
		{
			armyCentroid.x += unit.position.x;
			armyCentroid.y += unit.position.y;
			++aliveCount;
		}
	});
	if (aliveCount > 0)
	{
		armyCentroid.x /= static_cast<float>(aliveCount);
		armyCentroid.y /= static_cast<float>(aliveCount);
	}

	Vector2 home = { 0.0f, 0.0f };
	Entity best = kInvalidEntity;
	Vector2 bestPos = {};
	float bestDistSq = -1.0f;
	registry.Each<Building>([&](Entity id, const Building &building) {
		if (building.teamID != kPlayerTeam || building.type != BuildingType::Base ||
			building.state != BuildingState::Operational)
		{
			return;
		}
		const cc::Vec2 corner = cc::TileToWorld(building.tileX, building.tileY);
		const Vector2 center = { corner.x + cc::kHalfTile, corner.y + cc::kHalfTile };
		const float dx = center.x - armyCentroid.x;
		const float dy = center.y - armyCentroid.y;
		const float distSq = dx * dx + dy * dy;
		if (bestDistSq < 0.0f || BetterCandidate(id, center, distSq, best, bestPos, bestDistSq))
		{
			best = id;
			bestPos = center;
			bestDistSq = distSq;
			home = center;
		}
	});
	return home;
}

void RetreatIfLowHP(Registry &registry, TileMap &map, OccupancyGrid *occ, Vector2 home,
					TeamId teamID, float healthFraction, bool onlyAutoRetreat)
{
	registry.Each<Unit>([&](Entity id, Unit &unit) {
		if (unit.teamID != teamID || unit.health <= 0.0f || unit.type == UnitType::Engineer)
		{
			return;
		}
		Orders &orders = GetOrders(registry, id);
		Mover &mover = GetMover(registry, id);
		if (onlyAutoRetreat && !orders.autoRetreat)
		{
			return;
		}
		const float maxHealth = BaseStats(unit.type).health;
		if (maxHealth <= 0.0f || unit.health >= healthFraction * maxHealth)
		{
			return;
		}
		const cc::IVec2 wantTile = cc::WorldToTile(cc::ToGlm(home));
		const cc::IVec2 goalTile =
			(occ != nullptr)
				? NearestEnterableTile(map, *occ, wantTile, unit.footprintWidth,
									   unit.footprintHeight, id, registry.Generation(id))
				: wantTile;
		if (orders.attackMove && mover.hasPath &&
			cc::WorldToTile(cc::ToGlm(mover.moveTarget)) == goalTile)
		{
			return;
		}
		if (occ != nullptr)
		{
			IssueAttackMoveOrderFootprint(unit, MakeOrderContext(registry, id, map, occ), home);
		}
		else
		{
			IssueAttackMoveOrder(unit, orders, mover, map, home);
		}
	});
}

void ResolveCrush(Registry &registry)
{
	std::vector<Entity> crushers;
	registry.Each<Unit>([&](Entity id, const Unit &unit) {
		if (unit.health > 0.0f && !IsEmbarked(registry, id) &&
			ActiveUnitConfig(unit.type).abilities.crushesFlesh)
		{
			crushers.push_back(id);
		}
	});
	for (const Entity crusherId : crushers)
	{
		const Unit *crusher = registry.Get<Unit>(crusherId);
		if (crusher == nullptr || crusher->health <= 0.0f)
		{
			continue;
		}
		registry.Each<Unit>([&](Entity victimId, Unit &victim) {
			if (victimId == crusherId || victim.health <= 0.0f ||
				victim.teamID == crusher->teamID || IsEmbarked(registry, victimId) ||
				!IsFleshUnit(victim.type))
			{
				return;
			}
			if (HitboxesOverlap(*crusher, victim))
			{
				victim.health = 0.0f;
			}
		});
	}
}

namespace
{

bool IsRepairableUnit(const Unit &unit)
{
	return unit.type == UnitType::IFV || unit.type == UnitType::Artillery ||
		   unit.type == UnitType::LightTank || unit.type == UnitType::HeavyTank;
}

bool IsHealableUnit(const Unit &unit)
{
	return unit.type == UnitType::RifleInfantry || unit.type == UnitType::AntiArmorInfantry ||
		   unit.type == UnitType::Engineer || unit.type == UnitType::PrototypeInfantry ||
		   unit.type == UnitType::Medic;
}

Vector2 RepairCandidatePos(const Registry &registry, Entity candidate)
{
	if (const Unit *unit = registry.Get<Unit>(candidate))
	{
		return unit->position;
	}
	if (const Building *building = registry.Get<Building>(candidate))
	{
		return BuildingCenter(*building);
	}
	return { 0.0f, 0.0f };
}

constexpr float kAutoRepairAcquireRange = 4.0f * cc::TILE_SIZE;

}

bool RepairAim(const Registry &registry, const Unit &engineer, Entity target, Vector2 &outPos)
{
	if (engineer.type != UnitType::Engineer)
	{
		return false;
	}
	if (const Unit *u = registry.Get<Unit>(target))
	{
		if (u->health <= 0.0f || u->teamID != engineer.teamID || !IsRepairableUnit(*u) ||
			IsEmbarked(registry, target))
		{
			return false;
		}
		if (u->health >= BaseStats(u->type).health)
		{
			return false;
		}
		outPos = u->position;
		return true;
	}
	if (const Building *b = registry.Get<Building>(target))
	{
		if (b->state != BuildingState::Operational || b->teamID != engineer.teamID)
		{
			return false;
		}
		if (b->health >= b->maxHealth)
		{
			return false;
		}
		outPos = BuildingCenter(*b);
		return true;
	}
	return false;
}

bool CanRepairTarget(const Registry &registry, const Unit &engineer, Entity target)
{
	Vector2 aim = {};
	return RepairAim(registry, engineer, target, aim);
}

void AcquireAutoRepair(Registry &registry, Entity self, const Unit &engineer, Orders &orders)
{
	Entity best = kInvalidEntity;
	Vector2 bestAim = {};
	float bestDist = kAutoRepairAcquireRange;
	auto consider = [&](Entity candidate) {
		if (candidate == self || candidate == kInvalidEntity)
		{
			return;
		}
		Vector2 aim = {};
		if (!RepairAim(registry, engineer, candidate, aim))
		{
			return;
		}
		const float dist = glm::distance(cc::ToGlm(engineer.position), cc::ToGlm(aim));
		if (BetterCandidate(candidate, aim, dist, best, bestAim, bestDist))
		{
			bestDist = dist;
			bestAim = aim;
			best = candidate;
		}
	};
	registry.Each<Unit>([&](Entity id, const Unit &) { consider(id); });
	registry.Each<Building>([&](Entity id, const Building &) { consider(id); });
	if (best != kInvalidEntity)
	{
		orders.hasRepairOrder = true;
		orders.repairTarget = best;
	}
}

bool HealAim(const Registry &registry, const Unit &medic, Entity target, Vector2 &outPos)
{
	if (medic.type != UnitType::Medic)
	{
		return false;
	}
	if (const Unit *u = registry.Get<Unit>(target))
	{
		if (u->health <= 0.0f || u->teamID != medic.teamID || !IsHealableUnit(*u) ||
			IsEmbarked(registry, target))
		{
			return false;
		}
		if (u->health >= BaseStats(u->type).health)
		{
			return false;
		}
		outPos = u->position;
		return true;
	}
	return false;
}

bool CanHealTarget(const Registry &registry, const Unit &medic, Entity target)
{
	Vector2 aim = {};
	return HealAim(registry, medic, target, aim);
}

void CollectAreaRepairCandidates(Registry &registry, Rectangle worldArea, TeamId teamID,
								 std::vector<Entity> &out)
{
	std::vector<Entity> units;
	QueryUnitsInRect(registry, worldArea, teamID, units);
	for (const Entity id : units)
	{
		const Unit *unit = registry.Get<Unit>(id);
		if (unit == nullptr || unit->health >= BaseStats(unit->type).health)
		{
			continue;
		}
		if (IsRepairableUnit(*unit) || IsHealableUnit(*unit))
		{
			out.push_back(id);
		}
	}
	std::vector<Entity> buildings;
	QueryBuildingsInRect(registry, worldArea, teamID, buildings);
	for (const Entity id : buildings)
	{
		const Building *building = registry.Get<Building>(id);
		if (building != nullptr && building->state == BuildingState::Operational &&
			building->health < building->maxHealth)
		{
			out.push_back(id);
		}
	}
}

int AssignAreaRepair(const Registry &registry, const std::vector<Entity> &engineers,
					 const std::vector<Entity> &candidates,
					 std::vector<RepairAssignment> &out)
{
	std::vector<bool> claimed(candidates.size(), false);
	int assigned = 0;
	for (const Entity engineerId : engineers)
	{
		const Unit *engineer = registry.Get<Unit>(engineerId);
		if (engineer == nullptr)
		{
			continue;
		}
		float bestDistSq = -1.0f;
		std::size_t bestIndex = 0;
		Vector2 bestGoal = {};
		bool found = false;
		for (std::size_t i = 0; i < candidates.size(); ++i)
		{
			if (claimed[i] || candidates[i] == engineerId)
			{
				continue;
			}
			const bool valid = engineer->type == UnitType::Medic
								   ? CanHealTarget(registry, *engineer, candidates[i])
								   : CanRepairTarget(registry, *engineer, candidates[i]);
			if (!valid)
			{
				continue;
			}
			const Vector2 goal = RepairCandidatePos(registry, candidates[i]);
			const float dx = goal.x - engineer->position.x;
			const float dy = goal.y - engineer->position.y;
			const float distSq = dx * dx + dy * dy;
			if (!found || BetterCandidate(candidates[i], goal, distSq, candidates[bestIndex],
										  bestGoal, bestDistSq))
			{
				bestDistSq = distSq;
				bestIndex = i;
				bestGoal = goal;
				found = true;
			}
		}
		if (found)
		{
			claimed[bestIndex] = true;
			out.push_back({ engineerId, candidates[bestIndex] });
			++assigned;
		}
	}
	return assigned;
}

cc::IVec2 RepairApproachTile(const TileMap &map, cc::IVec2 aimTile)
{
	if (!map.InBounds(aimTile))
	{
		return aimTile;
	}
	if (!map.IsBlocked(aimTile))
	{
		return aimTile;
	}
	for (int ring = 1; ring <= 6; ++ring)
	{
		for (int dy = -ring; dy <= ring; ++dy)
		{
			for (int dx = -ring; dx <= ring; ++dx)
			{
				if (dx * dx + dy * dy > ring * ring)
				{
					continue;
				}
				const cc::IVec2 tile{ aimTile.x + dx, aimTile.y + dy };
				if (map.InBounds(tile) && !map.IsBlocked(tile))
				{
					return tile;
				}
			}
		}
	}
	return aimTile;
}

namespace
{

enum class StepResult
{
	Arrived,
	Blocked,
	BlockedUnit,
	Stepped,
};

StepResult StepToward(cc::Vec2 pos, cc::Vec2 target, float step, const TileMap &map, cc::Vec2 &outNext,
					  const OccupancyGrid *occ = nullptr, Entity self = 0, std::uint32_t selfGen = 0,
					  int footprintW = 1, int footprintH = 1,
					  cc::IVec2 *blockedTile = nullptr)
{
	if (step <= 0.0f)
	{
		return StepResult::BlockedUnit;
	}
	const cc::Vec2 diff = target - pos;
	const float dist = glm::length(diff);
	if (dist <= step)
	{
		// Treat off-map as blocked
		const cc::IVec2 fromTile = cc::WorldToTile(pos);
		const cc::IVec2 targetTile = cc::WorldToTile(target);
		if (targetTile != fromTile && map.IsBlocked(targetTile))
		{
			if (blockedTile)
			{
				*blockedTile = targetTile;
			}
			return StepResult::Blocked;
		}
		if (occ != nullptr && targetTile != fromTile &&
			!occ->CanEnter(map, targetTile, footprintW, footprintH, self, selfGen))
		{
			if (blockedTile)
			{
				*blockedTile = targetTile;
			}
			return StepResult::BlockedUnit;
		}
		outNext = target;
		return StepResult::Arrived;
	}

	const cc::Vec2 next = pos + diff / dist * step;
	const cc::IVec2 from = cc::WorldToTile(pos);
	const cc::IVec2 to = cc::WorldToTile(next);
	if (map.IsBlocked(to) && to != from)
	{
		if (blockedTile)
		{
			*blockedTile = to;
		}
		return StepResult::Blocked;
	}
	if (occ != nullptr && to != from)
	{
		if (!occ->CanEnter(map, to, footprintW, footprintH, self, selfGen))
		{
			if (blockedTile)
			{
				*blockedTile = to;
			}
			return StepResult::BlockedUnit;
		}
	}
	outNext = next;
	return StepResult::Stepped;
}

void Arrive(Unit &unit, Mover &mover, cc::Vec2 where)
{
	unit.position = cc::ToRaylib(where);
	unit.velocity = { 0.0f, 0.0f };
	mover.hasMoveOrder = false;
	mover.hasPath = false;
	mover.path.clear();
	mover.pathNext = 0;
	unit.state = UnitState::Idle;
	mover.blockedTime = 0.0f;
	mover.blockedRepaths = 0;
	mover.speedCapPixelsPerSec = -1.0f;
}

void CancelAtBlocked(Unit &unit, Mover &mover, const TileMap &map)
{
	unit.velocity = { 0.0f, 0.0f };
	mover.hasMoveOrder = false;
	mover.hasPath = false;
	mover.path.clear();
	mover.pathNext = 0;
	unit.state = UnitState::Idle;
	mover.blockedTime = 0.0f;
	mover.blockedRepaths = 0;
	mover.speedCapPixelsPerSec = -1.0f;
	SnapUnitToTile(unit);

	if (map.Width() > 0 && map.Height() > 0)
	{
		cc::Vec2 clamped = cc::ToGlm(unit.position);
		clamped.x =
			std::clamp(clamped.x, 0.0f, static_cast<float>(map.Width()) * cc::TILE_SIZE - 1.0f);
		clamped.y =
			std::clamp(clamped.y, 0.0f, static_cast<float>(map.Height()) * cc::TILE_SIZE - 1.0f);
		unit.position = cc::ToRaylib(cc::SnapToTile(clamped));
	}
}

constexpr float kBlockedRetryDelaySeconds = 0.5f;
constexpr int kMaxBlockedRepaths = 3;

bool TryBlockedRetryWithBudget(Unit &unit, const OrderContext &ctx, float dtSeconds,
							   float &blockedTime, int &blockedRepaths)
{
	unit.velocity = { 0.0f, 0.0f };
	blockedTime += dtSeconds;
	if (blockedTime < kBlockedRetryDelaySeconds)
	{
		return true;
	}
	if (blockedRepaths >= kMaxBlockedRepaths)
	{
		return false;
	}
	++blockedRepaths;
	blockedTime = 0.0f;
	const cc::IVec2 start = cc::WorldToTile(cc::ToGlm(unit.position));
	const cc::IVec2 goal = cc::WorldToTile(cc::SnapToTile(cc::ToGlm(ctx.mover.moveTarget)));
	TilePath fresh;
	if (ctx.occ != nullptr)
	{
		fresh = FindPathFootprint(ctx.map, *ctx.occ, start, goal, unit.footprintWidth,
								  unit.footprintHeight, ctx.self, ctx.selfGen,
								  InfoOf(unit.type).locomotor);
	}
	else
	{
		fresh = FindPath(ctx.map, start, goal, InfoOf(unit.type).locomotor);
	}
	if (fresh.empty())
	{
		return true;
	}
	if (fresh.size() == 1)
	{
		Arrive(unit, ctx.mover, cc::ToGlm(ctx.mover.moveTarget));
		OnOrderFinished(unit, ctx);
		return true;
	}
	ctx.mover.path = std::move(fresh);
	ctx.mover.pathNext = 1;
	ctx.mover.hasPath = true;
	ctx.mover.hasMoveOrder = true;
	return true;
}

bool TryBlockedRetry(Unit &unit, const OrderContext &ctx, float dtSeconds)
{
	return TryBlockedRetryWithBudget(unit, ctx, dtSeconds, ctx.mover.blockedTime,
									 ctx.mover.blockedRepaths);
}

struct TileHash
{
	std::size_t operator()(cc::IVec2 tile) const
	{
		return (static_cast<std::size_t>(static_cast<std::uint32_t>(tile.x)) * 73856093u) ^
			   (static_cast<std::size_t>(static_cast<std::uint32_t>(tile.y)) * 19349663u);
	}
};

bool FreelyIdle(const Registry &registry, Entity entity)
{
	const Unit *unit = registry.Get<Unit>(entity);
	if (unit == nullptr || unit->health <= 0.0f || unit->state != UnitState::Idle ||
		IsEmbarked(registry, entity))
	{
		return false;
	}
	if (const Mover *mover = registry.Get<Mover>(entity))
	{
		if (mover->hasMoveOrder || mover->hasPath || mover->yielding)
		{
			return false;
		}
	}
	if (const Orders *orders = registry.Get<Orders>(entity))
	{
		if (orders->stance == Stance::Hold || orders->hasPatrol || orders->hasRepairOrder ||
			orders->hasLoadOrder || orders->hasUnloadOrder || orders->hasAttackGroundOrder ||
			!orders->orderQueue.empty())
		{
			return false;
		}
	}
	if (const CombatState *combat = registry.Get<CombatState>(entity))
	{
		if (combat->target != kInvalidEntity)
		{
			return false;
		}
	}
	return true;
}

bool OnTile(const OccupancyGrid &occ, cc::IVec2 tile, Entity entity)
{
	return occ.InBounds(tile) && occ.GetUnit(tile).entity == entity;
}

bool FindYieldTile(const TileMap &map, const OccupancyGrid &occ, const Mover &requester,
				   cc::IVec2 from, Entity self, std::uint32_t selfGen, int footprintW,
				   int footprintH, cc::IVec2 &out)
{
	const cc::IVec2 offsets[8] = { { 0, -1 }, { -1, 0 },  { 1, 0 },  { 0, 1 },
								   { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
	const cc::IVec2 requesterGoal = cc::WorldToTile(cc::ToGlm(requester.moveTarget));
	cc::IVec2 requesterTile{ -1, -1 };
	if (requester.pathNext > 0 && requester.pathNext <= requester.path.size())
	{
		requesterTile = requester.path[requester.pathNext - 1];
	}
	for (const cc::IVec2 &offset : offsets)
	{
		const cc::IVec2 candidate{ from.x + offset.x, from.y + offset.y };
		if (candidate == from || candidate == requesterGoal || candidate == requesterTile)
		{
			continue;
		}
		if (!occ.CanEnter(map, candidate, footprintW, footprintH, self, selfGen))
		{
			continue;
		}
		bool onPath = false;
		for (std::size_t i = requester.pathNext; i < requester.path.size(); ++i)
		{
			if (requester.path[i] == candidate)
			{
				onPath = true;
				break;
			}
		}
		if (onPath)
		{
			continue;
		}
		out = candidate;
		return true;
	}
	return false;
}

bool TryBeginYield(Unit &unit, Mover &mover, const OccupancyGrid *occ, cc::IVec2 blockedTile,
				   Entity self)
{
	if (occ == nullptr)
	{
		return false;
	}
	if (mover.awaitingClearBlocker != kInvalidEntity)
	{
		return true;
	}
	const OccEntry entry = occ->GetUnit(blockedTile);
	if (entry.entity == kOccEmpty || entry.entity == self || entry.entity == mover.yieldDeclined)
	{
		return false;
	}
	if (mover.yieldRequestBlocker == entry.entity && mover.yieldRequestTile == blockedTile)
	{
		return false;
	}
	mover.yieldRequestBlocker = entry.entity;
	mover.yieldRequestTile = blockedTile;
	mover.blockedTime = 0.0f;
	unit.velocity = { 0.0f, 0.0f };
	return true;
}

}

Facing FacingFromVelocity(Vector2 velocity)
{
	constexpr float kPi = 3.141592653589793f;
	float angle = std::atan2(velocity.y, velocity.x);
	if (angle < 0.0f)
	{
		angle += 2.0f * kPi;
	}
	const int octant =
		static_cast<int>((angle + kPi / 8.0f) / (kPi / 4.0f)) % 8;
	return static_cast<Facing>((6 - octant + 8) % 8);
}

void UpdateUnitMovement(Unit &unit, const OrderContext &ctx, CombatState &combat,
						float speedPixelsPerSec, float dtSeconds)
{
	if (!ctx.mover.hasMoveOrder && !ctx.mover.hasPath)
	{
		return;
	}

	const float step = speedPixelsPerSec * dtSeconds;
	unit.state = UnitState::Moving;
	combat.phase = AttackPhase::Ready;

	if (ctx.mover.hasPath)
	{
		if (ctx.mover.pathNext >= ctx.mover.path.size())
		{
			Arrive(unit, ctx.mover, cc::ToGlm(ctx.mover.moveTarget));
			OnOrderFinished(unit, ctx);
			return;
		}

		const cc::IVec2 node = ctx.mover.path[ctx.mover.pathNext];
		const cc::Vec2 waypoint = cc::TileToWorld(node.x, node.y);
		cc::Vec2 next = cc::ToGlm(unit.position);
		cc::IVec2 blockedTile{ -1, -1 };
		switch (StepToward(cc::ToGlm(unit.position), waypoint, step, ctx.map, next,
						   ctx.occ, ctx.self, ctx.selfGen, unit.footprintWidth,
						   unit.footprintHeight, &blockedTile))
		{
		case StepResult::Arrived:
			unit.position = cc::ToRaylib(waypoint);
			++ctx.mover.pathNext;
			if (ctx.mover.pathNext >= ctx.mover.path.size())
			{
				Arrive(unit, ctx.mover, cc::ToGlm(ctx.mover.moveTarget));
				OnOrderFinished(unit, ctx);
			}
			else
			{
				unit.velocity = { 0.0f, 0.0f };
			}
			return;
		case StepResult::Blocked:
			CancelAtBlocked(unit, ctx.mover, ctx.map);
			OnOrderCancelled(ctx.orders);
			return;
		case StepResult::BlockedUnit:
			if (TryBeginYield(unit, ctx.mover, ctx.occ, blockedTile, ctx.self))
			{
				return;
			}
			if (TryBlockedRetry(unit, ctx, dtSeconds))
			{
				return;
			}
			CancelAtBlocked(unit, ctx.mover, ctx.map);
			OnOrderCancelled(ctx.orders);
			return;
		case StepResult::Stepped:
			ctx.mover.blockedTime = 0.0f;
			unit.velocity = cc::ToRaylib((waypoint - cc::ToGlm(unit.position)) /
										 glm::length(waypoint - cc::ToGlm(unit.position)) * speedPixelsPerSec);
			unit.facing = FacingFromVelocity(unit.velocity);
			unit.position = cc::ToRaylib(next);
			return;
		}
	}

	cc::Vec2 next = cc::ToGlm(unit.position);
	cc::IVec2 blockedTile{ -1, -1 };
	switch (StepToward(cc::ToGlm(unit.position), cc::ToGlm(ctx.mover.moveTarget), step, ctx.map,
					   next, ctx.occ, ctx.self, ctx.selfGen, unit.footprintWidth,
					   unit.footprintHeight, &blockedTile))
	{
	case StepResult::Arrived:
		Arrive(unit, ctx.mover, cc::ToGlm(ctx.mover.moveTarget));
		OnOrderFinished(unit, ctx);
		return;
	case StepResult::Blocked:
		CancelAtBlocked(unit, ctx.mover, ctx.map);
		OnOrderCancelled(ctx.orders);
		return;
	case StepResult::BlockedUnit:
		if (TryBeginYield(unit, ctx.mover, ctx.occ, blockedTile, ctx.self))
		{
			return;
		}
		if (TryBlockedRetry(unit, ctx, dtSeconds))
		{
			return;
		}
		CancelAtBlocked(unit, ctx.mover, ctx.map);
		OnOrderCancelled(ctx.orders);
		return;
	case StepResult::Stepped:
		ctx.mover.blockedTime = 0.0f;
		unit.velocity = cc::ToRaylib((cc::ToGlm(ctx.mover.moveTarget) - cc::ToGlm(unit.position)) /
									 glm::length(cc::ToGlm(ctx.mover.moveTarget) - cc::ToGlm(unit.position)) *
									 speedPixelsPerSec);
		unit.facing = FacingFromVelocity(unit.velocity);
		unit.position = cc::ToRaylib(next);
		return;
	}
}

void PumpYieldHandshake(Registry &registry, const TileMap &map, OccupancyGrid &occ,
						float dtSeconds)
{
	constexpr float kYieldTimeoutSeconds = 3.0f;

	registry.Each<Mover>([&](Entity, Mover &mover) {
		if (mover.yielding && !mover.hasMoveOrder && !mover.hasPath)
		{
			mover.yielding = false;
		}
	});

	std::vector<Entity> requesters;
	registry.Each<Unit>([&](Entity id, const Unit &) {
		const Mover *mover = registry.Get<Mover>(id);
		if (mover != nullptr && mover->yieldRequestBlocker != kInvalidEntity)
		{
			requesters.push_back(id);
		}
	});
	std::sort(requesters.begin(), requesters.end());

	std::vector<Entity> claimed;
	for (Entity id : requesters)
	{
		Unit *unit = registry.Get<Unit>(id);
		Mover *mover = registry.Get<Mover>(id);
		if (unit == nullptr || mover == nullptr)
		{
			continue;
		}
		const Entity blocker = mover->yieldRequestBlocker;
		const cc::IVec2 tile = mover->yieldRequestTile;
		mover->yieldRequestBlocker = kInvalidEntity;
		mover->yieldRequestTile = { -1, -1 };
		auto decline = [&] { mover->yieldDeclined = blocker; };
		if (unit->health <= 0.0f || IsEmbarked(registry, id) || blocker == kInvalidEntity)
		{
			continue;
		}
		if (std::find(claimed.begin(), claimed.end(), blocker) != claimed.end())
		{
			decline();
			continue;
		}
		Unit *aside = registry.Get<Unit>(blocker);
		Mover *asideMover = registry.Get<Mover>(blocker);
		if (aside == nullptr || asideMover == nullptr || aside->health <= 0.0f)
		{
			decline();
			continue;
		}
		if (aside->teamID != unit->teamID)
		{
			decline();
			continue;
		}
		if (!OnTile(occ, tile, blocker))
		{
			decline();
			continue;
		}
		if (!FreelyIdle(registry, blocker))
		{
			decline();
			continue;
		}
		cc::IVec2 side{ -1, -1 };
		if (!FindYieldTile(map, occ, *mover, tile, blocker, registry.Generation(blocker),
						   aside->footprintWidth, aside->footprintHeight, side))
		{
			decline();
			continue;
		}
		IssuePathOrderFootprint(*aside, MakeOrderContext(registry, blocker, map, &occ),
								cc::ToRaylib(cc::TileToWorld(side.x, side.y)));
		if (asideMover->path.empty() || !asideMover->hasMoveOrder)
		{
			asideMover->hasMoveOrder = false;
			asideMover->hasPath = false;
			asideMover->path.clear();
			asideMover->pathNext = 0;
			asideMover->moveTarget = {};
			decline();
			continue;
		}
		asideMover->yielding = true;
		claimed.push_back(blocker);
		mover->awaitingClearBlocker = blocker;
		mover->awaitingClearTile = tile;
		mover->awaitingClearTime = 0.0f;
		mover->blockedTime = 0.0f;
	}

	std::vector<Entity> waiting;
	registry.Each<Unit>([&](Entity id, const Unit &) {
		const Mover *mover = registry.Get<Mover>(id);
		if (mover != nullptr && mover->awaitingClearBlocker != kInvalidEntity)
		{
			waiting.push_back(id);
		}
	});
	for (Entity id : waiting)
	{
		Mover *mover = registry.Get<Mover>(id);
		Unit *unit = registry.Get<Unit>(id);
		if (mover == nullptr || unit == nullptr)
		{
			continue;
		}
		const Entity blocker = mover->awaitingClearBlocker;
		Unit *aside = registry.Get<Unit>(blocker);
		Mover *asideMover = registry.Get<Mover>(blocker);
		mover->awaitingClearTime += dtSeconds;
		const bool bodyGone =
			aside == nullptr || aside->health <= 0.0f || !OnTile(occ, mover->awaitingClearTile, blocker);
		const bool asideIdle = aside != nullptr && aside->state == UnitState::Idle &&
							   (asideMover == nullptr ||
								(!asideMover->hasMoveOrder && !asideMover->hasPath));
		if (bodyGone && asideIdle)
		{
			mover->awaitingClearBlocker = kInvalidEntity;
			mover->awaitingClearTime = 0.0f;
			mover->blockedTime = 0.0f;
			mover->blockedRepaths = 0;
			continue;
		}
		if (mover->awaitingClearTime > kYieldTimeoutSeconds || (asideIdle && !bodyGone))
		{
			mover->awaitingClearBlocker = kInvalidEntity;
			mover->awaitingClearTime = 0.0f;
			mover->yieldDeclined = blocker;
		}
	}
}

void ResolveStackedUnits(Registry &registry, const TileMap &map, OccupancyGrid &occ)
{
	std::unordered_map<cc::IVec2, std::vector<Entity>, TileHash> byTile;
	registry.Each<Unit>([&](Entity id, Unit &unit) {
		if (unit.health > 0.0f && !IsEmbarked(registry, id))
		{
			byTile[cc::WorldToTile(cc::ToGlm(unit.position))].push_back(id);
		}
	});

	std::vector<cc::IVec2> claimedThisFrame;

	for (auto &[tile, occupants] : byTile)
	{
		if (occupants.size() < 2)
		{
			continue;
		}
		if (!occ.InBounds(tile))
		{
			continue;
		}
		const OccEntry holder = occ.GetUnit(tile);
		bool allIdle = true;
		bool anyDeadlockedNow = false;
		Entity idleNonHolderPick = kInvalidEntity;
		Entity idleFallbackPick = kInvalidEntity;
		Entity deadlockedNonHolderPick = kInvalidEntity;
		Entity anyNonHolderPick = kInvalidEntity;
		for (Entity id : occupants)
		{
			const Unit *unit = registry.Get<Unit>(id);
			if (unit == nullptr)
			{
				continue;
			}
			const bool isHolder =
				holder.entity == id && holder.generation == registry.Generation(id);
			const Mover *mover = registry.Get<Mover>(id);
			const bool hasOrder =
				mover != nullptr && (mover->hasMoveOrder || mover->hasPath);
			const bool isDeadlockedNow =
				hasOrder && mover->blockedRepaths >= kMaxBlockedRepaths && mover->blockedTime > 0.0f;
			if (hasOrder)
			{
				allIdle = false;
				if (isDeadlockedNow)
				{
					anyDeadlockedNow = true;
				}
			}
			if (!isHolder && (anyNonHolderPick == kInvalidEntity || id < anyNonHolderPick))
			{
				anyNonHolderPick = id;
			}
			if (!hasOrder)
			{
				if (idleFallbackPick == kInvalidEntity || id < idleFallbackPick)
				{
					idleFallbackPick = id;
				}
				if (!isHolder && (idleNonHolderPick == kInvalidEntity || id < idleNonHolderPick))
				{
					idleNonHolderPick = id;
				}
			}
			if (isDeadlockedNow && !isHolder &&
				(deadlockedNonHolderPick == kInvalidEntity || id < deadlockedNonHolderPick))
			{
				deadlockedNonHolderPick = id;
			}
		}
		Entity pick = kInvalidEntity;
		if (allIdle)
		{
			pick = (idleNonHolderPick != kInvalidEntity) ? idleNonHolderPick : idleFallbackPick;
		}
		else if (anyDeadlockedNow)
		{
			pick = (deadlockedNonHolderPick != kInvalidEntity) ? deadlockedNonHolderPick
															   : anyNonHolderPick;
		}
		if (pick == kInvalidEntity)
		{
			continue;
		}

		Unit *unit = registry.Get<Unit>(pick);
		cc::IVec2 dest = NearestEnterableTile(map, occ, tile, unit->footprintWidth,
											  unit->footprintHeight, pick,
											  registry.Generation(pick));
		for (int guard = 0; guard < 8 &&
							std::find(claimedThisFrame.begin(), claimedThisFrame.end(), dest) !=
								claimedThisFrame.end();
			 ++guard)
		{
			dest = NearestEnterableTile(map, occ, dest + cc::IVec2(1, 0), unit->footprintWidth,
										unit->footprintHeight, pick,
										registry.Generation(pick));
		}
		claimedThisFrame.push_back(dest);

		IssuePathOrderFootprint(*unit, MakeOrderContext(registry, pick, map, &occ),
								cc::ToRaylib(cc::TileToWorld(dest.x, dest.y)));
		// The stacked start tile blocks the footprint pathfinder (the neighbor
		// still owns it), so fall back to a straight move order: step-out walks
		// the unit clear and repaths from the freed tile.
		if (registry.Get<Mover>(pick)->path.empty())
		{
			IssueMoveOrder(*unit, GetOrders(registry, pick), GetMover(registry, pick),
						   cc::ToRaylib(cc::TileToWorld(dest.x, dest.y)));
		}
	}
}

bool CanLoadTarget(const Registry &registry, Entity carrier, const Unit &carrierUnit,
				   Entity passenger)
{
	if (passenger == carrier || passenger == kInvalidEntity)
	{
		return false;
	}
	const Cargo *cargo = registry.Get<Cargo>(carrier);
	if (cargo == nullptr || cargo->capacity <= 0 ||
		cargo->passengers.size() >= static_cast<std::size_t>(cargo->capacity))
	{
		return false;
	}
	const Unit *rider = registry.Get<Unit>(passenger);
	if (rider == nullptr || rider->health <= 0.0f || rider->teamID != carrierUnit.teamID)
	{
		return false;
	}
	if (!IsFleshUnit(rider->type) || IsEmbarked(registry, passenger))
	{
		return false;
	}
	return true;
}

bool BoardTransport(Registry &registry, Entity carrier, Entity passenger)
{
	Unit *carrierUnit = registry.Get<Unit>(carrier);
	Unit *rider = registry.Get<Unit>(passenger);
	if (carrierUnit == nullptr || rider == nullptr ||
		!CanLoadTarget(registry, carrier, *carrierUnit, passenger))
	{
		return false;
	}
	EmbarkedOn ride;
	ride.carrier = carrier;
	registry.Add(passenger, ride);
	registry.Get<Cargo>(carrier)->passengers.push_back(passenger);
	rider->isSelected = false;
	Mover &riderMover = GetMover(registry, passenger);
	riderMover.hasMoveOrder = false;
	riderMover.hasPath = false;
	riderMover.path.clear();
	riderMover.pathNext = 0;
	rider->velocity = { 0.0f, 0.0f };
	rider->state = UnitState::Idle;
	return true;
}

int UnloadTransport(Registry &registry, const TileMap &map, Entity carrier, Vector2 worldPos)
{
	Cargo *cargo = registry.Get<Cargo>(carrier);
	Unit *carrierUnit = registry.Get<Unit>(carrier);
	if (cargo == nullptr || carrierUnit == nullptr || cargo->passengers.empty())
	{
		return 0;
	}
	const cc::IVec2 base = cc::WorldToTile(cc::ToGlm(worldPos));
	int landed = 0;
	for (const Entity passenger : cargo->passengers)
	{
		Unit *rider = registry.Get<Unit>(passenger);
		if (rider == nullptr)
		{
			continue;
		}
		const cc::IVec2 dest = NearestFreeTile(map, base.x, base.y);
		rider->position = cc::ToRaylib(cc::TileToWorld(dest.x, dest.y));
		SnapUnitToTile(*rider);
		registry.Remove<EmbarkedOn>(passenger);
		++landed;
	}
	cargo->passengers.clear();
	return landed;
}

void IssueLoadOrder(Unit &carrier, Orders &orders, Mover &mover, Entity passenger)
{
	StopMoving(carrier, mover);
	ClearOrders(carrier, orders, mover);
	orders.hasLoadOrder = true;
	orders.loadTarget = passenger;
}

void IssueUnloadOrder(Unit &carrier, Orders &orders, Mover &mover, const TileMap &map,
					  Vector2 worldPos)
{
	(void)map;
	StopMoving(carrier, mover);
	ClearOrders(carrier, orders, mover);
	orders.hasUnloadOrder = true;
	orders.unloadPos = cc::ToRaylib(cc::SnapToTile(cc::ToGlm(worldPos)));
}
