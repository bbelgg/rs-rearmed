// A name in a folder whatever its letter case, for the games' file layers on Linux (rc_folder.c).
#ifndef RC_FOLDER_H
#define RC_FOLDER_H

// 1 when dir has a name that is `name` but for its letter case (ASCII's), and name is then that one; of several, the
// first in byte order. 0: name stays as it is. The folder's names are kept from one question to the next.
int rc_folder_find(const char *dir, char *name);

// No names kept before this count any more. A layer says so when the game itself has made, renamed or deleted a name, and
// when it lists a folder: what it asks for next is as new as what it saw.
void rc_folder_forget(void);

#endif
