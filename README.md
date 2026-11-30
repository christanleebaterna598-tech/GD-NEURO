# GD-NEURO

An experimental Geometry Dash learning-AI mod for Geode.

## Current milestone: v0.3.0

- Geode 5.11.2 / Geometry Dash Android 2.2081 / Android64
- Cube-only, no-input trajectory prediction (~0.4 s / 96 physics ticks)
- Lightweight visual polyline overlay with session ON/OFF toggle
- Cached prediction invalidated on relevant physics state changes
- Live player telemetry (position, velocity, deaths, PlayLayer entries)
- Level-object scanner removed
- Brain (tabular Q-learning core) present but completely dormant
- No automatic jumping or input injection

**Important:** The trajectory is a free-fall approximation using live gravity fields. It does not simulate collisions, slopes, pads, orbs, portals or moving objects. It is a practice visual aid only.

## Build

Android64 package is built via the existing GitHub Actions workflow.
