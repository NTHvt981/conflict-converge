# Conflict Converge — Balance Sheet (M13)

Mirror factions (Q82): both sides share one stat table, so balance is about
unit roles and pacing, not faction asymmetry. Stats load from
`data/configs/*.json` through `ActiveUnitConfig`, with `UnitStats.cpp`
(`BaseStats`) as the compiled fallback; costs from `UnitFactory.cpp` (`CostOf`),
`Production.cpp` (`BuildTime = max(2s, 2 + iron/50)`), `Combat.cpp`
(reading `data/configs/combat_rules.json` for the damage matrix),
`Building.cpp` (structure HP).

## Units

| Unit | Cost I/O | Build | HP | Armor | Dmg | Pow | Rng | CD | Spd | Sight | Role |
|------|----------|-------|----|-------|-----|-----|-----|----|-----|-------|------|
| Infantry | 25/0 | 2.5s | 100 | RUBBER | KINETIC | 10 | 128 | 1.0s | 64 | 320 | cheap line holder, scout (1.5x fog sight) |
| AntiArmor | 30/5 | 2.6s | 90 | RUBBER | EXPLOSIVE | 25 | 128 | 1.5s | 64 | 320 | tank hunter (1.25x vs STEEL) |
| Engineer | 40/0 | 2.8s | 60 | RUBBER | KINETIC | 2 | 64 | 1.0s | 64 | 256 | harvest + repair (15 HP/s, time only) |
| IFV | 80/20 | 3.6s | 200 | STEEL | KINETIC | 15 | 192 | 0.8s | 128 | 384 | fast scout/skirmisher (1.5x fog sight) |
| Artillery | 120/40 | 4.4s | 150 | STEEL | EXPLOSIVE | 40 | 384 | 3.0s | 48 | 320 | siege; blind-fires into shroud, no penalty |
| LightTank | 150/50 | 5.0s | 300 | STEEL | KINETIC | 20 | 192 | 1.2s | 96 | 320 | main battle tank |
| HeavyTank | 250/100 | 7.0s | 500 | COMPOSITE | EXPLOSIVE | 35 | 224 | 1.8s | 64 | 320 | breakthrough (resists EXPLOSIVE 0.75x) |
| Laser Infantry | 35/10 | 2.7s | 80 | RUBBER | ENERGY | 18 | 160 | 1.4s | 64 | 320 | anti-infantry beam |

## Damage matrix (attacker row x defender column)

| | STEEL | RUBBER | COMPOSITE |
|---|---|---|---|
| KINETIC | 1.00 | 0.75 | 0.50 |
| EXPLOSIVE | 1.25 | 1.00 | 0.75 |
| ENERGY | 0.50 | 1.25 | 1.00 |

## Key TTKs (seconds, duel, no maneuver)

- Infantry vs Infantry: ~14s. LightTank vs Infantry: ~8s.
- AntiArmor vs LightTank: ~15s. AntiArmor vs HeavyTank: ~40s (needs focus fire).
- LightTank vs LightTank: ~18s. HeavyTank vs HeavyTank: ~36s.
- Artillery vs LightTank: ~18s (outranges 384 vs 192 — fires unanswered).
- Laser vs Infantry: ~7s (22.5/shot vs RUBBER). Infantry vs Laser: ~11s.
- Laser vs LightTank: ~48s (9/shot vs STEEL — anti-infantry weapon, poor tank hunter).

## Structures & economy

| Building | Footprint | HP |
|----------|-----------|----|
| Base | 3x3 | 400 (base income: 2 iron/s + 1 oil/s) |
| Depot | 1x1 | 200 |
| Bootcamp | 2x2 | 350 (trains infantry) |
| Workshop | 3x3 | 500 (trains vehicles) |

