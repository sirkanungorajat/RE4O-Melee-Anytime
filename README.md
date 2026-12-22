# RE4 Melee Anytime

The game's own melee moves on a key or controller button, for **Leon, Ada, HUNK, Krauser and Wesker** in **Resident Evil 4 Ultimate HD Edition (Steam, version 1.1.0)**.
No stagger, kneel or "Kick" prompt needed, and enemies don't have to be nearby. The moves are the game's real moves:
same animation, timing, hit spheres, damage, knock-down, crowd hits, sounds and invincibility window.

This is a dedicated melee mod. It is not a trainer and it doesn't change anything else.

---

## Files

| File | Goes in | What it is |
|---|---|---|
| `RE4MeleeAnytime.dll` | `Bin32` | The mod (native 32-bit, no CRT, about 28 KB) |
| `RE4MeleeAnytime.ini` | `Bin32` | Settings |
| `winmm.dll` | `Bin32` | A tiny loader. It forwards every call to Windows' real `winmm.dll` and loads `RE4MeleeAnytime.dll` |
| `RE4MeleeAnytime.log` | `Bin32` (created at run time) | Diagnostic log. Turn it off with `EnableLog = 0` |

## Install

1. Close the game.
2. With a mod manager (Vortex etc.), install the release zip as a normal mod that deploys to `Bin32`. Or copy `RE4MeleeAnytime.dll`, `RE4MeleeAnytime.ini` and `winmm.dll` into
   `...\steamapps\common\Resident Evil 4\Bin32` (the folder that contains `bio4.exe`).
   If a `winmm.dll` is already there, it belongs to another mod. Don't overwrite it; see *Compatibility*.
3. Start the game. Open `RE4MeleeAnytime.log`; you should see `Ready. Hooked 5 character update slot(s)`, and after
   you load a save, `Player update hook is live`.

## Uninstall

Delete `winmm.dll`, `RE4MeleeAnytime.dll`, `RE4MeleeAnytime.ini` and `RE4MeleeAnytime.log` from `Bin32`.
Nothing else was changed. `bio4.exe`, `dinput8.dll` and `dinput8.ini` are never written to.
To switch the mod off without removing it, set `Enabled = 0`.

## Characters

