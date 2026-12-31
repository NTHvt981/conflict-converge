#include "core/PlayingInput.h"

#include "app/input/Selection.h"
#include "units/UnitCommands.h"
#include "units/Unit.h"
#include "world/Pathfinder.h"
#include "raylib.h"
#include "units/Extensions.h"
#include "units/Formation.h"
#include <algorithm>
#include <cmath>
#include <vector>

PlayingInput::PlayingInput(Registry &registry, TileMap &map, OccupancyGrid &occ,
						   ResourceNodes &nodes, GameCamera &camera, Minimap &minimap,
						   InputManager &input, Audio &audio, const MenuSettings &settings,
						   ResourceSystem &resources)
	: registry_(registry)
	, map_(map)
	, occ_(occ)
	, nodes_(nodes)
	, camera_(camera)
	, minimap_(minimap)
	, input_(input)
	, audio_(audio)
	, settings_(settings)
	, resources_(resources)
{
}

void PlayingInput::SetMode(InteractionMode mode, bool enabled)
{
	if (enabled)
	{
		mode_ = mode_ | mode;
	}
	else
	{
		mode_ =
			static_cast<InteractionMode>(static_cast<int>(mode_) & ~static_cast<int>(mode));
	}
}

void PlayingInput::ResetForMatch()
{
	SetMode(InteractionMode::SettingRally, false);
	selectDrag_.active = false;
	rightDrag_.active = false;
	pendingRightClick_ = false;
	rightDragDist_ = 0.0f;
	placeDrag_.active = false;
	repairDrag_.active = false;
	SetMode(InteractionMode::AttackGround, false);
	armedAbility_.reset();
}

void PlayingInput::ToggleSettingRally()
{
	SetMode(InteractionMode::SettingRally, !HasMode(mode_, InteractionMode::SettingRally));
}

void PlayingInput::ToggleSlowestSpeed()
{
	SetMode(InteractionMode::SlowestSpeed, !HasMode(mode_, InteractionMode::SlowestSpeed));
}

void PlayingInput::ToggleAreaBuild()
{
	if (HasMode(mode_, InteractionMode::Placing))
	{
		SetMode(InteractionMode::Placing, false);
		placingType_.reset();
	}
	else
	{
		SetMode(InteractionMode::Placing, true);
		placingType_ = BuildingType::Base;
	}
	placeDrag_.active = false;
}

void PlayingInput::SelectPlacingType(BuildingType type)
{
	SetMode(InteractionMode::Placing, true);
	placingType_ = type;
	placeDrag_.active = false;
}

void PlayingInput::ArmAbility(AbilityId id)
{
	if (armedAbility_.has_value() && *armedAbility_ == id)
	{
		armedAbility_.reset();
	}
	else
	{
		armedAbility_ = id;
	}
}

void PlayingInput::ClearArmedAbility()
{
	armedAbility_.reset();
}

const std::optional<AbilityId> &PlayingInput::ArmedAbility() const
{
	return armedAbility_;
}

bool PlayingInput::IssueArmedAbilityAt(Vector2 worldTarget, bool queued)
{
	if (!armedAbility_.has_value())
	{
		return false;
	}
	const AbilityId armed = *armedAbility_;
	int acted = 0;
	if (armed == AbilityId::AttackMove)
	{
		acted = IssueSelectionAttackMove(registry_, map_, &occ_, worldTarget, queued);
	}
	else if (armed == AbilityId::Patrol)
	{
		acted = IssueSelectionPatrol(registry_, map_, &occ_, worldTarget, queued);
	}
	else if (armed == AbilityId::Heal)
	{
		const Entity patient = PickUnitAt(registry_, worldTarget);
		if (patient != kInvalidEntity)
		{
			acted = IssueSelectionHeal(registry_, map_, &occ_, patient, queued);
		}
	}
	if (acted > 0)
	{
		armedAbility_.reset();
		return true;
	}
	return false;
}

void PlayingInput::ToggleAreaRepair()
{
	SetMode(InteractionMode::AreaRepair, !HasMode(mode_, InteractionMode::AreaRepair));
	repairDrag_.active = false;
}

void PlayingInput::ToggleAttackGround()
{
	SetMode(InteractionMode::AttackGround, !HasMode(mode_, InteractionMode::AttackGround));
}

bool PlayingInput::IsDragging() const
{
	return selectDrag_.active;
}

Vector2 PlayingInput::DragStart() const
{
	return selectDrag_.start;
}

