// Forced into Lua's compiles for iOS (ios/build_mac.sh's shims step): iOS declares no system(), and runs no other
// program, so os.execute is refused (-1), as the Mac's network guard refuses system() to the game.
#include <stdlib.h>
#define system(cmd) (-1)
