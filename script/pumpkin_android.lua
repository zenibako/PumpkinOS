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

-- Phone mode: one Palm app at a time on a 320x320 high density screen,
-- with the dynamic input area (Graffiti and buttons) below it, like a
-- Palm T|X. The 320x544 screen is scaled to fill the phone's display.
pumpkin.start {
  density  = 144,
  mode     = 1,
  dia      = true,
  fullscreen = true,
  fullrefresh = fullrefresh,
  depth    = 16,
  hdepth   = lib.hdepth
}
