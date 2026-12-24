# Does the fixed-step Release build still reach a Skirmish match from the title, show the 290/260 starting bank, and accept one move order and pause?

## Test contract

| Field | Value |
|---|---|
| Date | 2026-12-24 09:30 local |
| Build | `prj/bin/Release/conflict-converge.exe` |
| Commit | `46d8fa2`, working tree clean: no (Slice 1/2/4 changes uncommitted) |
| Client | 1200x675; window origin (352,147); client offset (8,31) |
| Run type | smoke |
| Question | Does the fixed-step Release build still reach a Skirmish match from the title, show the 290/260 starting bank, and accept one move order and pause? |
| Budget | 1 match, 8 actions, 10 minutes |
| Gates | `WAMCP_GUI=1`, `WAMCP_GUI_INPUT=1`, allowlist `conflict-converge.exe` |

## Runs

| Run | Started | Result | Capture prefix |
|---|---|---|---|
| 1 | 09:30 | completed: title to match, selection, move order, pause, resume all visible | `conflict-converge-20261224-0930` |

## Observations

| # | When | Where | Action | Observed | Believed | Evidence | Severity |
|---|---|---|---|---|---|---|---|
| 1 | 09:30:16 | title screen | capture only | Screen reads `CONFLICT CONVERGE`, `real-time strategy demo`, and buttons `Start Skirmish`, `Load Game`, `Settings`, `Map Editor`, `Quit`. | Title screen is ready. | `conflict-converge-20261224-093016-732.png` | none |
| 2 | 09:30:33 | Start Skirmish | click (600,224) | `Skirmish setup` shows six map rows, `AI difficulty` with Medium highlighted, disabled `Start match`, and `Back`. | Setup screen opens. | `conflict-converge-after-20261224-093033-006.png` | none |
| 3 | 09:30:42 | map list | click Crossroads row (600,87) | Crossroads row turns blue, the source line `by dev-team data/maps\crossroads.map` appears, and `Start match` moves down to y 421 and enables. | Crossroads is selected. | `conflict-converge-after-20261224-093042-289.png` | none |
| 4 | 09:30:51 | Start match | click (504,421), settle 2.0 s | Match view opens with blue base, depot, units, minimap, `60 FPS`, `Stockpile Iron: 310 Oil: 260`, `Selection No selection`, and Production reads `Need Bootcamp / Workshop`. | Match starts and HUD shows stock near the 290/260 setup bank plus early income. | `conflict-converge-after-20261224-093051-314.png` | none |
| 5 | 09:31:08 | running match | capture only | `Stockpile Iron: 515 Oil: 276`, `60 FPS`, Production panel is populated (`Inf`, `Veh`, `Bld`; `Rifle Infantry 25/0`, `Queue: 0`, `Cancel` disabled). | Base and Engineer income raise stock after the first capture. | `conflict-converge-20261224-093108-636.png` | none |
| 6 | 09:31:21 | selection | drag from (10,10) to (160,140) | Red selection box wraps the blue infantry squad. Selection reads `Rifle Infantry HP 100/100 Team 0`. Abilities shows `Hold`, `Guard`, `Patrol`, `AttackMove`, `Halt`; `Guard` has the green outline. | Drag selects the player squad and fills the command panel. | `conflict-converge-after-20261224-093121-960.png` | none |
| 7 | 09:31:31 | battlefield | right-click (680,480) | Green move markers appear and the selected squad is drawn farther down and right. Stockpile reads `Iron: 567 Oil: 299`. | Right-click issues a move order and the squad walks. | `conflict-converge-after-20261224-093131-655.png` | none |
| 8 | 09:31:43 | pause | key `p`, settle 0.5 s | A `Paused` modal covers the centre with `Resume`, camera/audio controls, `Remap hotkeys...`, `Quit to menu`, `Quit to desktop`. Behind it Stockpile reads `Iron: 590 Oil: 310`. | `p` opens pause and stops the simulation. | `conflict-converge-after-20261224-093143-793.png` | none |
| 9 | 09:31:52 and 09:32:00 | paused | capture twice, 8.6 s apart | Stockpile stays `Iron: 590 Oil: 310`, selection text is unchanged, and visible unit positions are unchanged. Pixel diff is 346 of 810,000 pixels (0.043%): FPS text at x 765-786, y 350-400 and a lower sprite strip at x 382-497, y 650-675. | Paused simulation state stays frozen; presentation text/sprites may still change. | `conflict-converge-20261224-093152-334.png`, `conflict-converge-20261224-093200-929.png` | minor |
| 10 | 09:32:27 | pause | key `p`, settle 0.7 s | Paused modal closes; squad is grouped near x 664-735, y 390-490; tooltip reads `Rifle Infantry HP 1...` and `Guard, Idle`; Stockpile reads `Iron: 592 Oil: 311`. | `p` resumes the match, the move order completes, and the squad returns to Guard, Idle. | `conflict-converge-after-20261224-093227-928.png` | none |