| Character | Where | `H` / tap `X` | `G` / double-tap `X` |
|---|---|---|---|
| Leon | Main game, Mercenaries | Front kick | Roundhouse kick |
| Ada | Separate Ways, Assignment Ada, Mercenaries | Front kick | Roundhouse kick |
| Wesker | Mercenaries | Kick | His other strike |
| HUNK | Mercenaries | Kick | Kick (his neck snap needs a real enemy in his hands, so it isn't offered) |
| Krauser | Mercenaries | His melee | His melee |
| Ashley | Main game | (nothing: she has no melee in the game) | |

This is the same choice the game's own two kick prompts make for each character. The roundhouse, Wesker's other
strike and all of Krauser's melee take their animation from the Ganado data files (see *Limitations*).

## Configuration (`RE4MeleeAnytime.ini`, section `[MeleeAnytime]`)

| Key | Default | Meaning |
|---|---|---|
| `Enabled` | `1` | 0 = load but do nothing |
| `AllCharacters` | `1` | 1 = Leon, Ada, HUNK, Krauser and Wesker. 0 = Leon only |
| `RoundhouseKickKey` | `G` | Keyboard key or combo (`ALT+G`). Letters, digits, `F1`-`F24`, `NUMPAD0`-`9`, `SPACE`, `TAB`, `SHIFT`, `CTRL`, `ALT`, `MOUSE3`/`4`/`5`, arrow keys, or `0x47`-style codes. `None` = unbound |
| `FrontKickKey` | `H` | Same |
| `RequireEnemyStagger` | `0` | 1 = only kick if a nearby enemy is currently in its "taking damage" state (an approximation of staggered) |
| `RequireNearbyEnemy` | `0` | 1 = only kick if a living enemy is within `NearbyEnemyDistance` |
| `DamageMultiplier` | `1.0` | 0.0-10.0. Applies to hotkey kicks only, during the kick's own frames |
| `RangeMultiplier` | `1.0` | 0.25-3.0. Scales the two hit spheres of hotkey kicks only |
| `AnimationSpeedMultiplier` | `1.0` | **Accepted but not applied.** See *Limitations* |
| `InvincibilityDuringMelee` | `1` | 1 = the same invincibility window a normal prompted kick gives (and the same refresh for Ashley) |
| `KickButton` | `X` | Controller (XInput) button: **tap = `TapKick`, double tap = `DoubleTapKick`**. Button names: `A B X Y LB RB LT RT L3 R3 BACK START DPADUP/DOWN/LEFT/RIGHT`, combos with `+` |
| `TapKick` / `DoubleTapKick` | `Front` / `Roundhouse` | Which kick each gesture does |
| `DoubleTapWindowMs` | `250` | Max gap between the two presses of a double tap. A single tap waits this long before kicking. `0` = no double tap (instant `TapKick`) |
| `KickBufferMs` | `300` | A press that comes a moment too early (turning, reloading, finishing the last kick) is kept and retried for this long, 0-1000. `0` = thrown away |
| `IgnoreKickButtonWhileHolding` | `LT+RT` | Holding any of these (aim / knife) makes the controller kick button do nothing |
| `RoundhouseKickButton` / `FrontKickButton` | `None` | Optional extra controller buttons, one per kick |
| `AllowDuringActionPrompts` | `0` | 0 = while any action prompt (Kick, Suplex, Knee, Open ...) is on screen, the mod's keys and buttons do nothing, so the game's own contextual melee is never replaced |
| `RoundhouseFallbackToFront` | `1` | Where the roundhouse animation isn't loaded (no Ganado data), do the front kick instead |
| `NearbyEnemyDistance` | `2500` | Distance, in game units, for the two `Require...` options |
| `EnableLog` | `1` | Write `RE4MeleeAnytime.log` |
| `VerboseLog` | `0` | Ignored presses are always logged with the reason (first 200). 1 = no limit, plus extra detail |

Keys are read only while the game window is focused. Holding a key fires one kick. Pressing again during a kick never
interrupts or restarts it; a press in its last `KickBufferMs` starts the next kick once it ends.

## When a kick is refused

A move only starts when the character could start a prompted kick: standing, walking, running or turning, in normal gameplay,
and alive. If the reason passes within `KickBufferMs`, the kick still happens. It is refused while:

- aiming, reloading or knifing
- another action, contextual melee, a QTE, taking damage, or death is playing
- on ladders, swimming, in a boat or riding the gondola
- grabbed, or picking up an item
- in a cutscene, event, menu or sub-screen, at the merchant or typewriter, or during loading and door transitions
- whenever the game itself has disabled player input
- while any action prompt is on screen (Kick, Suplex, Knee, doors, items ...), so the game's own contextual melee and
  actions on the action button are never replaced (`AllowDuringActionPrompts = 0`)
- for the controller kick button only: while an aim or knife trigger is held

The log says which reason applied.

## Compatibility

- **RE4 Tweaks (`dinput8.dll`)** can chain-load exactly one extra DLL through `WrappedDLLPath` in `dinput8.ini`, and
  that slot is often already used (for example by `RE4LaserWidth.dll`). RE4 Tweaks has no plugin folder. So this mod doesn't use that slot:
  it uses its own `winmm.dll` loader, which Windows loads from the game folder because `bio4.exe` imports `winmm.dll`
  and it isn't a protected system DLL. Your `dinput8.ini` is untouched.
- **RE4LaserWidth.dll**, the **HD Project** (RE4 Tweaks `sideload` content) and the **InfiniteReserveAmmo**
  `X3DAudio1_7.dll` touch different things and load as before.
- **re4modern (`xinput1_3.dll` / `re4modern-core.dll`)** hooks `cPlayer::move` and the game's two kick-prompt
  handlers with MinHook. This mod doesn't patch those functions. It swaps one pointer in each player class table (the
  entry that leads to `cPlayer::move`) and always calls on through it, so both mods' code runs.
