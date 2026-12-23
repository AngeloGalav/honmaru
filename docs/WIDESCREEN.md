# The wide picture

16:9 and 16:10, on a port whose `Platform::shape()` says so and that draws through a `gs::Painter`. At 4:3 (`narrow` = `wide_x` = 1) nothing differs from the console.

- `wide_x` (`core/fight/camera_view.h`) = (4/3) / shape: the width of a thing on the screen over what the console gives it. It goes in three places of the 3D, all 1 in the tests:
  the projection's horizontal factor (`0x216BB8`), the half width 320 of the effects' projection (`0x18D3A0`, divided by it) and the sides of the view's planes (`0x200D58`, divided by it), so
  that what is newly in sight is not left out. PCSX2's patch by nemesis2000 names the same three places (facts only); the planes' factor here is from the geometry.
- The 3D is drawn in the game's own 640 columns, which the painter makes as wide as the screen.
- The 2D (`Canvas`) keeps its shape around the middle: x times `narrow`. What goes from side to side on the console still does (backgrounds, fades), also when it is sent as strips
  (`LayoutRaster`). The title's and notices' logos (`middle`) and the story's paintings (`Canvas::scene(false)`) stay 4:3, as do the films.
- Places projected for the 2D (Tekken Force's labels and notes) are spread by `over_wide`, since the 2D is then drawn narrower.
- **The computer's player reads the screen**: each head's place (fighter +0xDA8, `0x182A80`) and a projected point (`0x2215C0`). Those use `console_screen`, the console's own matrix, kept while
  the picture is wide. Verified: a Survival fight with the same buttons at 4:3 and 16:9, RAM compared after 1,700 frames: in the program's data only the camera's matrices and the planes differ.
