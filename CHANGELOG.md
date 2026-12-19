# Changelog

## 1.2.0
- All playable fighters: Ada (Separate Ways, Assignment Ada, Mercenaries), HUNK, Krauser and Wesker, using the same
  move each character's own kick prompts start. Ashley has no melee in the game and is left alone.
- New INI option `AllCharacters` (1 = all, 0 = Leon only).
- Not yet tested in-game for the new characters.

## 1.1.1
- Fixed: hotkey kicks were refused during normal gameplay. The "safe to kick" check looked at game status flags the
  game itself doesn't check before a melee prompt; it now matches the game's own rule (plus movie / death checks).
- When a kick is refused and `VerboseLog = 1`, the log records the game's status flags.
- Tested in-game.

## 1.1.0
- Controller support: tap `X` = front kick, double tap `X` = roundhouse (only when not aiming).
- The mod stays out of the way while any action prompt (Kick, Suplex, doors, items ...) is on screen.
- Roundhouse falls back to the front kick where its animation isn't loaded.

## 1.0.1
- Fixed: kicks were blocked whenever Ashley was with Leon.

## 1.0.0
- First version: front kick and roundhouse on keyboard keys.