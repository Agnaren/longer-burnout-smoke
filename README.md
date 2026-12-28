# Longer burnout smoke for GTA VI

![Longer burnout smoke](images/longer-burnout-smoke.webp)

**Burnout smoke that stays longer and is thicker.** Made by **Agnaren**.

In the game most puffs of burnout smoke are gone after half a second to two seconds. With this mod they
stay 3 times longer, and there are more and bigger ones. It's still the game's own smoke, so it looks and
moves the way it always did.

**[Download the newest version](https://github.com/Agnaren/longer-burnout-smoke/releases/latest)**

## What it does

- **Longer:** the smoke stays 3 times longer. You can go up to 10 times.
- **Thicker:** 1.5 times as many puffs, and each one is a quarter bigger. You can go up to 4 times as many.
- **Cars and bikes:** both get it, also cars with open wheels.
- **Change it while you play:** save the settings file, and the smoke follows in a few seconds.
- **No menu, no keys, no script hook.** It works by itself once the game has loaded.

## What you need

- Grand Theft Auto VI on PC, version 1.0.2.1, single-player
- A mod loader that loads `.dll` files from a `mods` folder

## Install

1. Close the game.
2. Copy the `mods` folder from the zip into your game folder.
3. Start the game and do a burnout.

To remove it, close the game and delete `LongerBurnoutSmoke.dll`, `LongerBurnoutSmoke.ini` and
`LongerBurnoutSmoke.log` from the `mods` folder.

## Settings

Open `mods\LongerBurnoutSmoke.ini` in Notepad.

| Setting | Standard | What it does |
|---|---|---|
| `On` | 1 | 1 is on, 0 is the game's own smoke |
| `Longer` | 3 | How many times longer the smoke stays, from 1 to 10 |
| `Thicker` | 1.5 | How many times thicker it is, from 1 to 4 |

More smoke is more work for your graphics card. If the game gets slow in the smoke, lower `Thicker` first,
then `Longer`.

## Good to know

- Only burnouts change. Drift and skid smoke stays the way it is.
- The game's files aren't touched. The mod changes a few numbers while the game runs, and they are gone when
  you close it.
- With another version of the game it does nothing.
- It can't make a single puff less see-through. The smoke gets thicker because more and bigger puffs overlap.

**No difference?** [Open an issue](https://github.com/Agnaren/longer-burnout-smoke/issues) and add the file
`mods\LongerBurnoutSmoke.log`. It says what the mod found.

## Build it yourself

You need Visual Studio 2026 with "Desktop development with C++". Run `build.cmd`: it builds the `.dll` and
runs the tests on your PC, without the game. With another Visual Studio, use CMake:

```
cmake -S . -B build -A x64
cmake --build build --config Release
```

## License

All rights reserved, see [LICENSE.txt](LICENSE.txt). You may use the mod and read its source. Please share a
link to this page instead of uploading the files somewhere else.

## Thanks

[Rushzel](https://github.com/Rushzel/gta6-effects-mods), whose open effects mods showed where the game keeps
its effects.

This is a fan-made mod. It has nothing to do with Rockstar Games or Take-Two.
