# Testing

## Offline (automated, run on every build)

- Both DLLs compile as native 32-bit with no warnings. The mod imports only kernel32 and user32.
- **Signature check** (`build\test_resolve.exe <path to bio4.exe>`): the mod's real scanning code finds all 19 items in
  the Steam 1.1.0 `bio4.exe` and each matches the address found by hand. The items are `PlSetEvtFunc`, Leon's kick
  routine, the player and global pointers, kick motion offsets, the invincibility function, the 1200 hit radius, the 12
  damage tables (default kick damage 200), the enemy manager, the Ganado and cPlLeon class tables, and the cPlLeon move
  slot. It also runs 13 simulated controller tap / double-tap sequences.
- **Loader check** (`build\test_proxy.exe <path to built winmm.dll>`): `winmm.dll` exports the same 193 names and
  ordinals as Windows' own, forwards calls correctly (including stdcall with arguments), and loads the mod, which stays
  inactive outside `bio4.exe`.

- **Input check** (`build\test_input.exe`): runs the mod's real per-frame code against a simulated player and clock
  (early presses, turning, multi-part cutscene flags, prompts, pauses, quick taps).

## In-game (v1.2.1, Steam 1.1.0, tested by Rajat, December 2026)

- The mod works in normal play.
- The new 1.2.1 cases (the kept press, kicking while turning on the spot, kicks right after cutscenes) were each checked
  offline; separate in-game results for them were not recorded.

## In-game (v1.1.1 for Leon, Steam 1.1.0, tested by Rajat)

Setup: RE4 Tweaks, HD Project, RE4LaserWidth, InfiniteReserveAmmo and re4modern installed, mod installed with Vortex,
Xbox controller (controller Type I: A = run, X = fire/action, RT = aim).

Confirmed:

- The mod loads and hooks Leon's update, and finds the controller.
- `H` and a tap of `X` (when not aiming) do Leon's front kick on demand, with normal damage.
- A double tap of `X` (and `G`) is recognised as a roundhouse request. In an area with no Ganados (a safe room) it
  falls back to the front kick, as designed.
- Pressing keys during a kick is ignored, so kicks can't be cut off or restarted.
- With a Kick / Suplex or other action prompt on screen, the mod does nothing and the game's own move happens.

Not yet confirmed in-game:

- **Everything for Ada, HUNK, Krauser and Wesker (new in 1.2.0).** Offline, the mod finds Krauser's and Wesker's melee
  routines, their animation offsets and all five character classes, and every check matches the game code.
- The roundhouse itself in an area with live Ganados.
- Bosses, 30 vs 60 FPS, `RangeMultiplier` / `DamageMultiplier` other than 1, and `InvincibilityDuringMelee = 0`.

If something goes wrong, send `RE4MeleeAnytime.log` after it happened, before restarting the game. It records why each press was refused, including
the game's status flags at that moment.
