// Entry point for the Android build (libmain.so).
//
// SDLActivity loads libSDL2.so, libpit.so and libmain.so, then calls
// SDL_main on its own thread. PumpkinActivity passes the directory it
// copied the PumpkinOS files into as the only argument.

#include <unistd.h>

#include "main.h"

__attribute__((visibility("default")))
int SDL_main(int argc, char *argv[]) {
  char *args[] = {
    "pumpkin",
    "-d", "1",
    "-s", "libscriptlua",
    "./script/pumpkin_android.lua",
    NULL
  };
  int n;

  if (argc < 2 || chdir(argv[1]) != 0) {
    return 1;
  }

  for (n = 0; args[n]; n++);
  return pit_main(n, args, NULL, NULL);
}