bool PlayingInput::IsRightDragging() const
{
	return rightDrag_.active;
}

Vector2 PlayingInput::RightDragStart() const
{
	return rightDrag_.start;
}

bool PlayingInput::RepairDragActive() const
{
	return repairDrag_.active;
}

Vector2 PlayingInput::RepairDragStart() const
{
	return repairDrag_.start;
}

bool PlayingInput::PlaceDragActive() const
{
	return placeDrag_.active;
}

const std::optional<BuildingType> &PlayingInput::PlacingType() const
{
	return placingType_;
}

bool PlayingInput::AreaRepairMode() const
{
	return HasMode(mode_, InteractionMode::AreaRepair);
}

bool PlayingInput::AttackGroundMode() const
{
	return HasMode(mode_, InteractionMode::AttackGround);
}

bool PlayingInput::IsSettingRally() const
{
	return HasMode(mode_, InteractionMode::SettingRally);
}

int PlayingInput::AutoAddGroupBit() const
{
	return autoAddGroupBit_;
}

void PlayingInput::Dispatch(bool pointerOverUi)
{
	if (!pointerOverUi)
	{
		HandleLeftPress();
		HandleSelectDragRelease();
		HandlePlaceDragRelease();
		HandleRepairDragRelease();
		HandleRightPan();
		const bool wasPlacing = HasMode(mode_, InteractionMode::Placing) ||
								HasMode(mode_, InteractionMode::AreaRepair);
		HandleRightPress();
		const bool cancelledPlacement = input_.RightPressed() && wasPlacing;
		HandleRightRelease(cancelledPlacement);
		HandleLineDragRelease();
	}
	HandleControlGroups();
	HandlePlacementKeys();
}

void PlayingInput::HandleLeftPress()
{
	if (input_.LeftPressed())
	{
		if (HasMode(mode_, InteractionMode::Placing))
		{
			placeDrag_.active = true;
			placeDrag_.start = input_.MouseScreen();
		}
		else if (HasMode(mode_, InteractionMode::AreaRepair))
		{
			repairDrag_.active = true;
			repairDrag_.start = input_.MouseScreen();
		}
		else if (minimap_.Contains(input_.MouseScreen()))
		{
			camera_.view.target =
				minimap_.MinimapToWorld(input_.MouseScreen(), map_.Width(), map_.Height());
		}
		else if (HasMode(mode_, InteractionMode::SettingRally))
		{
			const cc::IVec2 tile = cc::WorldToTile(cc::ToGlm(input_.MouseWorld(camera_)));
			const cc::IVec2 free = NearestFreeFootprintTile(map_, &occ_, tile, 1, 1);
			registry_.Each<Building>([&](Entity, Building &building) {
				if (building.isSelected && building.teamID == kPlayerTeam &&
					ProducerCategory(building.type).has_value())
				{
					building.rallyTile = free;
				}
			});
			SetMode(InteractionMode::SettingRally, false);
		}
		else
		{
			selectDrag_.active = true;
			selectDrag_.start = input_.MouseScreen();
		}
	}
}

void PlayingInput::HandleSelectDragRelease()
{
	if (selectDrag_.active && !input_.LeftDown())
	{
		selectDrag_.active = false;
		const Rectangle box = NormalizeRect(selectDrag_.start, input_.MouseScreen());
		if (box.width < 6.0f && box.height < 6.0f)
		{
			const Vector2 world = input_.MouseWorld(camera_);
			const Entity hit = PickUnitAt(registry_, world);
			if (hit != kInvalidEntity)
			{
				const Unit *hitUnit = registry_.Get<Unit>(hit);
				if (hitUnit != nullptr && input_.DoubleClicked())
				{
					SelectAllOfTypeInRect(
						registry_,
						DraggedWorldBox(camera_, { 0.0f, 0.0f },
										{ static_cast<float>(GetScreenWidth()),
										  static_cast<float>(GetScreenHeight()) }),
						hitUnit->type, kPlayerTeam, false);
				}
				else
				{
					SelectOnly(registry_, hit);
				}
				audio_.Play(SfxId::Select);
			}
			else
			{
				DeselectAll(registry_);
			}
		}
		else
		{
			if (SelectInRect(registry_,
							 DraggedWorldBox(camera_, { box.x, box.y },
											 { box.x + box.width, box.y + box.height }),
							 input_.ShiftDown()) > 0)
			{
				audio_.Play(SfxId::Select);
			}
		}
	}
}

