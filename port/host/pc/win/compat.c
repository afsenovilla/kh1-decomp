/* compat.h's functions.  Not part of the PS2 build. */
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
int kh1_win_mkdir(const char *path) { return _mkdir(path); }
int kh1_win_rename(const char *from, const char *to) {
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
}
#endif
