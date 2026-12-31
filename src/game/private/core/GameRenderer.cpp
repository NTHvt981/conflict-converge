#include "core/GameRenderer.h"

#include <cmath>
#include "economy/Building.h"
#include "units/Extensions.h"
#include "app/ui/Hud.h"
#include "core/MathUtils.h"
#include "app/ui/RmlUiHost.h"
#include "app/ui/RmlUiMenus.h"
#include "app/input/Selection.h"
#include "units/Unit.h"
#include <algorithm>
#include <string>
#include <vector>
#include "units/Combat.h"
#include "units/UnitTypeInfo.h"
#include "core/Cheats.h"
#include "app/ui/Cursor.h"

GameRenderer::GameRenderer(Art &art, GameCamera &camera, TileMap &map, Registry &registry,
						   FogOfWar &fog, ResourceNodes &nodes, Minimap &minimap, Pings &pings,
						   Vfx &vfx, PlayingInput &playingInput, MenuFlow &menu,
						   Simulation &sim, ResourceSystem &resources,
							HotkeyMap &hotkeys, InputManager &input, AICommander &ai,
							EventDispatcher &events, const int &replayCursor,
							const AIDifficulty &worldDifficulty, const float &menuStateTime,
							const float &shakeTrauma, RmlUiHost &rmlUi, RmlUiHud &rmlUiHud,
							RmlUiMenus &rmlUiMenus, std::function<void()> quitToMenu)
	: art_(art)
	, camera_(camera)
	, map_(map)
	, registry_(registry)
	, fog_(fog)
	, nodes_(nodes)
	, minimap_(minimap)
	, pings_(pings)
	, vfx_(vfx)
	, playingInput_(playingInput)
	, menu_(menu)
	, sim_(sim)
	, resources_(resources)
	, hotkeys_(hotkeys)
	, input_(input)
	, ai_(ai)
	, events_(events)
	, replayCursor_(replayCursor)
	, worldDifficulty_(worldDifficulty)
	, menuStateTime_(menuStateTime)
	, shakeTrauma_(shakeTrauma)
	, rmlUi_(rmlUi)
	, rmlUiHud_(rmlUiHud)
	, rmlUiMenus_(rmlUiMenus)
	, quitToMenu_(std::move(quitToMenu))
{
}

void GameRenderer::AdvanceWorldClock(float dtSeconds)
{
	if (dtSeconds <= 0.0f)
	{
		return;
	}
	const float period = static_cast<float>(Art::kTileFrames) * Art::kWaterFrameSeconds;
	worldTimeSeconds_ = std::fmod(worldTimeSeconds_ + dtSeconds, period);
}

void GameRenderer::DrawWorld()
{
	UpdateCursor();
	Camera2D shaken = camera_.view;
	if (shakeTrauma_ > 0.0f)
	{
		const float amount = ShakeMagnitude(shakeTrauma_);
		shaken.offset.x += static_cast<float>(GetRandomValue(-1000, 1000)) / 1000.0f * amount;
		shaken.offset.y += static_cast<float>(GetRandomValue(-1000, 1000)) / 1000.0f * amount;
	}
	BeginMode2D(shaken);
	DrawTerrainTiles();
	DrawBuildings();
	DrawPlacementGhost();
	DrawNodes();
	DrawUnits();
	DrawRallyMarkers();
	DrawProjectiles();
	vfx_.DrawWorld();
	DrawFogVeil();
	EndMode2D();
}

ConfirmChoice GameRenderer::DrawHudAndOverlays(int screenWidth, int screenHeight, float uiScale)
{
	DrawDragPreviews();
	DrawMinimapOverlays(screenWidth, screenHeight);
	sim_.RefreshProducers();
	ConfirmChoice hudChoice = ConfirmChoice::None;
	if (rmlUiHud_.IsReady())
	{
		hudChoice = rmlUiHud_.Draw(screenWidth, screenHeight, uiScale);
	}
	DrawHoverTooltip();
	DrawStateOverlays(screenWidth, screenHeight);
	return hudChoice;
}