void PlayingInput::HandleControlGroups()
{
	static constexpr int kGroupKeys[10] = { KEY_ONE,   KEY_TWO,   KEY_THREE, KEY_FOUR,
											KEY_FIVE,  KEY_SIX,   KEY_SEVEN, KEY_EIGHT,
											KEY_NINE,  KEY_ZERO };
	for (int bit = 0; bit < 10; ++bit)
	{
		if (!IsKeyPressed(kGroupKeys[bit]) || placingType_.has_value())
		{
			continue;
		}
		if (input_.CtrlDown() && input_.ShiftDown())
		{
			autoAddGroupBit_ = bit;
		}
		else if (input_.CtrlDown())
		{
			AssignControlGroup(registry_, bit);
		}
		else if (input_.ShiftDown())
		{
			AddToControlGroup(registry_, bit);
		}
		else
		{
			RecallControlGroup(registry_, bit);
		}
	}
}

void PlayingInput::HandlePlacementKeys()
{
	if (placingType_.has_value())
	{
		if (IsKeyPressed(KEY_ONE))
		{
			placingType_ = BuildingType::Base;
		}
		else if (IsKeyPressed(KEY_TWO))
		{
			placingType_ = BuildingType::ResourceDepot;
		}
		else if (IsKeyPressed(KEY_THREE))
		{
			placingType_ = BuildingType::Bootcamp;
		}
		else if (IsKeyPressed(KEY_FOUR))
		{
			placingType_ = BuildingType::Workshop;
		}
	}
}

void PlayingInput::HandlePlaceDragRelease()
{
	if (placeDrag_.active && !input_.LeftDown())
	{
		placeDrag_.active = false;
		if (placingType_.has_value())
		{
			const Rectangle box =
				DraggedWorldBox(camera_, placeDrag_.start, input_.MouseScreen());
			if (box.width < 6.0f && box.height < 6.0f)
			{
				const cc::IVec2 tile =
					cc::WorldToTile(cc::ToGlm(input_.MouseWorld(camera_)));
				const UnitCost cost = BuildingCost(*placingType_);
				if (resources_.iron >= cost.iron && resources_.oil >= cost.oil &&
					PlaceBuilding(registry_, map_, *placingType_, kPlayerTeam, tile.x, tile.y,
								  &nodes_) != kInvalidEntity)
				{
					resources_.TrySpend(cost.iron, cost.oil);
					audio_.Play(SfxId::Place);
				}
			}
			else
			{
				const cc::IVec2 a =
					cc::WorldToTile(cc::ToGlm({ box.x, box.y }));
				const cc::IVec2 b = cc::WorldToTile(
					cc::ToGlm({ box.x + box.width, box.y + box.height }));
				int placed = 0;
				const UnitCost areaCost = BuildingCost(*placingType_);
				for (const cc::IVec2 &slot :
					 AreaBuildSlots(*placingType_, { std::min(a.x, b.x),
													std::min(a.y, b.y) },
									{ std::max(a.x, b.x), std::max(a.y, b.y) }))
				{
					if (resources_.iron < areaCost.iron || resources_.oil < areaCost.oil)
					{
						break;
					}
					if (PlaceBuilding(registry_, map_, *placingType_, kPlayerTeam, slot.x, slot.y,
									  &nodes_) != kInvalidEntity)
					{
						resources_.TrySpend(areaCost.iron, areaCost.oil);
						++placed;
					}
				}
				if (placed > 0)
				{
					audio_.Play(SfxId::Place);
				}
			}
		}
	}
}

void PlayingInput::HandleRepairDragRelease()
{
	if (repairDrag_.active && !input_.LeftDown())
	{
		repairDrag_.active = false;
		if (HasMode(mode_, InteractionMode::AreaRepair))
		{
			const Rectangle zone =
				DraggedWorldBox(camera_, repairDrag_.start, input_.MouseScreen());
			std::vector<Entity> engineers;
			registry_.Each<Unit>([&](Entity id, const Unit &unit) {
				if (unit.isSelected &&
					(unit.type == UnitType::Engineer || unit.type == UnitType::Medic))
				{
					engineers.push_back(id);
				}
			});
			std::vector<Entity> candidates;
			CollectAreaRepairCandidates(registry_, zone, kPlayerTeam, candidates);
			std::vector<RepairAssignment> assignments;
			AssignAreaRepair(registry_, engineers, candidates, assignments);
			for (const RepairAssignment &job : assignments)
			{
				if (Unit *engineer = registry_.Get<Unit>(job.engineer))
				{
					IssueOrEnqueue(*engineer,
								   MakeOrderContext(registry_, job.engineer, map_, &occ_),
								   input_.ShiftDown(),
								   QueuedOrder{ .kind = QueuedOrderKind::Repair, .target = job.target });
				}
			}
			if (!assignments.empty())
			{
				audio_.Play(SfxId::Confirm);
			}
		}
	}
}

