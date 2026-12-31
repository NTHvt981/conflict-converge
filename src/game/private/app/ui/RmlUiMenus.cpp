#include "app/ui/RmlUiMenus.h"

#include <cstdio>
#include <initializer_list>
#include <string_view>
#include "raylib.h"
#include <RmlUi/Core.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Input.h>
#include "app/data/Audio.h"
#include "app/match/Menu.h"
#include "app/ui/CursorHint.h"
#include "app/ui/RmlUiHost.h"
#include "app/ui/RmlUiWidgetAdapter.h"
#include "app/ui/UiIds.h"
#include "app/ui/UiWidget.h"
#include <filesystem>
#include <ranges>
#include "raygui.h"
#include "app/data/Art.h"
#include "app/input/Hotkeys.h"
#include "world/MapFile.h"
#include "app/save/SaveGame.h"
#include <memory>

namespace {

int RmlModifiers()
{
	int modifiers = 0;
	if (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL))
	{
		modifiers |= Rml::Input::KM_CTRL;
	}
	if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))
	{
		modifiers |= Rml::Input::KM_SHIFT;
	}
	if (IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT))
	{
		modifiers |= Rml::Input::KM_ALT;
	}
	return modifiers;
}

Rml::Input::KeyIdentifier RaylibKeyToRml(int key)
{
	switch (key)
	{
	case KEY_ENTER:
	case KEY_KP_ENTER:
		return Rml::Input::KI_RETURN;
	case KEY_BACKSPACE:
		return Rml::Input::KI_BACK;
	case KEY_DELETE:
		return Rml::Input::KI_DELETE;
	case KEY_LEFT:
		return Rml::Input::KI_LEFT;
	case KEY_RIGHT:
		return Rml::Input::KI_RIGHT;
	case KEY_UP:
		return Rml::Input::KI_UP;
	case KEY_DOWN:
		return Rml::Input::KI_DOWN;
	case KEY_HOME:
		return Rml::Input::KI_HOME;
	case KEY_END:
		return Rml::Input::KI_END;
	case KEY_TAB:
		return Rml::Input::KI_TAB;
	case KEY_LEFT_SHIFT:
		return Rml::Input::KI_LSHIFT;
	case KEY_RIGHT_SHIFT:
		return Rml::Input::KI_RSHIFT;
	case KEY_LEFT_CONTROL:
		return Rml::Input::KI_LCONTROL;
	case KEY_RIGHT_CONTROL:
		return Rml::Input::KI_RCONTROL;
	case KEY_LEFT_ALT:
		return Rml::Input::KI_LMENU;
	case KEY_RIGHT_ALT:
		return Rml::Input::KI_RMENU;
	default:
		break;
	}
	return Rml::Input::KI_UNKNOWN;
}

// Watched keys forwarded to RmlUi. Escape is deliberately absent: the game
// owns Esc through ShortcutBindings (Back action), so forwarding it would
// double-handle every press.
const int kWatchedKeys[] = {
	KEY_ENTER,
	KEY_KP_ENTER,
	KEY_BACKSPACE,
	KEY_DELETE,
	KEY_LEFT,
	KEY_RIGHT,
	KEY_UP,
	KEY_DOWN,
	KEY_HOME,
	KEY_END,
	KEY_TAB,
	KEY_LEFT_SHIFT,
	KEY_RIGHT_SHIFT,
	KEY_LEFT_CONTROL,
	KEY_RIGHT_CONTROL,
	KEY_LEFT_ALT,
	KEY_RIGHT_ALT,
};

// Mouse-only pump for the remap screen: capture polls GetKeyPressed
// directly (mirroring the raygui screen), so keys must not also reach RmlUi
// or a rebound Space/Enter would fire the focused button too.
void PumpMouse(Rml::Context *context)
{
	const int modifiers = RmlModifiers();
	const Vector2 mouse = GetMousePosition();
	context->ProcessMouseMove(static_cast<int>(mouse.x), static_cast<int>(mouse.y), modifiers);
	if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
	{
		context->ProcessMouseButtonDown(0, modifiers);
	}
	if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
	{
		context->ProcessMouseButtonUp(0, modifiers);
	}
}

