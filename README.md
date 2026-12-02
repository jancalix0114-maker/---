# Auto Deco

A Geometry Dash Geode mod that automatically decorates selected block structures.

## Features

- **Limbo** style — cleaner, more atmospheric decorations
- **Exasperation** style — sharper, more industrial look
- Density control
- Custom color channels
- Custom object ID palettes (or auto-detect from selection)
- Regen + Undo

## How to build

1. Install [Geode CLI + SDK](https://docs.geode-sdk.org/getting-started/)
2. Clone this repo
3. Run:

```bash
geode build
```

Or for Android:

```bash
geode build -p android64
```

The `.geode` file will appear in the build folder.

## Usage

1. Select solid blocks / slopes in the editor
2. Click **Limbo** or **Exasp.** on the left side
3. Use **Regen** to get a new variation
4. Use **Undo** to remove the generated decorations

## Settings

Open the mod settings to change:

- Density (0–100)
- Main & Accent color channels
- Custom object ID lists for each style