void GameRenderer::DrawDragPreviews()
{
	if (playingInput_.IsDragging() && input_.LeftDown())
	{
		DrawRectangleLinesEx(
			NormalizeRect(playingInput_.DragStart(), input_.MouseScreen()), 1.0f, GREEN);
	}
	if (playingInput_.RepairDragActive() && input_.LeftDown() && playingInput_.AreaRepairMode())
	{
		DrawRectangleLinesEx(
			NormalizeRect(playingInput_.RepairDragStart(), input_.MouseScreen()), 1.0f, GREEN);
		std::vector<Entity> preview;
		CollectAreaRepairCandidates(
			registry_,
			DraggedWorldBox(camera_, playingInput_.RepairDragStart(), input_.MouseScreen()),
			kPlayerTeam, preview);
		for (const Entity id : preview)
		{
			Vector2 center = { 0.0f, 0.0f };
			if (const Unit *unit = registry_.Get<Unit>(id))
			{
				center = { unit->position.x + cc::kHalfTile, unit->position.y + cc::kHalfTile };
			}
			else if (const Building *building = registry_.Get<Building>(id))
			{
				const Rectangle fp = BuildingFootprintRect(*building);
				center = { fp.x + fp.width / 2.0f, fp.y + fp.height / 2.0f };
			}
			DrawCircleV(GetWorldToScreen2D(center, camera_.view), 4.0f, GREEN);
		}
	}
	if (playingInput_.IsRightDragging() && input_.RightDown())
	{
		DrawLineEx(playingInput_.RightDragStart(), input_.MouseScreen(), 2.0f, SKYBLUE);
		DrawCircleV(playingInput_.RightDragStart(), 3.0f, SKYBLUE);
		DrawCircleV(input_.MouseScreen(), 3.0f, SKYBLUE);
	}
}

void GameRenderer::DrawMinimapOverlays(int screenWidth, int screenHeight)
{
	if (menu_.settings.showMinimap)
	{
		DrawTextureRec(minimap_.target.texture,
					   { 0.0f, 0.0f, minimap_.screenRect.width, -minimap_.screenRect.height },
					   { minimap_.screenRect.x, minimap_.screenRect.y }, WHITE);
		DrawRectangleLinesEx(
			minimap_.ViewportRect(camera_.view, screenWidth, screenHeight, map_.Width(), map_.Height()),
			1.0f, WHITE);
		DrawRectangleLinesEx(minimap_.screenRect, 1.0f, DARKGRAY);
		for (const Ping &ping : pings_.Active())
		{
			const Vector2 blip = minimap_.WorldToMinimap(ping.worldPos, map_.Width(), map_.Height());
			const float pulse = 2.0f + ping.age * 2.0f;
			const Color color = ping.kind == PingKind::UnderAttack
									? Fade(RED, 1.0f - ping.age / 5.0f)
									: Fade(ORANGE, 1.0f - ping.age / 5.0f);
			DrawCircleV(blip, pulse, color);
		}
	}
}

void GameRenderer::DrawHoverTooltip()
{
	if (menu_.state == MenuState::Playing && !playingInput_.IsDragging() &&
		!playingInput_.PlaceDragActive() && !playingInput_.RepairDragActive() &&
		!playingInput_.IsRightDragging() && !playingInput_.PlacingType().has_value() &&
		!playingInput_.AttackGroundMode() && !playingInput_.AreaRepairMode())
	{
		const Entity hovered = PickUnitAt(registry_, input_.MouseWorld(camera_));
		if (UpdateHoverTooltip(hoverTip_, hovered, GetFrameTime(), kHoverTooltipDelay))
		{
			if (const Unit *unit = registry_.Get<Unit>(hoverTip_.hovered))
			{
				const bool isVisible =
					IsFogRevealed() || unit->teamID == kPlayerTeam ||
					fog_.IsVisible(kPlayerTeam, cc::WorldToTile(cc::ToGlm(unit->position)));
				if (isVisible)
				{
					const std::vector<std::string> lines = UnitTooltipLines(
						*unit, GetOrders(registry_, hoverTip_.hovered));
					int width = 0;
					for (const std::string &line : lines)
					{
						width = std::max(width, MeasureText(line.c_str(), 14));
					}
					const Vector2 mouse = input_.MouseScreen();
					const int tx = static_cast<int>(mouse.x) + 16;
					const int ty = static_cast<int>(mouse.y) + 20;
					DrawRectangle(tx - 4, ty - 4, width + 8,
								  static_cast<int>(lines.size()) * 18 + 4, Fade(BLACK, 0.75f));
					for (std::size_t i = 0; i < lines.size(); ++i)
					{
						Art::DrawUiText(&art_, lines[i].c_str(), tx, ty + static_cast<int>(i) * 18, 14,
								 RAYWHITE);
					}
				}
			}
		}
	}
	else
	{
		hoverTip_.hovered = kInvalidEntity;
		hoverTip_.time = 0.0f;
	}
}