void PumpInput(Rml::Context *context)
{
	const int modifiers = RmlModifiers();
	const Vector2 mouse = GetMousePosition();
	context->ProcessMouseMove(static_cast<int>(mouse.x), static_cast<int>(mouse.y), modifiers);
	if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
	{
		context->ProcessMouseButtonDown(0, modifiers);
	}
	if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
	{
		context->ProcessMouseButtonUp(0, modifiers);
	}
	if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT))
	{
		context->ProcessMouseButtonDown(1, modifiers);
	}
	if (IsMouseButtonReleased(MOUSE_BUTTON_RIGHT))
	{
		context->ProcessMouseButtonUp(1, modifiers);
	}
	const float wheel = GetMouseWheelMove();
	if (wheel != 0.0f)
	{
		context->ProcessMouseWheel(-wheel, modifiers);
	}
	for (const int key : kWatchedKeys)
	{
		if (IsKeyPressed(key))
		{
			context->ProcessKeyDown(RaylibKeyToRml(key), modifiers);
		}
		if (IsKeyReleased(key))
		{
			context->ProcessKeyUp(RaylibKeyToRml(key), modifiers);
		}
	}
	int codepoint = 0;
	while ((codepoint = GetCharPressed()) != 0)
	{
		context->ProcessTextInput(static_cast<Rml::Character>(codepoint));
	}
}

bool DispatchToTrees(std::initializer_list<UiWidget *> trees, Rml::Event &event,
					 Rml::Element *target)
{
	for (UiWidget *tree : trees)
	{
		if (DispatchUiEvent(tree, event, target))
		{
			return true;
		}
	}
	return false;
}

} // namespace

RmlUiMenus::RmlUiMenus(MenuFlow &menu, HotkeyMap &hotkeys, Art &art, Audio &audio,
					   EventDispatcher &events, MenuScreens &screens,
					   MenuCallbacks callbacks)
	: menu_(menu)
	, hotkeys_(hotkeys)
	, art_(art)
	, audio_(audio)
	, events_(events)
	, screens_(screens)
	, callbacks_(std::move(callbacks))
{
}

RmlUiMenus::~RmlUiMenus() = default;

bool RmlUiMenus::Init(RmlUiHost &host, const std::string &dataDir)
{
	if (ready_)
	{
		return true;
	}
	context_ = host.context();
	if (context_ == nullptr)
	{
		return false;
	}
	dataDir_ = dataDir;
	host_ = &host;
	menuDoc_ = Load("main_menu.rml");
	setupDoc_ = Load("skirmish_setup.rml");
	settingsDoc_ = Load("settings.rml");
	loadDoc_ = Load("load_game.rml");
	confirmDoc_ = Load("confirm.rml");
	remapDoc_ = Load("hotkey_remap.rml");
	if (menuDoc_ == nullptr || setupDoc_ == nullptr || settingsDoc_ == nullptr ||
		loadDoc_ == nullptr || confirmDoc_ == nullptr || remapDoc_ == nullptr)
	{
		Shutdown();
		return false;
	}
	menuDoc_->AddEventListener(Rml::EventId::Click, this);
	setupDoc_->AddEventListener(Rml::EventId::Click, this);
	settingsDoc_->AddEventListener(Rml::EventId::Click, this);
	settingsDoc_->AddEventListener(Rml::EventId::Change, this);
	loadDoc_->AddEventListener(Rml::EventId::Click, this);
	confirmDoc_->AddEventListener(Rml::EventId::Click, this);
	remapDoc_->AddEventListener(Rml::EventId::Click, this);
	BuildMainMenuWidgets();
	BuildSetupWidgets();
	BuildSettingsWidgets();
	BuildLoadWidgets();
	BuildConfirmWidgets();
	BuildRemapWidgets();
	PopulateMaps();
	hintEntries_.push_back({UiIds::BtnStart, {}});
	hint_.Bind(setupDoc_, UiIds::CursorHint, hintEntries_);
	ready_ = true;
	ShowState();
	return true;
}

void RmlUiMenus::Shutdown()
{
	if (context_ != nullptr)
	{
		for (Rml::ElementDocument *doc :
			 { menuDoc_, setupDoc_, settingsDoc_, loadDoc_, confirmDoc_, remapDoc_ })
		{
			if (doc != nullptr)
			{
				context_->UnloadDocument(doc);
			}
		}
		context_->Update();
	}
	menuDoc_ = setupDoc_ = settingsDoc_ = loadDoc_ = confirmDoc_ = remapDoc_ = nullptr;
	context_ = nullptr;
	host_ = nullptr;
	ready_ = false;
	mainMenuWidgets_.reset();
	setupWidgets_.reset();
	setupRows_ = nullptr;
	settingsWidgets_.reset();
	loadWidgets_.reset();
	confirmWidgets_.reset();
	remapWidgets_.reset();
	pendingChoice_ = ConfirmChoice::None;
}

