# Playtests

One note per question, written from a run of the real build. A note keeps
observations separate from interpretation and fixes, and ends in exactly one
decision: keep, retune, or kill.

The agent skill that drives a run lives in `.opencode/skills/playtest/`
(local, gitignored). This directory is the versioned protocol and record, so a
note means the same thing on another machine and a year later.

## Files

| File | Holds |
|---|---|
| `README.md` | this protocol, the playtest index, the decision log |
| `_template.md` | the note to copy for a new run |
| `recipes.md` | click paths and coordinates verified against a build |
| `evals.md` | what a good run of the skill looks like; used when the skill changes |
| `YYYY-MM-DD-<slug>.md` | one playtest note |
| `evidence/<note-slug>/` | at most the decisive frames, when words lose the finding |

## Rules

1. **One question per note.** A note that answers three questions decides
   nothing. If a second question appears mid-run, finish this note and open
   another.
2. **Record before interpreting.** Observations come first and describe pixels:
   what was on screen, what was clicked, what appeared. Interpretation comes
   later and cites observation numbers.
3. **Fixes are candidates, one variable each.** A fix names the observation it
   addresses, the change, and the risk. It is never part of the decision line.
4. **One decision per note.** `keep`, `retune`, or `kill`. `retune` changes one
   variable. `kill` names what is cut and what stays.
5. **Evidence or it did not happen.** Every observation cites a capture path and
   the on-screen text it rests on. A claim seen once is labelled **observed
   once**.
6. **Append, do not rewrite.** A later note supersedes earlier ones by linking
   to them. The earlier decision stays as written.
7. **Write the note during the run.** A note reconstructed afterwards records
   what you already believe, not what happened.
8. **Reproducible in ten minutes.** A human can follow the note's steps,
   rebuild the same view, and see the same thing.

## Naming

`YYYY-MM-DD-<question-slug>.md`, for example
`2026-11-06-skirmish-start-button-disabled.md`.

## Scope of a note

A note proves mechanics and communication: a control reached the next screen, a
panel showed a value, a frame froze, a label was missing, a step took about
20 seconds. It does not prove fun, feel, audio quality, or overall balance.
Those go to a human with the note's evidence.

Balance observations compare three sources and report drift before opinion:

| Source | Read from |
|---|---|
| documented expectation | `docs/BALANCE.md` |
| configured value | `data/configs/*.json` |
| observed behaviour | the run's frames and timing |

A mismatch between the first two is a documentation finding. A mismatch with
the third is a behaviour finding. Neither is a verdict on fun.

## Evidence

Captures stay outside the repo, in the MCP download root
(`<download root>/captures/`, default
`C:\Users\<user>\AppData\Local\windows-agent-mcp\downloads\captures\`). A note
quotes screen text and cites the filename.

Copy a frame into `evidence/<note-slug>/` only when the finding is visual and
words would lose it (a missing label, a wrong icon, a layout collision). Two
frames per note is the budget.

## Index

| Note | Build | Question | Decision |
|---|---|---|---|
| [2026-11-05-smoke-and-first-order.md](2026-11-05-smoke-and-first-order.md) | Release `2066fcb` | Can a player reach a match and issue one move order from what the screens say, and does every screen name the next action? | retune |
| [2026-11-06-skirmish-setup-hint](2026-11-06-skirmish-setup-hint.md) | Release `33ac981` | disabled `Start match` cursor hint shows before selection, none after | keep |
| [2026-11-21-ui-widget-pause-dispatch](2026-11-21-ui-widget-pause-dispatch.md) | Release `4aa767e` (dirty) | after the pause screen moves to `UiWidget` with one document-level listener, do buttons, sliders and toggles still reach their handlers? | keep |
| [2026-11-21-ui-widget-settings-menu-dispatch](2026-11-21-ui-widget-settings-menu-dispatch.md) | Release `73f3c6a` | after the settings, main-menu and confirm screens move to `UiWidget`, does every control on them reach its handler? | keep |
| [2026-11-21-ui-widget-setup-load-dispatch](2026-11-21-ui-widget-setup-load-dispatch.md) | Release `03012ab`, `1e1312f`, `4691121` (dirty) | after the setup and load screens move to `UiWidget`, does every map row, difficulty row, start control and load slot reach its handler? | keep |
| [2026-11-22-terrain-64px-render-grid.md](2026-11-22-terrain-64px-render-grid.md) | Release `6671d0e`, Debug `dbb0a75` (reveal forced) | does the 64px terrain grid render at one texel per world unit, and does water animate from a single clock that pauses with the match? | keep |
| [2026-12-24-fixed-step-smoke.md](2026-12-24-fixed-step-smoke.md) | Release `46d8fa2` (dirty) | does the fixed-step Release build reach a Skirmish match from the title, show the 290/260 starting bank, and accept one move order and pause? | keep |

## Decision log

Append one row when a note is finished. The log is the history of what changed
because of a playtest.

| Date | Note | Decision | Change | Confirmed by |
|---|---|---|---|---|
| 2026-11-05 | [2026-11-05-smoke-and-first-order.md](2026-11-05-smoke-and-first-order.md) | retune | Skirmish setup: show a "select a map first" hint next to the disabled `Start match` ([#79](https://github.com/NTHvt981/conflict-converge/issues/79)) | [2026-11-06-skirmish-setup-hint](2026-11-06-skirmish-setup-hint.md) |
| 2026-11-06 | [2026-11-06-skirmish-setup-hint](2026-11-06-skirmish-setup-hint.md) | keep | none | the issue #79 `CONFIRM` run in that note |
| 2026-11-21 | [2026-11-21-ui-widget-pause-dispatch](2026-11-21-ui-widget-pause-dispatch.md) | keep | none | the slice 1 run that deletes the pause branches from `OnClick` |
| 2026-11-21 | [2026-11-21-ui-widget-settings-menu-dispatch](2026-11-21-ui-widget-settings-menu-dispatch.md) | keep | none | [2026-11-21-ui-widget-setup-load-dispatch](2026-11-21-ui-widget-setup-load-dispatch.md) |
| 2026-11-21 | [2026-11-21-ui-widget-setup-load-dispatch](2026-11-21-ui-widget-setup-load-dispatch.md) | keep | `UiWidget` owns its id, so computed ids survive (`1e1312f`) | run 2 in that note (10, 12, 18-20) |
| 2026-11-22 | [2026-11-22-terrain-64px-render-grid.md](2026-11-22-terrain-64px-render-grid.md) | keep | none | run 3 in that note (10-14) |
| 2026-12-24 | [2026-12-24-fixed-step-smoke.md](2026-12-24-fixed-step-smoke.md) | keep | none | this note (observations 1-10) |