void GameRenderer::DrawStateOverlays(int screenWidth, int screenHeight)
{
	if (menu_.state == MenuState::HotkeyRemap)
	{
		rmlUiMenus_.DrawRemapOverlay();
	}
	if (menu_.state == MenuState::ReplayViewer)
	{
		Art::DrawUiText(&art_, TextFormat("Replay %d/%d", replayCursor_ + 1, sim_.ReplayCount()), 8, 96, 16,
				 DARKGRAY);
		Art::DrawUiText(&art_, "Left/Right step - Esc exit", 8, 116, 14, Fade(DARKGRAY, 0.8f));
	}
	if (const float fade = MenuFadeAlpha(menuStateTime_); fade < 1.0f)
	{
		DrawRectangle(0, 0, screenWidth, screenHeight, Fade(BLACK, 1.0f - fade));
	}
	// Screen-space, over the world.
	rmlUi_.Render();
}

DEFINE_CHEAT_WIDGET(SHOW_UNIT_ID_TOGGLE, TOGGLE, false)
DEFINE_CHEAT_WIDGET(REVEAL_MAP_TOGGLE, TOGGLE, false)

namespace
{
Rectangle SquadSelectionBox(const Art &art, const Unit &unit, Entity id, bool atlasPath,
							Rectangle body)
{
	if (!atlasPath)
	{
		return body;
	}
	const SquadLayout squad = SquadSlots(unit.type, id, UnitHealthFraction(unit));
	const bool atlasCells =
		art.UseAtlas() && !art.UnitSprite(unit.type, false, id, 0.0f, 0).empty();
	const float s = Art::BaseArtScale(unit.type);
	float x0, y0, x1, y1;
	if (atlasCells)
	{
		x0 = unit.position.x + squad.slots[0].x + cc::kHalfTile - 16.0f * s;
		y0 = unit.position.y + squad.slots[0].y + cc::kHalfTile - 32.0f * s;
		x1 = unit.position.x + squad.slots[0].x + cc::kHalfTile + 16.0f * s;
		y1 = unit.position.y + squad.slots[0].y + cc::kHalfTile + 32.0f * s;
	}
	else
	{
		x0 = unit.position.x + squad.slots[0].x + cc::kQuarterTile;
		y0 = unit.position.y + squad.slots[0].y + cc::kQuarterTile;
		x1 = x0 + cc::kHalfTile;
		y1 = y0 + cc::kHalfTile;
	}
	for (int i = 1; i < squad.count; ++i)
	{
		float cx0, cy0, cx1, cy1;
		if (atlasCells)
		{
			cx0 = unit.position.x + squad.slots[i].x + cc::kHalfTile - 16.0f * s;
			cy0 = unit.position.y + squad.slots[i].y + cc::kHalfTile - 32.0f * s;
			cx1 = unit.position.x + squad.slots[i].x + cc::kHalfTile + 16.0f * s;
			cy1 = unit.position.y + squad.slots[i].y + cc::kHalfTile + 32.0f * s;
		}
		else
		{
			cx0 = unit.position.x + squad.slots[i].x + cc::kQuarterTile;
			cy0 = unit.position.y + squad.slots[i].y + cc::kQuarterTile;
			cx1 = cx0 + cc::kHalfTile;
			cy1 = cy0 + cc::kHalfTile;
		}
		x0 = std::min(x0, cx0);
		y0 = std::min(y0, cy0);
		x1 = std::max(x1, cx1);
		y1 = std::max(y1, cy1);
	}
	return { x0 - 2.0f, y0 - 2.0f, (x1 - x0) + 4.0f, (y1 - y0) + 4.0f };
}

struct UnitArtPath
{
	bool atlas = false;
	bool rectangles = false;

	static UnitArtPath Of(const Art &art)
	{
		return { art.UseAtlas(), art.UseRectangles() };
	}