bool RmlUiMenus::HandlesState() const
{
	if (!ready_)
	{
		return false;
	}
	switch (menu_.state)
	{
	case MenuState::MainMenu:
	case MenuState::SkirmishSetup:
	case MenuState::Settings:
	case MenuState::LoadGame:
	case MenuState::HotkeyRemap:
		return true;
	default:
		return false;
	}
}

void RmlUiMenus::HideAll()
{
	shown_ = false;
	for (Rml::ElementDocument *doc :
		 { menuDoc_, setupDoc_, settingsDoc_, loadDoc_, confirmDoc_, remapDoc_ })
	{
		if (doc != nullptr)
		{
			doc->Hide();
		}
	}
}

void RmlUiMenus::ReloadStyleSheets()
{
	if (!ready_)
	{
		return;
	}
	for (Rml::ElementDocument *doc :
		 { menuDoc_, setupDoc_, settingsDoc_, loadDoc_, confirmDoc_, remapDoc_ })
	{
		if (doc != nullptr)
		{
			doc->ReloadStyleSheet();
		}
	}
}

ConfirmChoice RmlUiMenus::Draw(int screenWidth, int screenHeight)
{
	if (menu_.state == MenuState::HotkeyRemap)
	{
		DrawRemapScreen(screenWidth, screenHeight);
		return ConfirmChoice::None;
	}
	// Audio parity with MenuScreens::Draw (menu branch owns music here).
	audio_.ApplySettings(menu_.settings.masterVolume, menu_.settings.musicVolume,
						 menu_.settings.sfxVolume, menu_.settings.mute);
	audio_.UpdateMusic();
	PumpInput(context_);
	if (!shown_ || menu_.state != shownState_ || menu_.ConfirmOpen() != shownConfirm_)
	{
		ShowState();
	}
	if (menu_.state == MenuState::SkirmishSetup)
	{
		hint_.Update(context_, !menu_.ConfirmOpen());
	}
	if (menu_.state == MenuState::Settings)
	{
		RefreshSettings();
	}
	host_->BeginFrame(screenWidth, screenHeight, menu_.settings.uiScale);
	BeginDrawing();
	ClearBackground(RAYWHITE);
	host_->Render();
	EndDrawing();
	const ConfirmChoice out = pendingChoice_;
	pendingChoice_ = ConfirmChoice::None;
	return out;
}

void RmlUiMenus::DrawRemapScreen(int screenWidth, int screenHeight)
{
	PumpMouse(context_);
	PollRemapCapture();
	HideAll();
	remapDoc_->Show();
	RefreshRemap();
	host_->BeginFrame(screenWidth, screenHeight, menu_.settings.uiScale);
	BeginDrawing();
	ClearBackground(RAYWHITE);
	host_->Render();
	EndDrawing();
}

void RmlUiMenus::DrawRemapOverlay()
{
	// World-branch use: the caller owns BeginDrawing and the HUD already
	// pumped the mouse this frame, so only poll + sync here.
	PollRemapCapture();
	HideAll();
	remapDoc_->Show();
	RefreshRemap();
}

void RmlUiMenus::ProcessEvent(Rml::Event &event)
{
	Rml::Element *target = event.GetTargetElement();
	if (target == nullptr)
	{
		return;
	}
	const Rml::EventId type = event.GetId();
	if (type != Rml::EventId::Click && type != Rml::EventId::Change)
	{
		return;
	}
	const std::initializer_list<UiWidget *> trees = { mainMenuWidgets_.get(),
													  setupWidgets_.get(),
													  settingsWidgets_.get(),
													  loadWidgets_.get(),
													  confirmWidgets_.get(),
													  remapWidgets_.get() };
	DispatchToTrees(trees, event, target);
}

Rml::ElementDocument *RmlUiMenus::Load(const std::string &file)
{
	return context_->LoadDocument(dataDir_ + "/" + file);
}

void RmlUiMenus::ShowState()
{
	HideAll();
	if (Rml::ElementDocument *doc = DocForState(menu_.state))
	{
		doc->Show();
	}
	if (menu_.ConfirmOpen())
	{
		confirmDoc_->Show(Rml::ModalFlag::Modal);
	}
	RefreshCurrent();
	shown_ = true;
	shownState_ = menu_.state;
	shownConfirm_ = menu_.ConfirmOpen();
}

