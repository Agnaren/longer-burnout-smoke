# Changelog

## 1.2 (2026-12-31)

- **Works with more loaders:** on some of them the mod found no effects ("Looked at 0 effects"), or said it isn't game
  version 1.0.2.1 although it is. It now also looks in shared memory and in bigger blocks, and knows the game's program
  when a loader has added parts to it.
- On those loaders the smoke and dust can take about a minute to change after the game starts.
- If nothing is found, the log says how much memory it looked through.

## 1.1 (2026-12-28)

- **Dust on sand and dirt:** the dust behind your wheels stays 2.5 times longer and is 1.25 times thicker, when you
  drive, slide or spin the wheels. Gravel and dry grass get it too.
- `DustOn`, `DustLonger` and `DustThicker` in `LongerBurnoutSmoke.ini`, separate from the burnout smoke.
- A settings file from 1.0 keeps its numbers and gets the new lines by itself.

## 1.0 (2026-12-28)

First version.

- Burnout smoke stays 3 times longer and is 1.5 times thicker, on cars and bikes.
- `On`, `Longer` and `Thicker` in `LongerBurnoutSmoke.ini`, which you can change while you play.