	bool BodyRectangles() const
	{
		return rectangles && !atlas;
	}
};

struct UnitArtBox
{
	bool drawn = false;
	bool haveBox = false;
	Rectangle box = {};
};

void DrawRectFallback(const Art &art, const Unit &unit, Rectangle body)
{
	DrawRectangleRec(body, art.TeamTint(unit.teamID));
	if (unit.state == UnitState::Attacking)
	{
		DrawRectangleLinesEx(body, 2.0f, ORANGE);
	}
}

bool DrawSpriteAtlas(const Art &art, Entity id, const Unit &unit, Vector2 corner, Color tint,
					 bool moving, bool attacking, float animTime, UnitArtBox &out)
{
	const std::string sprite = art.UnitSprite(unit.type, moving, id, animTime,
											  static_cast<int>(unit.facing), attacking);
	if (sprite.empty())
	{
		return false;
	}
	art.DrawAtlasFrame(sprite, corner, tint, Art::BaseArtScale(unit.type));
	out.drawn = true;
	if (InfoOf(unit.type).isVehicle)
	{
		out.haveBox = art.SpriteDrawRect(sprite, corner, out.box, Art::BaseArtScale(unit.type));
	}
	return true;
}

UnitArtBox DrawArtLayers(const Art &art, Registry &registry, Entity id, Unit &unit,
						 UnitArtPath path)
{
	UnitArtBox box;
	if (const DeathFx *fx = registry.Get<DeathFx>(id); fx != nullptr)
	{
		const std::string sprite =
			art.UnitDeathSprite(unit.type, id,
								art.UnitDeathAnimSeconds(unit.type) - fx->timeLeft,
								static_cast<int>(unit.facing));
		if (!sprite.empty())
		{
			art.DrawAtlasFrame(sprite, { unit.position.x, unit.position.y },
							   art.TeamTint(unit.teamID), Art::BaseArtScale(unit.type));
			box.drawn = true;
		}
		return box;
	}
	const SquadLayout squad = SquadSlots(unit.type, id, UnitHealthFraction(unit));
	const bool moving = unit.state == UnitState::Moving;
	const bool attacking = unit.state == UnitState::Attacking;
	const float animTime = static_cast<float>(GetTime());
	const Color tint = art.TeamTint(unit.teamID);
	for (int i = 0; i < squad.count; ++i)
	{
		const Vector2 corner = { unit.position.x + squad.slots[i].x,
								 unit.position.y + squad.slots[i].y };
		if (path.atlas)
		{
			if (DrawSpriteAtlas(art, id, unit, corner, tint, moving, attacking, animTime, box))
			{
				continue;
			}
		}
		if (!path.rectangles)
		{
			const CombatState *combat = registry.Get<CombatState>(id);
			art.DrawUnit(unit.type, unit.teamID,
						 FrameForPhase(combat != nullptr ? combat->phase : AttackPhase::Ready),
						 corner);
		}
		else
		{
			DrawRectangleRec({ corner.x + 26.0f, corner.y + 26.0f, 12.0f, 12.0f }, tint);
		}
	}
	return box;
}

void DrawTurretLine(const Art &art, Registry &registry, Entity id, Vector2 center)
{
	const Unit *unit = registry.Get<Unit>(id);
	const Turret *turret = registry.Get<Turret>(id);
	if (unit == nullptr || turret == nullptr)
	{
		return;
	}
	const Vector2 muzzle = { center.x + std::cos(turret->facing) * 22.0f,
							 center.y + std::sin(turret->facing) * 22.0f };
	DrawLineEx(center, muzzle, 4.0f, art.TeamTint(unit->teamID));
}

void DrawSelectionOverlay(const Art &art, const Unit &unit, Entity id, Rectangle body,
						  UnitArtPath path, const UnitArtBox &box, Vector2 center)
{
	Rectangle selBox = SquadSelectionBox(art, unit, id, !path.BodyRectangles(), body);
	if (box.haveBox)
	{
		selBox = { box.box.x - 2.0f, box.box.y - 2.0f, box.box.width + 4.0f,
				   box.box.height + 4.0f };
	}
	DrawRectangleLinesEx(selBox, 3.0f, RED);
	const float fraction = UnitHealthFraction(unit);
	const float barY = selBox.y - 7.0f;
	DrawRectangle(static_cast<int>(selBox.x), static_cast<int>(barY),
				  static_cast<int>(selBox.width), 5, Fade(RED, 0.6f));
	DrawRectangle(static_cast<int>(selBox.x), static_cast<int>(barY),
				  static_cast<int>(selBox.width * fraction), 5, GREEN);
	if (unit.attackRange > 0)
	{
		DrawCircleLinesV(center, static_cast<float>(unit.attackRange), Fade(RED, 0.35f));
	}
}

void DrawControlGroupBadge(const Art &art, const Unit &unit, Entity id, Rectangle body,
						   UnitArtPath path)
{
	int lowestBit = 0;
	while (lowestBit < 9 && (unit.controlGroups & (1u << lowestBit)) == 0)
	{
		++lowestBit;
	}
	const Rectangle badgeBox = SquadSelectionBox(art, unit, id, !path.BodyRectangles(), body);
	Art::DrawUiText(&art, TextFormat("%d", (lowestBit + 1) % 10), static_cast<int>(badgeBox.x),
					static_cast<int>(badgeBox.y) - 14, 12, DARKBLUE);
}

void DrawCombatOverlays(Registry &registry, const Unit &unit, Entity id, Rectangle body,
						Vector2 center)
{
	const CombatState *combat = registry.Get<CombatState>(id);
	if (combat != nullptr && combat->hitFlashTime > 0.0f)
	{
		DrawRectangleRec(body, Fade(WHITE, 0.7f));
	}
	if (unit.state == UnitState::Attacking)
	{
		if (combat != nullptr)
		{
			if (const Unit *target = registry.Get<Unit>(combat->target))
			{
				const Vector2 targetCenter = { target->position.x + cc::kHalfTile,
											   target->position.y + cc::kHalfTile };
				DrawLineV(center, targetCenter, RED);
			}
		}
	}
	const Mover *mover = registry.Get<Mover>(id);
	if (mover != nullptr && mover->hasMoveOrder)
	{
		DrawCircleV(
			cc::ToRaylib(cc::ToGlm(mover->moveTarget) + cc::Vec2(cc::kHalfTile, cc::kHalfTile)),
			5.0f, GREEN);
	}
}

TileSheet RenderMaterialAt(const TileMap &map, int cellX, int cellY)
{
	const std::optional<cc::IVec2> tile =
		cc::RenderCellToTile(cellX, cellY, map.Width(), map.Height());
	if (!tile.has_value())
	{
		return TileSheet::Count;
	}
	return Art::RenderSheetFor(map.Get(*tile)).value_or(TileSheet::Count);
}
}