Rml::ElementDocument *RmlUiMenus::DocForState(MenuState state)
{
	switch (state)
	{
	case MenuState::MainMenu:
		return menuDoc_;
	case MenuState::SkirmishSetup:
		return setupDoc_;
	case MenuState::Settings:
		return settingsDoc_;
	case MenuState::LoadGame:
		return loadDoc_;
	case MenuState::HotkeyRemap:
		return remapDoc_;
	default:
		return nullptr;
	}
}

void RmlUiMenus::RefreshCurrent()
{
	switch (menu_.state)
	{
	case MenuState::SkirmishSetup:
		RefreshSetup();
		break;
	case MenuState::Settings:
		RefreshSettings();
		break;
	case MenuState::LoadGame:
		RefreshLoad();
		break;
	case MenuState::HotkeyRemap:
		RefreshRemap();
		break;
	default:
		break;
	}
	if (menu_.ConfirmOpen())
	{
		RefreshConfirm();
	}
}

void RmlUiMenus::Announce(EventType type)
{
	Event bare;
	bare.type = type;
	events_.Dispatch(bare);
}

void RmlUiMenus::SetDisabled(Rml::Element *el, bool disabled)
{
	el->SetClass("disabled", disabled);
}

Rml::Element *RmlUiMenus::ById(Rml::ElementDocument *doc, std::string_view id)
{
	if (doc == nullptr)
	{
		return nullptr;
	}
	return doc->GetElementById(std::string(id));
}

void RmlUiMenus::SetRangeIn(Rml::ElementDocument *doc, std::string_view id, float value)
{
	if (Rml::Element *el = ById(doc, id))
	{
		if (auto *control = dynamic_cast<Rml::ElementFormControl *>(el))
		{
			char text[32];
			snprintf(text, sizeof(text), "%g", static_cast<double>(value));
			control->SetValue(text);
		}
	}
}

void RmlUiMenus::SetCheckIn(Rml::ElementDocument *doc, std::string_view id, bool checked)
{
	if (Rml::Element *el = ById(doc, id))
	{
		if (checked)
		{
			el->SetAttribute("checked", Rml::String("checked"));
		}
		else
		{
			el->RemoveAttribute("checked");
		}
	}
}

void RmlUiMenus::SetTextIn(Rml::ElementDocument *doc, std::string_view id, const std::string &text)
{
	if (Rml::Element *el = ById(doc, id))
	{
		el->SetInnerRML(text.c_str());
	}
}

void RmlUiMenus::PopulateMaps()
{
	std::string signature;
	for (const MapEntry &entry : menu_.setup.maps)
	{
		signature += entry.path;
		signature += '\n';
	}
	if (signature == mapCache_)
	{
		return;
	}
	mapCache_ = signature;
	Rml::Element *list = ById(setupDoc_, UiIds::MapList);
	while (Rml::Element *child = list->GetFirstChild())
	{
		list->RemoveChild(child);
	}
	const std::vector<MapEntry> &maps = menu_.setup.maps;
	for (const auto &[i, entry] : maps | std::views::enumerate)
	{
		Rml::ElementPtr item(setupDoc_->CreateElement("div"));
		const std::string id = UiIds::WithIndex(UiIds::MapRow, static_cast<int>(i));
		item->SetAttribute("id", Rml::String(id));
		item->SetAttribute("class", Rml::String("map-item"));
		char label[128];
		snprintf(label, sizeof(label), "%s (%dx%d)", entry.name.c_str(), entry.width,
				 entry.height);
		item->SetInnerRML(label);
		list->AppendChild(std::move(item));
	}
	BuildSetupRows();
}

void RmlUiMenus::RefreshSetup()
{
	PopulateMaps();
	for (std::size_t i = 0; i < menu_.setup.maps.size(); ++i)
	{
		const std::string id = UiIds::WithIndex(UiIds::MapRow, static_cast<int>(i));
		if (Rml::Element *el = ById(setupDoc_, id))
		{
			el->SetClass("selected", static_cast<int>(i) == menu_.setup.mapIndex);
		}
	}
	if (Rml::Element *detail = ById(setupDoc_, UiIds::MapDetail))
	{
		if (const MapEntry *sel = menu_.setup.SelectedMap())
		{
			char text[256];
			snprintf(text, sizeof(text), "by %s  %s", sel->author.empty() ? "-" : sel->author.c_str(),
					 sel->path.c_str());
			detail->SetInnerRML(text);
		}
		else
		{
			detail->SetInnerRML("");
		}
	}
	const int diff = static_cast<int>(menu_.setup.difficulty);
	for (int i = 0; i <= static_cast<int>(AIDifficulty::Hard); ++i)
	{
		const std::string id = UiIds::WithIndex(UiIds::DifficultyRow, i);
		if (Rml::Element *el = ById(setupDoc_, id))
		{
			el->SetClass("selected", i == diff);
		}
	}
	// The disabled class is visual-only; the click guard lives in the Start handler.
	if (Rml::Element *start = ById(setupDoc_, UiIds::BtnStart))
	{
		SetDisabled(start, !menu_.setup.CanStart());
	}
	hint_.SetText(UiIds::BtnStart,
				  !menu_.setup.CanStart() ? std::string("select a map first")
										  : std::string{});
}