Harvest: 10 iron/s or 8 oil/s per Engineer on a live node, one Engineer per
node; a fifth Engineer on a 1v1 map earns no income. Player starting credit:
800 iron / 400 oil. Setup spend: 510 iron / 140 oil on four demo units and two
queued units, leaving 290 iron / 260 oil liquid at frame 1. Node amounts:
200 iron / 150 oil each. 1v1 maps seed 2 iron + 2 oil nodes (400 iron / 300 oil
total, 4 nodes); `twin_falls_2v2` seeds 6 iron + 8 oil nodes (1,200 iron /
1,200 oil total, 14 nodes). Each AI commander draws from a separate 2,000 iron
/ 600 oil setup credit.

Replacement rule: a team replaces lost Engineers only while it holds an
Operational Depot; without one, unloading (income) and replacement both stop.

## AI waves (M8)

| Difficulty | Harvesters | Threshold | Scout | Cooldown | Comp |
|------------|-----------|-----------|-------|----------|------|
| Easy | 1 | 3 | 60s | 30s | Infantry |
| Medium | 2 | 5 | 30s | 20s | Infantry x2 + LightTank |
| Hard | 3 | 4 | 15s | 15s | Infantry + LightTank + Artillery + IFV + retreats |

## Pass 2 (balance milestone): full ladder proof on a representative arena

- Easy-vs-Medium (24x18 corner-homes arena, fair funds): Medium wins in
  6704 frames (~112 sim-seconds); no stalemate. The bigger arena decides
  faster than the old 16x12 phone booth (8332f there): open ground lets
  Medium's LightTanks kite and accumulate instead of trading at contact.
- Medium-vs-Hard, same arena: Hard wins in 15912 frames (~265 sim-seconds);
  no stalemate. Even attrition to ~t=180, then Hard's production compounds
   (10-12 fielded vs 2-3) once Medium's Bootcamp falls. Kill telemetry is
  tracked per rung in the soak (`RunAISoak` helper).
- Tune deltas that earned the second rung (each measured against the soak,
  one variable at a time):
  1. Fighting withdrawal: `RetreatTick` issued plain move orders, so damaged
     units (full DPS — damage never scales with health) disengaged and died
     marching home. Retreats are attack-move now: Hard withdraws fighting.
  2. Hard masses up: new `reserveUnits` param (Hard +2 → pipeline 8 vs
     Medium's 7). Threshold stays 4 per spec — sooner waves AND heavier ones.
     Pipeline is still `threshold + 2 + reserve`, so Easy/Medium are untouched.
  3. Representative arena: the 16x12 booth decided by cost-efficiency at
     contact range, structurally negating Hard's kit (384-range artillery,
     15s scouts, retreat micro). Soaks run on a 24x18 180-degree-symmetric
     arena with corner homes; cap scaled 3 → 4.5 sim-minutes for the march.
- Deliberately NOT changed: unit stats/costs/matrix (duel TTKs and
  cost-efficiency roles verified against the table above — e.g. 8x AntiArmor
  ≈ 1x HeavyTank on cost, decided by focus fire, as intended), node/income
  rates, building HP.
- Retune if playtesting disagrees; the soaks assert termination + the
  favored-side win per rung.

## Pass 1 (M13): soak results (historical — 16x12 arena, superseded by Pass 2)

- Easy-vs-Medium AI skirmish (16x12 mirror arena, fair funds): Medium wins
  decisively in 4916 frames (~82 sim-seconds); no stalemate. Kill telemetry
  showed the pre-tune equilibrium (44-17 kills over 3 min, counts flat:
  serial production out-replaced attrition), so the tune targeted the real
   terminator — demolition: Base 600→400, Bootcamp 500→350, Depot 250→200
  (a LightTank levels a Base in ~20s now). Unit stats untouched.
- Drivers of decisiveness, in order: attack-move waves (plain move orders
  walked past defenders — measured walk-through stalemate), destructible
   production (razed AI stays down via production-gated queues), fair-rules
  harvest routing (AI crews used to feed the player pool).
- Retune if playtesting disagrees; the soak asserts termination + Medium win.