void GameRenderer::UpdateCursor()
{
	CursorIntent intent = CursorIntent::Default;
	if (playingInput_.PlacingType().has_value())
	{
		const cc::IVec2 tile = cc::WorldToTile(cc::ToGlm(input_.MouseWorld(camera_)));
		intent = CanPlaceBuilding(map_, &nodes_, *playingInput_.PlacingType(), tile.x, tile.y)
					 ? CursorIntent::Default
					 : CursorIntent::InvalidPlacement;
	}
	else if (playingInput_.AttackGroundMode())
	{
		intent = CursorIntent::Attack;
	}
	else
	{
		const Entity selectedId = SelectedUnit(registry_);
		const Unit *selected =
			selectedId != kInvalidEntity ? registry_.Get<Unit>(selectedId) : nullptr;
		intent = PredictCursorIntent(registry_, selected, input_.MouseWorld(camera_));
	}
	switch (intent)
	{
	case CursorIntent::Attack:
		SetMouseCursor(MOUSE_CURSOR_CROSSHAIR);
		break;
	case CursorIntent::Repair:
	case CursorIntent::Heal:
	case CursorIntent::Load:
		SetMouseCursor(MOUSE_CURSOR_POINTING_HAND);
		break;
	case CursorIntent::InvalidPlacement:
		SetMouseCursor(MOUSE_CURSOR_NOT_ALLOWED);
		break;
	case CursorIntent::Move:
		SetMouseCursor(MOUSE_CURSOR_ARROW);
		break;
	case CursorIntent::Default:
	default:
		SetMouseCursor(MOUSE_CURSOR_DEFAULT);
		break;
	}
}

