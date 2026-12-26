/*
 * Midtown Madness Auto-Unlock Patch
 * 
 * This patch hooks into the game initialization and automatically
 * sets Progress to maximum to unlock all vehicles and tracks.
 */

#include <stdint.h>
#include <string.h>

// mmPlayerData structure offsets (from playerdata.h)
#define PLAYERDATA_PROGRESS_OFFSET 0x7C

// Hook function that runs after player data is loaded
// We'll patch this into the DLL initialization
__attribute__((constructor))
void auto_unlock_all(void) {
    // This will be called when our patched DLL loads
    // We need to find the mmPlayerData instance and modify Progress
    
    // For now, we'll use an environment variable approach
    // The game can check MM_UNLOCK_ALL at runtime
}

// Export a function that the game can call to unlock everything
__declspec(dllexport) void MM_UnlockAll(void* playerData) {
    if (!playerData) return;
    
    // Set Progress to maximum (all content unlocked)
    // Progress is an i32 at offset 0x7C
    int32_t* progress = (int32_t*)((uint8_t*)playerData + PLAYERDATA_PROGRESS_OFFSET);
    *progress = 0x7FFFFFFF;  // Max positive value
}
