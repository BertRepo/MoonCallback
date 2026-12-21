#ifdef _WIN32
#include <windows.h>
int async_resources(void) {
  DWORD count;
  return GetProcessHandleCount(GetCurrentProcess(), &count) ? (int)count : -1;
}
#else
#include <dirent.h>
int async_resources(void) {
  DIR *dir = opendir("/proc/self/fd");
  if (!dir) return -1;
  int count = -1; /* Exclude the directory itself. */
  struct dirent *entry;
  while ((entry = readdir(dir)))
    if (entry->d_name[0] != '.') count++;
  closedir(dir);
  return count;
}
#endif
