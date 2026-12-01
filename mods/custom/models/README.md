# Custom model overrides

Place replacement OBJ files here using these exact names:

- `sphere.obj` — shared Sun/planet/moon sphere mesh; radius 1, centered at origin.
- `ship.obj` — player spaceship; nose points along local -Z.
- `enemy.obj` — enemy spaceship; nose points along local -Z.

Use standard OBJ `v`, `vt`, `vn` and `f` records. Polygon faces are triangulated by the
loader. Use outward-facing counter-clockwise faces. A broken custom model is skipped and
the matching default model is tried next. Model files are loaded at game startup.