void GameRenderer::DrawTerrainTiles()
{
	for (int y = 0; y < map_.Height(); ++y)
	{
		for (int x = 0; x < map_.Width(); ++x)
		{
			const Vector2 corner = cc::ToRaylib(cc::TileToWorld(x, y));
			const TerrainType terrain = map_.Get({ x, y });
			if (art_.UseRectangles())
			{
				if (terrain == TerrainType::Water)
				{
					DrawRectangleV(corner, { cc::TILE_SIZE, cc::TILE_SIZE }, SKYBLUE);
				}
				else if (terrain == TerrainType::Forest)
				{
					DrawRectangleV(corner, { cc::TILE_SIZE, cc::TILE_SIZE }, DARKGREEN);
				}
				else if (terrain == TerrainType::Rock)
				{
					DrawRectangleV(corner, { cc::TILE_SIZE, cc::TILE_SIZE }, GRAY);
				}
				DrawRectangleLinesEx({ corner.x, corner.y, cc::TILE_SIZE, cc::TILE_SIZE }, 1.0f,
									 LIGHTGRAY);
			}
			else
			{
				const TerrainType fillTerrain =
					terrain == TerrainType::Building ? TerrainType::Grass : terrain;
				const std::optional<TileSheet> sheet = Art::TileSheetFor(fillTerrain);
				if (sheet.has_value() && art_.HasTileSheet(*sheet))
				{
					for (int ry = 0; ry < cc::kRenderTilesPerAxis; ++ry)
					{
						for (int rx = 0; rx < cc::kRenderTilesPerAxis; ++rx)
						{
							const int cellX = x * cc::kRenderTilesPerAxis + rx;
							const int cellY = y * cc::kRenderTilesPerAxis + ry;
							const Vector2 cellCorner = { corner.x + rx * cc::kRenderTileSize,
														 corner.y + ry * cc::kRenderTileSize };
							const int frame = *sheet == TileSheet::Water
												  ? Art::WaterFrame(worldTimeSeconds_)
												  : Art::TileVariant(cellX, cellY);
							art_.DrawTileFill(*sheet, frame, cellCorner);
							if (art_.UseTileBlends())
							{
								const TileSheet neighbours[Art::kTileSides] = {
									RenderMaterialAt(map_, cellX, cellY - 1),
									RenderMaterialAt(map_, cellX + 1, cellY),
									RenderMaterialAt(map_, cellX, cellY + 1),
									RenderMaterialAt(map_, cellX - 1, cellY)
								};
								Art::TileBlendDraw draws[Art::kTileSides];
								const int count = Art::PlanTileBlends(*sheet, neighbours, draws);
								for (int i = 0; i < count; ++i)
								{
									art_.DrawTileBlend(draws[i].sheet, draws[i].piece,
													   cellCorner);
								}
							}
						}
					}
				}
				else if (terrain == TerrainType::Building)
				{
					art_.DrawTerrain(TerrainType::Grass, corner);
				}
				else
				{
					const TerrainType draw =
						Art::TileSheetFor(terrain).has_value() ? TerrainType::Grass : terrain;
					art_.DrawTerrain(draw, corner);
				}
			}
		}
	}
}

