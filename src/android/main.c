// Entry point for the Android build (libmain.so).
//
// SDLActivity loads libSDL2.so, libpit.so and libmain.so, then calls
// SDL_main on its own thread. PumpkinActivity passes the directory it
// copied the PumpkinOS files into as the only argument.

#include <stdlib.h>
#include <unistd.h>
#include <jni.h>

#include "main.h"
#include "sys.h"

// PumpkinActivity forwards the phone's battery level (ACTION_BATTERY_CHANGED)
__attribute__((visibility("default")))
void Java_org_pumpkinos_android_PumpkinActivity_nativeSetBattery(JNIEnv *env, jclass cls, jint level, jboolean plugged) {
  sys_set_battery(level, plugged ? 1 : 0);
}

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

  if (argc > 2 && argv[2][0]) {
    setenv("LANG", argv[2], 1);
  }

  for (n = 0; args[n]; n++);
  return pit_main(n, args, NULL, NULL);
}
