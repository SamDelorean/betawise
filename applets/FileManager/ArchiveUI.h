#ifndef FILE_MANAGER_ARCHIVE_UI_H
#define FILE_MANAGER_ARCHIVE_UI_H
#include <stdint.h>
#include <stdbool.h>
bool ArchiveUIAppletMode(const bool* active);
void ArchiveUIReset(void);
uint32_t ArchiveUIEpoch(void);
void ArchiveUIBackup(uint16_t applet, uint16_t id, bool move, const bool* active);
void ArchiveUICompact(const bool* active);
void ArchiveUIResume(const bool* active);
void ArchiveUIBrowse(const bool* active);
/* Read-only information. UINT32_MAX leaves ordinary applet accounting intact. */
void ArchiveUIInfo(char* text, uint32_t* freeBytes, uint32_t* totalBytes);
#endif
