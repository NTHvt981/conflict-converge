# Post-measurement follow-ups (planned)

Status: implemented 2026-12-24. Slices 1, 2 and 4 landed. Slice 3 waits for
a manual 120 Hz playtest that shows stepping.

## Measured basis

Probe run on Release x64, commit `46d8fa2`, Core i7-12650H, MSVC 19.36.
Raw probe files live in the local knowledge database under
`snippets/probe-cc-release/`.

| Case | Result | Condition |
| --- | --- | --- |
| Existing 200-unit sweep | 0.073–0.082 ms/frame | 40x30 open grid, 600 frames |
| Full `Simulation::Step`, 200 units | 0.253–0.263 ms/step | 40x30 open grid, sandbox, no AI |
| 200 path orders, distinct goals | 1.42–1.89 ms per batch | 24x18–28x20 maps |
| One shared goal, 200 path orders | 2.76–2.84 ms per batch | 40x30 open grid |
| Step split | movement 72–73%, fog 13.5–14.8%, combat VFX 4.7%, attack SFX 3.8–3.9%, retreat 3.3–3.4%, economy 0.6%, other ≤1% | Same sandbox run |

The full step had about 65x headroom at 60 Hz. AI commander time was skipped
in the sandbox case. The loop still calls `sim_.Step(GetFrameTime())` with no
accumulator (`src/game/private/core/Game.cpp`).

## Order

1. Add a full-step performance test with AI enabled.
2. Add a fixed-step simulation clock and route the Playing loop through it.
3. Add render interpolation only if playtests show visible stepping.
4. Settle the 1v1 economy rule, then run one balance trial.

Keep flow fields, ECS, renderer optimisation and a new replay format out of
this plan.

## Slice 1: full-step budget test

Goal: close the measurement gap before changing the loop.

Files:

- `tests/integration-tests/perf_tests.cpp`
- `tests/main.cpp` only if a new suite name is added

Steps:

1. Reuse the headless fixture shape from
   `tests/unit-tests/simulation_tests.cpp`. Build a 2v2 world from
   `BuildSkirmish` on `data/maps/twin_falls_2v2.map` with
   `AIDifficulty::Medium`.
2. Fill both teams to 200 mixed units with `SpawnPrepaid`. Add move or
   attack-move orders so the run includes path following and combat.
3. Run 600 fixed steps of `Simulation::Step(1.0f / 60.0f)` with AI enabled.
4. Time each step separately. Print mean, p95, worst step, total time and
   alive count before and after.
5. Pin a generous ceiling in the style of the existing `Perf` test. Set it
   after the first Debug and Release runs. Do not set a tight CI limit from
   one machine.

Gate:

- `prj/bin/Release/conflict-converge-test.exe --filter=Perf` prints the new
  full-step rows and passes with zero failures.
- The same command passes in Debug.
- The existing 200-unit sweep stays in place.

If p95 crosses the frame budget here, profile `RunUnitMovementFrame` and
fog first. Pathfinding is not the first suspect at current map size.

## Slice 2: fixed-step simulation clock

Goal: make the simulation advance in fixed steps without changing 60 Hz feel.

New files:

- `src/game/public/core/SimClock.h`
- `src/game/private/core/SimClock.cpp`
- `tests/unit-tests/sim_clock_tests.cpp`

Edited files:

- `src/game/public/core/Game.h`
- `src/game/private/core/Game.cpp`
- `src/game/private/core/MatchController.cpp` if clock reset needs a match hook
- `tests/main.cpp`
- `docs/features/game-update-decomposition.md` when the slice ships

Run `premake5 vs2022` after adding files.

Rules:

| Rule | Value |
| --- | --- |
| Fixed step | `1.0f / 60.0f` s, matching current tuning |
| Accumulator type | `double` |
| Incoming frame clamp | `4 * kSimDt` |
| Max steps per frame | 4 |
| Leftover time | Keep in accumulator as `alpha = accumulator / kSimDt` |
| Pause, menus, replay viewer, cheat capture | Do not feed the accumulator |
| Match start, load, quit to menu | Reset the clock |
| Input | Dispatch once per frame before the step loop |
| Presentation timers | Stay on frame time (`AdvanceWorldClock`, pings, shake, UI fades) |

`Simulation::Step(float dt)` keeps its parameter. Headless tests can still
call it directly. Only `Game` supplies `kSimDt` in the live loop.

Replay recording keeps the 2 s snapshot cadence. At 60 Hz that becomes 120
ticks per snapshot. The replay viewer stays a snapshot slideshow.