void RmlUiMenus::RefreshSettings()
{
	SetRangeIn(settingsDoc_, UiIds::OptCamSpeed, menu_.settings.cameraSpeed);
	SetRangeIn(settingsDoc_, UiIds::OptMaster, menu_.settings.masterVolume);
	SetRangeIn(settingsDoc_, UiIds::OptMusic, menu_.settings.musicVolume);
	SetRangeIn(settingsDoc_, UiIds::OptSfx, menu_.settings.sfxVolume);
	SetRangeIn(settingsDoc_, UiIds::OptUiScale, menu_.settings.uiScale);
	SetCheckIn(settingsDoc_, UiIds::OptMinimap, menu_.settings.showMinimap);
	SetCheckIn(settingsDoc_, UiIds::OptHints, menu_.settings.showHints);
	SetCheckIn(settingsDoc_, UiIds::OptMute, menu_.settings.mute);
	SetCheckIn(settingsDoc_, UiIds::OptRightDrag, menu_.settings.rightDragPan);
	SetCheckIn(settingsDoc_, UiIds::OptColorBlind, menu_.settings.colorBlindMode);
	char text[32];
	snprintf(text, sizeof(text), "%g", static_cast<double>(menu_.settings.cameraSpeed));
	SetTextIn(settingsDoc_, UiIds::ValCamSpeed, text);
	snprintf(text, sizeof(text), "%g", static_cast<double>(menu_.settings.masterVolume));
	SetTextIn(settingsDoc_, UiIds::ValMaster, text);
	snprintf(text, sizeof(text), "%g", static_cast<double>(menu_.settings.musicVolume));
	SetTextIn(settingsDoc_, UiIds::ValMusic, text);
	snprintf(text, sizeof(text), "%g", static_cast<double>(menu_.settings.sfxVolume));
	SetTextIn(settingsDoc_, UiIds::ValSfx, text);
	snprintf(text, sizeof(text), "%g", static_cast<double>(menu_.settings.uiScale));
	SetTextIn(settingsDoc_, UiIds::ValUiScale, text);
}

void RmlUiMenus::BuildMainMenuWidgets()
{
	mainMenuWidgets_ = std::make_unique<UiWidget>("main_menu");

	mainMenuWidgets_->Add<UiButton>(UiIds::BtnSetup)->SetHandler([this] {
		menu_.OpenSetup(ListMaps("data/maps"));
		Announce(EventType::MenuAction);
		ShowState();
	});
	mainMenuWidgets_->Add<UiButton>(UiIds::BtnLoad)->SetHandler([this] {
		menu_.OpenLoad();
		Announce(EventType::MenuAction);
		ShowState();
	});
	mainMenuWidgets_->Add<UiButton>(UiIds::BtnSettings)->SetHandler([this] {
		menu_.OpenSettings();
		Announce(EventType::MenuAction);
		ShowState();
	});
	mainMenuWidgets_->Add<UiButton>(UiIds::BtnEditor)->SetHandler([this] {
		screens_.OpenEditor();
		Announce(EventType::MenuAction);
		ShowState();
	});
	mainMenuWidgets_->Add<UiButton>(UiIds::BtnQuit)->SetHandler([this] {
		menu_.OpenQuitConfirm();
		Announce(EventType::MenuAction);
		ShowState();
	});
}

void RmlUiMenus::BuildSetupWidgets()
{
	setupWidgets_ = std::make_unique<UiWidget>("skirmish_setup");
	setupRows_ = setupWidgets_->Add<UiList>("setup-rows");

	for (int row = 0; row <= static_cast<int>(AIDifficulty::Hard); ++row)
	{
		setupWidgets_->Add<UiButton>(UiIds::WithIndex(UiIds::DifficultyRow, row), [this, row] {
			menu_.SelectDifficulty(static_cast<AIDifficulty>(row));
			ShowState();
		});
	}

	setupWidgets_->Add<UiButton>(UiIds::BtnStart)->SetHandler([this] {
		// No announce here, matching the raygui Start path.
		if (const MapEntry *selected = menu_.setup.SelectedMap();
			selected != nullptr && menu_.StartMatch())
		{
			callbacks_.startMatch(selected->path, menu_.setup.difficulty);
		}
		ShowState();
	});
	setupWidgets_->Add<UiButton>(UiIds::BtnBackRight)->SetHandler([this] {
		menu_.OpenMainMenu();
		Announce(EventType::MenuAction);
		ShowState();
	});
}

