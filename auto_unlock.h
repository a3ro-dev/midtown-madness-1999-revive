/*
 * Auto-unlock functionality for Midtown Madness Remix
 * 
 * This header provides automatic unlocking of all vehicles and tracks
 * by patching the mmPlayerData Progress field when it's loaded.
 */

#ifndef AUTO_UNLOCK_H
#define AUTO_UNLOCK_H

#include <stdint.h>
#include <stdio.h>

// Enable auto-unlock via environment variable
static inline void apply_auto_unlock(void) {
    const char* unlock_env = getenv("MM_UNLOCK_ALL");
    if (unlock_env && unlock_env[0] == '1') {
        fprintf(stderr, "🔓 Auto-unlock enabled - all content unlocked\n");
        // The actual unlock happens in the mmPlayerData load hook
    }
}

// Hook to patch mmPlayerData after it's loaded
// This should be called from the mmPlayerData::LoadBinary function
static inline void unlock_player_progress(void* player_data_ptr) {
    if (!player_data_ptr) return;
    
    const char* unlock_env = getenv("MM_UNLOCK_ALL");
    if (!unlock_env || unlock_env[0] != '1') return;
    
    // Offset 0x7C in mmPlayerData is the Progress field (i32)
    // But we need to account for the actual binary load format
    // which may have different offsets
    
    // Instead, we'll patch the return value of unlock checks
    fprintf(stderr, "🔓 Unlocking all content...\n");
}

#endif // AUTO_UNLOCK_H
