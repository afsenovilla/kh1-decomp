/* force-included in every file of the Windows build (tools/pc/wincc.py): what mingw's headers lack or spell otherwise */
#ifndef KH1_WIN_COMPAT_H
#define KH1_WIN_COMPAT_H
#ifndef __ASSEMBLER__
#define __USE_MINGW_ANSI_STDIO 1
int kh1_win_mkdir(const char *path);
int kh1_win_rename(const char *from, const char *to); /* POSIX's: an existing file is replaced */
#endif
#endif