void RmlUiMenus::BuildSetupRows()
{
	setupRows_->Clear();
	for (int row = 0; row < static_cast<int>(menu_.setup.maps.size()); ++row)
	{
		setupRows_->Add<UiButton>(UiIds::WithIndex(UiIds::MapRow, row), [this, row] {
			menu_.SelectMap(row);
			ShowState();
		});
	}
}

// Setters must not call RefreshSettings: programmatic SetValue/SetAttribute
// re-dispatches Change back into this listener, so the refresh would recurse.
void RmlUiMenus::BuildSettingsWidgets()
{
	settingsWidgets_ = std::make_unique<UiWidget>("settings");

	settingsWidgets_->Add<UiButton>(UiIds::BtnSettingsBack)->SetHandler([this] {
		menu_.settings.hotkeyOverrides = hotkeys_.Overrides();
		SaveSettings(menu_.settings, kSettingsPath);
		menu_.OpenMainMenu();
		Announce(EventType::MenuAction);
		ShowState();
	});
	settingsWidgets_->Add<UiButton>(UiIds::BtnRemap)->SetHandler([this] {
		BeginRemap(MenuState::Settings);
		ShowState();
	});

	settingsWidgets_->Add<UiSlider>(
		UiIds::OptCamSpeed, [this](float value) { menu_.settings.cameraSpeed = value; }, 100.0f,
		800.0f);
	settingsWidgets_->Add<UiSlider>(
		UiIds::OptMaster, [this](float value) { menu_.settings.masterVolume = value; }, 0.0f, 1.0f);
	settingsWidgets_->Add<UiSlider>(
		UiIds::OptMusic, [this](float value) { menu_.settings.musicVolume = value; }, 0.0f, 1.0f);
	settingsWidgets_->Add<UiSlider>(
		UiIds::OptSfx, [this](float value) { menu_.settings.sfxVolume = value; }, 0.0f, 1.0f);
	settingsWidgets_->Add<UiSlider>(
		UiIds::OptUiScale,
		[this](float value) {
			menu_.settings.uiScale = value;
			GuiSetStyle(DEFAULT, TEXT_SIZE, static_cast<int>(10 * value));
		},
		0.75f, 2.0f);

	settingsWidgets_->Add<UiToggle>(UiIds::OptMinimap, [this](bool value) {
		menu_.settings.showMinimap = value;
	});
	settingsWidgets_->Add<UiToggle>(UiIds::OptHints, [this](bool value) {
		menu_.settings.showHints = value;
	});
	settingsWidgets_->Add<UiToggle>(UiIds::OptMute, [this](bool value) {
		menu_.settings.mute = value;
	});
	settingsWidgets_->Add<UiToggle>(UiIds::OptRightDrag, [this](bool value) {
		menu_.settings.rightDragPan = value;
	});
	settingsWidgets_->Add<UiToggle>(UiIds::OptColorBlind, [this](bool value) {
		menu_.settings.colorBlindMode = value;
		art_.SetColorBlindMode(value);
	});
}

void RmlUiMenus::BuildConfirmWidgets()
{
	confirmWidgets_ = std::make_unique<UiWidget>("confirm");

	confirmWidgets_->Add<UiButton>(UiIds::BtnYes)->SetHandler([this] {
		pendingChoice_ = ConfirmChoice::Yes;
		ShowState();
	});
	confirmWidgets_->Add<UiButton>(UiIds::BtnNo)->SetHandler([this] {
		pendingChoice_ = ConfirmChoice::No;
		ShowState();
	});
}