void GameRenderer::DrawBuildings()
{
	registry_.Each<Building>([&](Entity, const Building &building) {
		if (!IsFogRevealed() && building.teamID != kPlayerTeam &&
			!fog_.IsVisible(kPlayerTeam, cc::IVec2{ building.tileX, building.tileY }))
		{
			return;
		}
		const cc::IVec2 size = Footprint(building.type);
		const Vector2 corner = cc::ToRaylib(cc::TileToWorld(building.tileX, building.tileY));
		if (art_.UseRectangles())
		{
			const float w = static_cast<float>(size.x) * cc::TILE_SIZE;
			const float h = static_cast<float>(size.y) * cc::TILE_SIZE;
			const Color tint = building.type == BuildingType::Base         ? DARKGRAY
							   : building.type == BuildingType::Bootcamp ? BROWN
							   : building.type == BuildingType::Workshop ? DARKGREEN
																		 : GRAY;
			DrawRectangleV(corner, { w, h }, tint);
			const char *label = building.type == BuildingType::Base         ? "B"
								: building.type == BuildingType::Bootcamp ? "C"
								: building.type == BuildingType::Workshop ? "W"
																		  : "D";
			Art::DrawUiText(&art_, label, static_cast<int>(corner.x) + 6, static_cast<int>(corner.y) + 4, 24, WHITE);
		}
		else
		{
			const BuildingFrame frame =
				building.state == BuildingState::UnderConstruction
					? BuildingFrame::UnderConstruction
					: BuildingFrame::Operational;
			art_.DrawBuilding(building.type, building.teamID, building.tileX, building.tileY,
							  frame);
			if (building.hitFlashTime > 0.0f)
			{
				BeginBlendMode(BLEND_ADDITIVE);
				art_.DrawBuilding(building.type, building.teamID, building.tileX,
								  building.tileY, frame,
								  Fade(WHITE, (building.hitFlashTime / kHitFlashDuration) *
												  0.8f));
				EndBlendMode();
			}
		}
		if (building.isSelected)
		{
			const float w = static_cast<float>(size.x) * cc::TILE_SIZE;
			const float h = static_cast<float>(size.y) * cc::TILE_SIZE;
			DrawRectangleLinesEx({ corner.x, corner.y, w, h }, 3.0f, RED);
		}
		if (building.state == BuildingState::UnderConstruction)
		{
			const float w = static_cast<float>(size.x) * cc::TILE_SIZE;
			const float fraction = building.constructionTime / BuildingBuildTime(building.type);
			const float clamped = fraction < 0.0f ? 0.0f : (fraction > 1.0f ? 1.0f : fraction);
			DrawRectangle(static_cast<int>(corner.x), static_cast<int>(corner.y) - 10,
						  static_cast<int>(w), 6, LIGHTGRAY);
			DrawRectangle(static_cast<int>(corner.x), static_cast<int>(corner.y) - 10,
						  static_cast<int>(w * clamped), 6, DARKGREEN);
		}
		else if (building.state == BuildingState::Operational)
		{
			const float fraction = BuildingHealthFraction(building);
			if (building.isSelected || fraction < 1.0f)
			{
				const float w = static_cast<float>(size.x) * cc::TILE_SIZE;
				DrawRectangle(static_cast<int>(corner.x), static_cast<int>(corner.y) - 7,
							  static_cast<int>(w), 5, Fade(RED, 0.6f));
				DrawRectangle(static_cast<int>(corner.x), static_cast<int>(corner.y) - 7,
							  static_cast<int>(w * fraction), 5, GREEN);
			}
		}
	});
}

void GameRenderer::DrawPlacementGhost()
{
	if (playingInput_.PlacingType().has_value())
	{
		const cc::IVec2 tile = cc::WorldToTile(cc::ToGlm(input_.MouseWorld(camera_)));
		const cc::IVec2 fp = Footprint(*playingInput_.PlacingType());
		const Vector2 ghostCorner = cc::ToRaylib(cc::TileToWorld(tile.x, tile.y));
		const bool ok = CanPlaceBuilding(map_, &nodes_, *playingInput_.PlacingType(), tile.x, tile.y);
		DrawRectangleLinesEx({ ghostCorner.x, ghostCorner.y,
							   static_cast<float>(fp.x) * cc::TILE_SIZE,
							   static_cast<float>(fp.y) * cc::TILE_SIZE },
							 2.0f, ok ? GREEN : RED);
		Art::DrawUiText(&art_, TextFormat("Placing: %s (1-4 type, Z/Esc done)",
							BuildingTypeName(*playingInput_.PlacingType())),
				 static_cast<int>(ghostCorner.x), static_cast<int>(ghostCorner.y) - 20, 14,
				 ok ? DARKGREEN : RED);
	}
}

void GameRenderer::DrawNodes()
{
	nodes_.Each([&](const ResourceNode &node) {
		if (!IsFogRevealed() && !fog_.IsExplored(kPlayerTeam, node.tile))
		{
			return;
		}
		const Vector2 corner = cc::ToRaylib(cc::TileToWorld(node.tile.x, node.tile.y));
		const Vector2 center = { corner.x + cc::TILE_SIZE / 2.0f,
								 corner.y + cc::TILE_SIZE / 2.0f };
		if (art_.UseRectangles())
		{
			DrawCircleV(center, 14.0f, node.kind == ResourceKind::Iron ? GOLD : LIME);
		}
		else
		{
			art_.DrawNode(node.kind, center);
		}
		Art::DrawUiText(&art_, TextFormat("%.0f", node.amount), static_cast<int>(center.x) - 12,
				 static_cast<int>(center.y) - 8, 12, DARKGRAY);
	});
}

