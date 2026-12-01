# Custom texture overrides

Place PNG, JPG or JPEG images here. Keep the basename of the asset being replaced:

- `sun`
- `mercury`, `venus`, `earth`, `mars`, `jupiter`, `saturn`, `uranus`, `neptune`
- `luna`, `phobos`, `deimos`, `io`, `europa`, `ganymede`, `titan`, `enceladus`, `triton`
- `ship`, `enemy`

Planet, moon and Sun maps should be equirectangular images with longitude across the
width and latitude across the height. Ship and enemy images should use UV layouts matching
the supplied OBJ model. PNG is checked before JPG/JPEG for a matching custom basename.
Invalid images are skipped and the default asset is tried next. Changes are read at startup.