void PlayingInput::HandleRightPan()
{
	const bool altDown = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
	if (input_.RightDown() && !altDown)
	{
		const Vector2 panDelta = input_.MouseDeltaScreen();
		rightDragDist_ += std::sqrt(panDelta.x * panDelta.x + panDelta.y * panDelta.y);
		if (settings_.rightDragPan && rightDragDist_ > 6.0f)
		{
			const float zoom = camera_.view.zoom <= 0.0f ? 1.0f : camera_.view.zoom;
			camera_.Pan({ -panDelta.x / zoom, -panDelta.y / zoom });
		}
	}
}

void PlayingInput::HandleRightPress()
{
	if (input_.RightPressed())
	{
		if (HasMode(mode_, InteractionMode::Placing))
		{
			SetMode(InteractionMode::Placing, false);
			placingType_.reset();
			placeDrag_.active = false;
		}
		else if (HasMode(mode_, InteractionMode::AreaRepair))
		{
			SetMode(InteractionMode::AreaRepair, false);
			repairDrag_.active = false;
		}
		else
		{
			const bool altDown = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
			if (altDown)
			{
				rightDrag_.active = true;
				rightDrag_.start = input_.MouseScreen();
			}
		}
	}
}

void PlayingInput::DispatchRightClickOrders()
{
	const Vector2 world = input_.MouseWorld(camera_);
	if (DispatchArmedAbility(world))
	{
		return;
	}
	if (DispatchAttackGround(world))
	{
		return;
	}
	const std::vector<Entity> squad = SelectedUnits();
	if (squad.empty())
	{
		return;
	}
	if (squad.size() == 1)
	{
		DispatchSingleUnitOrder(squad[0], world);
	}
	else
	{
		DispatchSquadOrder(squad, world);
	}
}

std::vector<Entity> PlayingInput::SelectedUnits() const
{
	std::vector<Entity> squad;
	registry_.Each<Unit>([&](Entity id, const Unit &unit) {
		if (unit.isSelected)
		{
			squad.push_back(id);
		}
	});
	return squad;
}

bool PlayingInput::DispatchArmedAbility(Vector2 world)
{
	if (!armedAbility_.has_value())
	{
		return false;
	}
	if (IssueArmedAbilityAt(world, input_.ShiftDown()))
	{
		audio_.Play(SfxId::Confirm);
	}
	return true;
}

bool PlayingInput::DispatchAttackGround(Vector2 world)
{
	if (!HasMode(mode_, InteractionMode::AttackGround))
	{
		return false;
	}
	SetMode(InteractionMode::AttackGround, false);
	const bool queued = input_.ShiftDown();
	registry_.Each<Unit>([&](Entity id, Unit &unit) {
		if (unit.isSelected)
		{
			IssueOrEnqueue(unit, MakeOrderContext(registry_, id, map_, &occ_), queued,
						   QueuedOrder{ .kind = QueuedOrderKind::AttackGround, .pointA = world });
		}
	});
	audio_.Play(SfxId::Confirm);
	return true;
}

void PlayingInput::DispatchSingleUnitOrder(Entity id, Vector2 world)
{
	Unit *ordered = registry_.Get<Unit>(id);
	if (ordered == nullptr)
	{
		return;
	}
	Orders &orders = GetOrders(registry_, id);
	Mover &mover = GetMover(registry_, id);
	const OrderContext ctx = MakeOrderContext(registry_, id, map_, &occ_);
	const bool queued = input_.ShiftDown();
	if (TryIssueSpecialOrder(*ordered, id, ctx, world, queued))
	{
		audio_.Play(SfxId::Confirm);
		return;
	}
	if (queued)
	{
		IssueOrEnqueue(*ordered, ctx, true,
					   QueuedOrder{ .kind = QueuedOrderKind::Move, .pointA = world });
	}
	else
	{
		orders.orderQueue.clear();
		ClearOrders(*ordered, orders, mover);
		IssuePathOrderFootprint(*ordered, ctx, world);
	}
	audio_.Play(SfxId::Confirm);
}