void RmlUiMenus::BuildLoadWidgets()
{
	loadWidgets_ = std::make_unique<UiWidget>("load_game");

	for (int slot = 0; slot < 4; ++slot)
	{
		loadWidgets_->Add<UiButton>(UiIds::WithIndex(UiIds::SlotRow, slot), [this, slot] {
			// The disabled class is visual-only, so re-check filled before loading.
			const std::string path = slot == 0 ? "data/quicksave.ccpb" : SaveSlotPath(slot);
			std::error_code ec;
			if (std::filesystem::exists(path, ec) && !ec)
			{
				callbacks_.loadSlot(path);
			}
			ShowState();
		});
	}

	loadWidgets_->Add<UiButton>(UiIds::BtnLoadBack)->SetHandler([this] {
		menu_.OpenMainMenu();
		Announce(EventType::MenuAction);
		ShowState();
	});
	loadWidgets_->Add<UiButton>(UiIds::BtnReplay)->SetHandler([this] {
		if (ReplayFrameCount(kReplayDir) > 0)
		{
			callbacks_.watchReplay();
		}
		ShowState();
	});
}

void RmlUiMenus::RefreshLoad()
{
	for (int i = 0; i < 4; ++i)
	{
		const std::string id = UiIds::WithIndex(UiIds::SlotRow, i);
		const std::string path = i == 0 ? "data/quicksave.ccpb" : SaveSlotPath(i);
		std::error_code ec;
		const bool filled = std::filesystem::exists(path, ec) && !ec;
		if (Rml::Element *el = ById(loadDoc_, id))
		{
			SetDisabled(el, !filled);
		}
	}
	if (Rml::Element *replay = ById(loadDoc_, UiIds::BtnReplay))
	{
		SetDisabled(replay, ReplayFrameCount(kReplayDir) <= 0);
	}
}

void RmlUiMenus::RefreshConfirm()
{
	// Texts match the confirm.rml dialog exactly.
	const bool quitting = menu_.confirm == ConfirmKind::QuitApp;
	SetTextIn(confirmDoc_, UiIds::ConfirmTitle,
			  quitting ? "Quit Conflict Converge?" : "Return to main menu?");
	SetTextIn(confirmDoc_, UiIds::ConfirmSub,
			  quitting ? "Close the game?" : "Abandon the current match?");
}

void RmlUiMenus::BeginRemap(MenuState returnTo)
{
	remapArming_ = -1;
	remapConflictAction_.clear();
	remapReturn_ = returnTo;
	Announce(EventType::MenuAction);
	menu_.state = MenuState::HotkeyRemap;
}

bool RmlUiMenus::CancelRemapCapture()
{
	if (!ready_ || menu_.state != MenuState::HotkeyRemap)
	{
		return false;
	}
	if (remapArming_ >= 0)
	{
		remapArming_ = -1;
	}
	else
	{
		remapConflictAction_.clear();
		menu_.state = remapReturn_;
	}
	return true;
}

void RmlUiMenus::RefreshRemap()
{
	const std::string signature = RemapSignature();
	if (signature != remapCache_)
	{
		remapCache_ = signature;
		PopulateRemapRows();
	}
	if (remapArming_ >= 0)
	{
		SetTextIn(remapDoc_, UiIds::RemapStatus, "Press a key for the armed action (Esc cancels)");
	}
	else if (!remapConflictAction_.empty())
	{
		const std::optional<std::string> owner = hotkeys_.ActionForKey(remapConflictKey_);
		char text[128];
		snprintf(text, sizeof(text), "'%s' already fires '%s' - click the row again to steal it.",
				 HotkeyDisplayName(remapConflictKey_), owner.has_value() ? owner->c_str() : "?");
		SetTextIn(remapDoc_, UiIds::RemapStatus, text);
	}
	else
	{
		SetTextIn(remapDoc_, UiIds::RemapStatus,
				  "Click a key to rebind it. Digits/Alt (Tier 2) are fixed.");
	}
}

std::string RmlUiMenus::RemapSignature() const
{
	std::string signature;
	for (int i = 0; i < NumHotkeyDefs(); ++i)
	{
		signature += kHotkeyDefs[i].action;
		signature += '=';
		signature += std::to_string(hotkeys_.KeyFor(kHotkeyDefs[i].action));
		signature += ';';
	}
	signature += "armed=" + std::to_string(remapArming_);
	signature += ";conflict=" + remapConflictAction_;
	return signature;
}

void RmlUiMenus::BuildRemapWidgets()
{
	remapWidgets_ = std::make_unique<UiWidget>("hotkey_remap");
	remapWidgets_->Add<UiButton>(UiIds::BtnRemapBack)->SetHandler([this] {
		remapArming_ = -1;
		remapConflictAction_.clear();
		Announce(EventType::MenuAction);
		menu_.state = remapReturn_;
		ShowState();
	});
	for (int row = 0; row < NumHotkeyDefs(); ++row)
	{
		remapWidgets_->Add<UiButton>(UiIds::WithIndex(UiIds::RemapKeyRow, row),
									 [this, row] { ActivateRemapRow(row); });
	}
}

