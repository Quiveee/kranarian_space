# Custom asset overrides

Drop replacement files into the matching subfolder. Use the same basename as the
asset in `../default/`; no rebuild is required. The game checks this folder before
`mods/default/` on startup.

- `models/*.obj`: custom `sphere.obj`, `ship.obj`, or `enemy.obj`
- `textures/*.(png|jpg|jpeg)`: custom planet, moon, Sun, ship, or enemy maps

See the project README for OBJ conventions and the full list of supported asset names.
