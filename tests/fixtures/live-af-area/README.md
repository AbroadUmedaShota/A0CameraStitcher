# live-af-area fixtures

`jpeg-pixel-from-display.json` is the shared input table for the conversion from a click on a picture to a pixel of the JPEG it shows.

- Rule: on each axis, `pixel = floor((2 * offset + 1) * jpeg / (2 * display))`, where `offset` is the click relative to the picture's top-left corner. The result is `null` for a click outside the picture or when any size is not positive.
- C++ reader: `LiveAfJpegPixelFromDisplay` in `src/phase0/include/a0/phase0/experimental/live_af_area.hpp`.
- C# reader: `WpdAfClickPixel` in `src/m3/OperatorShell/ViewModels/WpdAfClickPixel.cs`, through the OperatorShell tests.

Both sides must produce the `pixel` of every case. A row is added or changed in this file only, and both sides are read against it.