void RmlUiMenus::ActivateRemapRow(int row)
{
	if (row < 0 || row >= NumHotkeyDefs())
	{
		return;
	}
	const std::string action = kHotkeyDefs[row].action;
	// Mirror the raygui row button: a second click on the conflict row
	// steals the key, otherwise the click toggles arming.
	if (!remapConflictAction_.empty() && remapConflictAction_ == action)
	{
		hotkeys_.Rebind(action, remapConflictKey_);
		callbacks_.hotkeysRebound();
		menu_.settings.hotkeyOverrides = hotkeys_.Overrides();
		SaveSettings(menu_.settings, kSettingsPath);
		remapConflictAction_.clear();
		remapArming_ = -1;
	}
	else
	{
		remapArming_ = (remapArming_ == row) ? -1 : row;
		remapConflictAction_.clear();
	}
	ShowState();
}

void RmlUiMenus::PopulateRemapRows()
{
	const int defCount = NumHotkeyDefs();
	const int perCol = (defCount + 1) / 2;
	Rml::Element *cols[2] = {
		ById(remapDoc_, UiIds::HkColA),
		ById(remapDoc_, UiIds::HkColB),
	};
	for (int col = 0; col < 2; ++col)
	{
		while (Rml::Element *child = cols[col]->GetFirstChild())
		{
			cols[col]->RemoveChild(child);
		}
	}
	for (int i = 0; i < defCount; ++i)
	{
		const HotkeyDef &def = kHotkeyDefs[i];
		Rml::ElementPtr row(remapDoc_->CreateElement("div"));
		const std::string rowId = UiIds::WithIndex(UiIds::RemapRow, i);
		row->SetAttribute("id", Rml::String(rowId));
		row->SetAttribute("class", Rml::String("hkrow"));
		if (remapArming_ == i)
		{
			row->SetClass("armed", true);
		}
		Rml::ElementPtr label(remapDoc_->CreateElement("span"));
		label->SetAttribute("class", Rml::String("hklabel"));
		label->SetInnerRML(def.label);
		Rml::ElementPtr key(remapDoc_->CreateElement("button"));
		const std::string keyId = UiIds::WithIndex(UiIds::RemapKeyRow, i);
		key->SetAttribute("id", Rml::String(keyId));
		key->SetAttribute("class", Rml::String("hkkey"));
		const int effective = hotkeys_.KeyFor(def.action);
		std::string keyText = effective <= 0 ? "-" : HotkeyDisplayName(effective);
		if (def.chord)
		{
			keyText = "Shift+" + keyText;
		}
		if (remapArming_ == i)
		{
			keyText = "press a key...";
		}
		key->SetInnerRML(keyText.c_str());
		Rml::Element *rowRaw = row.get();
		rowRaw->AppendChild(std::move(label));
		rowRaw->AppendChild(std::move(key));
		cols[i / perCol]->AppendChild(std::move(row));
	}
}

void RmlUiMenus::PollRemapCapture()
{
	if (remapArming_ < 0)
	{
		return;
	}
	// Mirror the raygui capture: Esc/modifiers never bind; the queue drains
	// here after input_.Update already ran (shortcuts processed first).
	int pressed = 0;
	int candidate = 0;
	while ((pressed = GetKeyPressed()) != 0)
	{
		if (pressed != KEY_ESCAPE && pressed != KEY_LEFT_SHIFT &&
			pressed != KEY_RIGHT_SHIFT && pressed != KEY_LEFT_CONTROL &&
			pressed != KEY_RIGHT_CONTROL && pressed != KEY_LEFT_ALT &&
			pressed != KEY_RIGHT_ALT)
		{
			candidate = pressed;
			break;
		}
	}
	if (candidate == 0)
	{
		return;
	}
	const std::string action = kHotkeyDefs[remapArming_].action;
	const std::optional<std::string> owner = hotkeys_.ActionForKey(candidate);
	if (owner.has_value() && *owner != action)
	{
		remapConflictAction_ = action;
		remapConflictKey_ = candidate;
	}
	else
	{
		hotkeys_.Rebind(action, candidate);
		callbacks_.hotkeysRebound();
		menu_.settings.hotkeyOverrides = hotkeys_.Overrides();
		SaveSettings(menu_.settings, kSettingsPath);
		remapArming_ = -1;
	}
}