void GameRenderer::DrawUnits()
{
	registry_.Each<Unit>([&](Entity id, Unit &unit) { DrawUnitEntity(id, unit); });
}

void GameRenderer::DrawUnitEntity(Entity id, Unit &unit)
{
	if (IsEmbarked(registry_, id))
	{
		return; // inside a carrier: invisible until unloaded
	}
	if (!IsFogRevealed() && unit.teamID != kPlayerTeam &&
		!fog_.IsVisible(kPlayerTeam, cc::WorldToTile(cc::ToGlm(unit.position))))
	{
		return;
	}
	DEFINE_CHEAT_CODE(
		if (SHOW_UNIT_ID_TOGGLE.value())
		{
			Art::DrawUiText(&art_, TextFormat("%u", id),
							static_cast<int>(unit.position.x),
							static_cast<int>(unit.position.y), 12, YELLOW);
		}
	)
	const Rectangle body = { unit.position.x + cc::kQuarterTile,
							 unit.position.y + cc::kQuarterTile, cc::kHalfTile,
							 cc::kHalfTile };
	const Vector2 center = { body.x + cc::kQuarterTile, body.y + cc::kQuarterTile };
	const UnitArtPath path = UnitArtPath::Of(art_);
	UnitArtBox box;
	if (path.BodyRectangles())
	{
		DrawRectFallback(art_, unit, body);
	}
	else
	{
		box = DrawArtLayers(art_, registry_, id, unit, path);
	}
	if (!box.drawn)
	{
		DrawTurretLine(art_, registry_, id, center);
	}
	if (unit.isSelected)
	{
		DrawSelectionOverlay(art_, unit, id, body, path, box, center);
	}
	if (unit.controlGroups != 0)
	{
		DrawControlGroupBadge(art_, unit, id, body, path);
	}
	DrawCombatOverlays(registry_, unit, id, body, center);
}

void GameRenderer::DrawRallyMarkers()
{
	registry_.Each<Building>([&](Entity, const Building &building) {
		if (!building.isSelected || !ProducerCategory(building.type).has_value())
		{
			return;
		}
		const Vector2 center = cc::ToRaylib(cc::TileToWorld(building.rallyTile.x,
															 building.rallyTile.y) +
											cc::Vec2(cc::kHalfTile, cc::kHalfTile));
		art_.DrawRallyMarker(building.teamID, center);
	});
}

void GameRenderer::DrawProjectiles()
{
	registry_.Each<Projectile>([&](Entity, const Projectile &shell) {
		const float t = shell.flightTime > 0.0f
							? std::clamp(shell.elapsed / shell.flightTime, 0.0f, 1.0f)
							: 1.0f;
		const Vector2 ground = { shell.start.x + (shell.target.x - shell.start.x) * t,
								 shell.start.y + (shell.target.y - shell.start.y) * t };
		const float height = std::sin(3.141592653589793f * t) * 96.0f;
		DrawCircleV(ground, 8.0f, Fade(DARKGRAY, 0.4f));
		DrawCircleV({ ground.x, ground.y - height }, 10.0f, DARKGRAY);
	});
}

bool GameRenderer::IsFogRevealed() const
{
	bool isRevealed = false;
	DEFINE_CHEAT_CODE(isRevealed = REVEAL_MAP_TOGGLE.value();)
	return isRevealed;
}

void GameRenderer::DrawFogVeil()
{
	if (IsFogRevealed())
	{
		return;
	}
	for (int y = 0; y < map_.Height(); ++y)
	{
		for (int x = 0; x < map_.Width(); ++x)
		{
			const cc::IVec2 tile{ x, y };
			if (fog_.IsVisible(kPlayerTeam, tile))
			{
				continue;
			}
			const Vector2 corner = cc::ToRaylib(cc::TileToWorld(x, y));
			const Color veil =
				fog_.IsExplored(kPlayerTeam, tile) ? Fade(BLACK, 0.45f) : BLACK;
			DrawRectangleV(corner, { cc::TILE_SIZE, cc::TILE_SIZE }, veil);
		}
	}
}