- **Another mod that ships a `winmm.dll`**: only one can sit in `Bin32`. Either let that other loader load
  `RE4MeleeAnytime.dll` (if it supports extra DLLs), or rebuild this loader for a different system DLL name (see
  `BUILD.md`).
- **Other game versions** (old 1.0.6, GOG, Windows Store and so on): the mod checks the exe timestamp and the code
  signatures. On a mismatch it writes the reason to the log and does nothing; the game runs normally.
- **Vortex**: installs fine as a normal mod that deploys into `Bin32`. Tested this way.

## How it works

When the game shows a **Kick** prompt and you press the action button, the enemy's prompt handler calls the game's
"start player action" function (`PlSetEvtFunc`) with Leon's kick routine. That routine turns Leon toward the enemy,
plays the kick motion, and on the hit frame calls the game's area-damage function twice (two spheres in front of Leon,
radius 1200, weapon type "kick", up to 10 enemies each). That area damage hurts and knocks back every enemy in reach.
The prompted enemy gets no special treatment there.

On a hotkey this mod makes the same calls the game's two prompt handlers make (`PlSetEvtFunc` with the same routine,
then the same invincibility timer), so the result is the game's own kick. The only thing it supplies is the "target" the
routine faces during wind-up: a private dummy placed straight ahead of Leon, so he kicks where he is facing instead of
snapping toward something. Repeated presses are ignored until the game ends the kick and returns Leon to idle or
movement by itself.

Everything is found by signature scanning and the game's own RTTI. No address is hard-coded, and none of the game's
code is patched unless `RangeMultiplier` is not 1.0. In that case, two float operands inside the kick routine are pointed
at a value this DLL owns, which equals the vanilla radius except during hotkey kicks.

## Limitations

- **Which kick is which** was confirmed in-game for the front kick (`H` / tap `X`). If your roundhouse and front kick ever come out swapped, swap `TapKick` / `DoubleTapKick` and the two keyboard keys.
- The "Ganado-file" kick (roundhouse) needs a Ganado-type enemy's data loaded in the current area, because that is
  where the game stores the animation. Where none is loaded (some boss arenas, areas without Ganados) you get the front
  kick instead (`RoundhouseFallbackToFront = 1`), and the log says so.
- A single tap of the controller kick button waits `DoubleTapWindowMs` (250 ms) before kicking, to tell it apart from a
  double tap. Set it to 0 for an instant single kick and no double tap.
- `AnimationSpeedMultiplier` isn't applied. The kick's hit frame, invincibility and recovery are timed by the game
  separately from the animation, so speeding it up would desync damage from the visual.
- `InvincibilityDuringMelee = 0` removes the kick's own 30-frame window. The game's generic short action timers
  (about 10 frames at start and 15 at the end) still apply, as they do for every scripted action.
- `RequireEnemyStagger` checks "an enemy nearby is currently in its damage reaction". That is close to, but not exactly,
  the game's own melee-prompt rule.
- `DamageMultiplier` and `RangeMultiplier` only affect the shared kick (Leon, Ada, HUNK, Wesker's kick), not Krauser's melee or Wesker's other strike.
- Ashley is never affected: she has no melee in the game.

## Credits

- **Rajat**: idea, design and real-time in-game testing.
- **Claude (Anthropic's AI assistant)**: reverse engineering, code, tools and documentation, written together with Rajat.

- Game structure names and flag definitions were learned from **RE4 Tweaks** by nipkownix and contributors
  (zlib license, (c) 2021 nipkow; <https://github.com/nipkownix/re4_tweaks>) and **re4-research** by emoose
  (<https://github.com/emoose/re4-research>). No code from either project is included. This mod's code, signatures
  and addresses were written for and checked against the Steam 1.1.0 `bio4.exe`.
- This mod's source is in `src\`; see `BUILD.md`. Released under the MIT license (see `LICENSE`).
