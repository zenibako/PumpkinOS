function cleanup_callback()
  if pumpkin then
    pumpkin.finish()
  end
end

pit.cleanup(cleanup_callback)

-- Android: SDL2 is the only display backend (libSDL2.so ships in the APK)
lib = pit.loadlib("liblsdl2")

if not lib then
  print("could not load liblsdl2")
  pit.finish(0)
  return
end

-- the GLES back buffer is not preserved between presents, so partial
-- redraws would flicker. Always redraw everything.
fullrefresh = true

pit.mount("./vfs/", "/")

pumpkin = pit.loadlib("libos")
pumpkin.init()

-- E Ink: render in 16 levels of grey (4 bits), the levels the Kompakt's
-- panel shows. Use 1 for pure black and white, or 16 for full colour.
greydepth = 4

-- Phone mode: one Palm app at a time on a 320x320 high density screen,
-- with the dynamic input area (Graffiti and buttons) below it, like a
-- Palm T|X. The 320x544 screen is scaled to fill the phone's display.
pumpkin.start {
  density  = 144,
  mode     = 1,
  dia      = true,
  -- start with the Graffiti area folded for a taller screen; the up/down
  -- arrow opens it, and the last choice is remembered across restarts
  dia_folded = true,
  -- take 12 blank rows out of the dock row: the 320x532 screen then scales
  -- exactly 1.5x to the phone's 480x800 (798 rows), every pixel 1 or 2 wide
  -- in a regular pattern
  dia_trim = 12,
  -- apps the four dock buttons launch, by creator code (Date Book, Address
  -- Book, To Do List, Memo Pad); e.g. "date Rall CHSS memo" puts Rally 1000
  -- and PalmFish on buttons 2 and 3, "-" keeps a button as it is
  buttons = "date addr todo memo",
  -- the K button in the input area opens the phone's own keyboard instead
  -- of the Palm one; typing then goes into the active Palm text field
  android_keyboard = true,
  fullscreen = true,
  fullrefresh = fullrefresh,
  depth    = 16,
  -- a host depth below 16 turns on PumpkinOS's mono mode with that many
  -- bits of grey per pixel
  hdepth   = (greydepth < 16) and greydepth or lib.hdepth
}