Severity: **blocker** (cannot proceed), **major** (repeated failure or a
materially wrong decision), **moderate** (friction with a workaround), **minor** (noticeable,
no outcome change).

## Positive observations

- Title to Crossroads match works through three fresh captures (observations 1-4).
- Stockpile, 60 FPS, Selection, Abilities and Production panels render readable text (observations 4-6).
- Selection, right-click move order, pause and resume each produce the expected visible state change (observations 6-10).
- Paused simulation state stays fixed across an 8.6 s capture gap (observation 9).

## Interpretation

- Observation 4 is not evidence that frame 1 starts at 310/260: the capture came 2.2 s after the click and live base/Engineer income had already ticked. Observation 5 (515/276 at ~17 s) is consistent with the 290/260 test bank plus 2 iron/s base income and 10 iron/s Engineer gathering. Exact frame-1 liquid is pinned by the `Skirmish` test, not by a screen capture.
- Observation 9 shows the pause gate freezes simulation state and unit positions, but the screen is not pixel-frozen. The remaining 0.043% delta sits in the FPS readout and a presentation sprite strip. This does not contradict the fixed-step pause rule, which only stops simulation time.
- Observation 10 shows the queued move order survives the pause and completes. No pause backlog or double-step is visible in the resume frame.
- This run is evidence for the 60 Hz Release path only. It does not test 120 Hz, uncapped frame rate, interpolation, or long-run timing drift.

## Fix candidates

| # | Observation | Change | Why | Risk |
|---|---|---|---|---|
| 1 | 9 | Freeze presentation-time sprite animation and FPS text while paused, if a pixel-identical paused frame is required. | Makes pause frames testable at 0.0 delta. | Removes live FPS feedback while paused and is outside the fixed-step scope. |

## Doc drift

| Topic | Source A says | Source B says | Action |
|---|---|---|---|
| Starting bank on first frame | `docs/BALANCE.md`: 290 iron / 260 oil liquid at frame 1. | Running HUD at 2.2 s: Iron 310 Oil 260; at ~17 s: Iron 515 Oil 276. | No drift found. The difference matches income ticks before the capture; unit and `Skirmish` tests pin 290/260. |

## Not tested

- No 120 Hz or uncapped render run; no interpolation check.
- No second match, no long-run drift, no save or load.
- No production completion, AI wave, victory or defeat path.
- No UI quit click; process control closed the run.
- No audio or frame-time measurement.

## Decision

The note ends here; the decision is the last word.

```
DECISION: keep
BECAUSE:  Observations 1-10 show the fixed-step Release build carries the title -> setup -> Crossroads match path, shows the expected stock income, selects and moves a squad, pauses the simulation state, and resumes the completed order.
CHANGE:   none
CONFIRM:  a human 120 Hz / uncapped playtest note checks for visible unit stepping; a separate note captures the 290/260 HUD at frame 1.
REVERSE:  a match fails to start, pause lets the stock or unit positions advance, or the first playable frame shows a bank other than 290/260 before income.
HANDOFF:  launch `prj/bin/Release/conflict-converge.exe`, choose Start Skirmish -> Crossroads -> Start match, read Stockpile within the first frame, drag a squad, right-click ground, press `p`, capture twice 2 s apart, then press `p` again.
```