void PlayingInput::DispatchSquadOrder(const std::vector<Entity> &squad, Vector2 world)
{
	if (input_.ShiftDown())
	{
		for (const Entity id : squad)
		{
			if (Unit *unit = registry_.Get<Unit>(id))
			{
				IssueOrEnqueue(*unit, MakeOrderContext(registry_, id, map_, &occ_), true,
							   QueuedOrder{ .kind = QueuedOrderKind::Move, .pointA = world });
			}
		}
	}
	else
	{
		formation::IssueFormationMoveFP(registry_, squad, map_, occ_, world,
										HasMode(mode_, InteractionMode::SlowestSpeed));
	}
	audio_.Play(SfxId::Confirm);
}

bool PlayingInput::TryIssueSpecialOrder(Unit &unit, Entity id, const OrderContext &ctx,
										Vector2 world, bool queued)
{
	if (unit.type == UnitType::Engineer)
	{
		Entity patient = PickUnitAt(registry_, world);
		if (patient == kInvalidEntity ||
			!CanRepairTarget(registry_, unit, patient))
		{
			patient = kInvalidEntity;
			const cc::IVec2 tile = cc::WorldToTile(cc::ToGlm(world));
			registry_.Each<Building>([&](Entity id, const Building &building) {
				if (patient != kInvalidEntity)
				{
					return;
				}
				const Rectangle footprint = BuildingFootprintRect(building);
				const Vector2 tileCenter = cc::ToRaylib(
					cc::TileToWorld(tile.x, tile.y) +
						cc::Vec2(cc::kHalfTile, cc::kHalfTile));
				if (CheckCollisionPointRec(tileCenter, footprint) &&
					CanRepairTarget(registry_, unit, id))
				{
					patient = id;
				}
			});
		}
		if (patient != kInvalidEntity)
		{
			IssueOrEnqueue(unit, ctx, queued,
						   QueuedOrder{ .kind = QueuedOrderKind::Repair, .target = patient });
			return true;
		}
	}
	if (unit.type == UnitType::Medic)
	{
		Entity patient = PickUnitAt(registry_, world);
		if (patient == kInvalidEntity ||
			!CanHealTarget(registry_, unit, patient))
		{
			patient = kInvalidEntity;
		}
		if (patient != kInvalidEntity)
		{
			IssueOrEnqueue(unit, ctx, queued,
						   QueuedOrder{ .kind = QueuedOrderKind::Repair, .target = patient });
			return true;
		}
	}
	if (registry_.Has<Cargo>(id))
	{
		const Entity picked = PickUnitAt(registry_, world);
		if (picked == id)
		{
			if (const Cargo *cargo = registry_.Get<Cargo>(id);
				cargo != nullptr && !cargo->passengers.empty())
			{
				IssueOrEnqueue(unit, ctx, queued,
							   QueuedOrder{ .kind = QueuedOrderKind::Unload, .pointA = unit.position });
				return true;
			}
		}
		else if (picked != kInvalidEntity &&
				 CanLoadTarget(registry_, id, unit, picked))
		{
			IssueOrEnqueue(unit, ctx, queued,
						   QueuedOrder{ .kind = QueuedOrderKind::Load, .target = picked });
			return true;
		}
	}
	return false;
}

void PlayingInput::HandleRightRelease(bool cancelledPlacement)
{
	const bool altDown = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
	if (input_.RightPressed() && !rightDrag_.active && !cancelledPlacement)
	{
		if (settings_.rightDragPan && !altDown)
		{
			pendingRightClick_ = true;
		}
		else
		{
			DispatchRightClickOrders();
		}
	}
	if (!input_.RightDown())
	{
		if (pendingRightClick_ && rightDragDist_ < 6.0f)
		{
			DispatchRightClickOrders();
		}
		pendingRightClick_ = false;
		rightDragDist_ = 0.0f;
	}
}

void PlayingInput::HandleLineDragRelease()
{
	if (rightDrag_.active && !input_.RightDown())
	{
		rightDrag_.active = false;
		const std::vector<Entity> squad = SelectedUnits();
		if (!squad.empty())
		{
			const auto [lineStart, lineEnd] =
				DraggedWorldLine(camera_, rightDrag_.start, input_.MouseScreen());
			formation::IssueLineFormationMoveFP(registry_, squad, map_, occ_, lineStart,
												lineEnd,
												HasMode(mode_, InteractionMode::SlowestSpeed));
			audio_.Play(SfxId::Confirm);
		}
	}
}
