# The wide picture

16:9 and 16:10, on a port whose `Platform::shape()` says so and that draws through a `gs::Painter`. At 4:3 (`narrow` = `wide_x` = 1) nothing differs from the console.

- `wide_x` (`core/fight/camera_view.h`) = (4/3) / shape: the width of a thing on the screen over what the console gives it. It goes in three places of the 3D, all 1 in the tests:
  the projection's horizontal factor (`0x216BB8`), the half width 320 of the effects' projection (`0x18D3A0`, divided by it) and the sides of the view's planes (`0x200D58`, divided by it), so
  that what is newly in sight is not left out. PCSX2's patch by nemesis2000 names the same three places (facts only); the planes' factor here is from the geometry.
- The 3D is drawn in the game's own 640 columns, which the painter makes as wide as the screen.
- The 2D (`Canvas`) keeps its shape around the middle: x times `narrow`. What goes from side to side on the console still does (backgrounds, fades), also when it is sent as strips
  (`LayoutRaster`). The title's and notices' logos (`middle`) stay 4:3; the story's paintings
  (`Canvas::scene(false)`) do too, unless STORY PICTURES (DISPLAY, `Platform::wide_stories()`) draws them out: the captions keep their shape, the START button goes along with the bar it is in.
- What the console had beyond its screen's edges is left out (`LayoutRaster`): the menus keep spare digits and pictures parked right of column 640. The beam of light behind the pages'
  titles begins at column 0, where the console's screen cut it: it goes on to the wide screen's side and fades.
- The select's video of smoke, which begins one column in, is drawn from side to side.
- **The fighters' cards** (`card_place`, `core/scene/hud_lists.cpp`): the VS screen's wait 457 columns from the middle for their turn and the select's leave to 487, just beside the console's picture and still in a wide one. They are
  drawn as much further out as the wide picture has more at a side, and less the further in they are: nothing within 200 columns, where their places are (185 and 197). The VS screen's two bars are as wide as the picture all the way in, and
  their words go along. The teams of a Team Battle and Tekken Force's picture wait far enough out already (by their numbers; not looked at).
- **Life bars** (DISPLAY, `Platform::wide_bars()`): at 16:9 the bars are drawn longer, from the timer to the screen's sides (`Canvas::way_at`: columns 0 to 283 and 354 to 640; the timer
  between them keeps its shape). Names, marks of the rounds won and the texts above row 80 keep their shape and move with the bar (`Canvas::moved`). In Tekken Force the panel at the bottom does
  the same.
- **Movies** (DISPLAY): 4:3, drawn out to 16:9, or 16:9 without their top and bottom. It doesn't depend on the aspect ratio.

## Lines in the timer

The frame of the life bars is a half picture and its mirror (hud.md, picture 1). The last five columns of the half are empty and the two meet at column 319: right on the console's pixels, a gap
when drawn finer. A painter ends each half at the seam and fills the last column from the frame's own. The sign for no time limit is two cells 28 columns apart, the first of them empty from its
27th column on: a gap,
on the console too, and the two loops end at different heights there. A painter draws the first as the mirror image of the second. `--software` keeps both as the console has them.
- Places projected for the 2D (Tekken Force's labels and notes) are spread by `over_wide`, since the 2D is then drawn narrower.
- **The computer's player reads the screen**: each head's place (fighter +0xDA8, `0x182A80`) and a projected point (`0x2215C0`). Those use `console_screen`, the console's own matrix, kept while
  the picture is wide. Verified: a Survival fight with the same buttons at 4:3 and 16:9, RAM compared after 1,700 frames: in the program's data only the camera's matrices and the planes differ.