Tests to add:

- A 60 Hz frame produces one step.
- A 144 Hz frame produces 0 or 1 step and the average rate stays 60 Hz.
- A 30 Hz frame produces two steps.
- A long hitch is clamped to four steps and does not spiral.
- A pause does not bank time for resume.
- Reset clears the accumulator and alpha.
- Two runs from one fixture with the same orders and fixed steps produce
  matching `SaveWorld` output.

If the determinism check fails, find the unordered container or wall-clock
read in the simulation path before changing save format. Do not widen the
check to hide a mismatch.

Acceptance:

- `conflict-converge-test.exe` suites pass in Debug and Release.
- `prj/bin/Debug/conflict-converge-e2e.exe` passes.
- A manual 60 Hz playtest shows no feel change and no pause drift.

## Slice 3: render interpolation, only if needed

Run a playtest at 60 Hz, 120 Hz and an uncapped frame rate after Slice 2.
If units visibly step or jitter, add interpolation for unit positions.
Keep VFX, projectiles, camera shake and UI on presentation time. Add a small
unit test for the interpolation helper. If no stepping appears, defer this
slice.

## Slice 4: 1v1 economy decision

No balance edit starts before this choice. The code facts today:

| Quantity | Value |
| --- | --- |
| Player starting credit | 1,000 iron / 500 oil |
| Setup spend before frame 1 | 510 iron / 140 oil |
| Liquid at frame 1 | 490 iron / 360 oil |
| 1v1 map pool (2 iron + 2 oil nodes) | 400 iron / 300 oil |
| `twin_falls_2v2` pool (6 iron + 8 oil nodes) | 1,200 iron / 1,200 oil |
| Fifth Engineer on a 1v1 map | Earns zero |

Decision options:

1. **Army-first 1v1.** Keep the bank. Write the liquid/committed split and
   the node cap into `docs/BALANCE.md` and the HUD or help text. Fifth
   Engineers stay repair and scout units.
2. **Make harvesting matter.** Change one lever per trial. First trial:
   lower the player credit to 800 iron / 400 oil, which leaves 290 iron /
   260 oil after setup. Run the full suite, the AI ladder soak and a playtest.
3. **Make Engineers useful on every map.** Add nodes per team or allow more
   than one Engineer per node with a return curve. This touches
   `NodeHarvesters` and AI harvester targets. It needs its own design pass.

After the choice, add or update a `Skirmish` test that pins the starting
liquid bank and the 1v1 node count. Update `docs/BALANCE.md` in the same
change. The AI ladder soak margin is about 2%, so run the full suite alone
for each balance edit.

## Verification commands

```
premake5 vs2022
msbuild prj/ConflictConverge.sln /p:Configuration=Debug /p:Platform=x64
prj/bin/Debug/conflict-converge-test.exe
msbuild prj/conflict-converge-test.vcxproj /p:Configuration=Release /p:Platform=x64
prj/bin/Release/conflict-converge-test.exe --filter=Perf
prj/bin/Debug/conflict-converge-e2e.exe
```

## Landed (2026-12-24)

- Slice 1: `Perf` now runs the full-step 2v2 AI case. Release measured
  0.62–1.04 ms/step mean, 0.86–1.69 ms p95 and 2.4–5.7 ms max over runs;
  Debug takes about 7.3 s under the 60 s ceiling.
- Slice 2: `SimClock` drives `Game` in fixed 1/60 s steps (4-step clamp
  and cap). The `SimClock` suite passes in Debug and Release, including
  byte-identical `SaveWorld` output from two fixed-step runs. The e2e
  binary passes.
- Slice 4: trial credit is 800 iron / 400 oil, leaving 290 iron / 260 oil
  liquid at frame 1. `Skirmish` tests pin that bank and the 4 / 14 node
  counts, and `docs/BALANCE.md` records the live numbers. The AI ladder
  soak still ends with the favored side winning.
- Slice 3: deferred. Render interpolation stays out until a manual 120 Hz
  playtest shows visible stepping.

## Decisions needed before later slices

| Decision | Needed before | Recommended default |
| --- | --- | --- |
| Economic direction: army-first, harvest-matters, or multi-worker nodes | Slice 4 | Run one trial of option 2 with credit 800/400 |
| Fixed step: 60 Hz or 30 Hz | Slice 2 | 60 Hz, to keep current tuning |
| Render interpolation | Slice 3 | Add only after a playtest shows stepping |
