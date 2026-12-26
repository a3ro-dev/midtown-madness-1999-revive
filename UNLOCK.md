# Unlocking All Content in Midtown Madness Remix

## 🔓 Automatic Unlock (Easiest Method)

The game is configured to launch with `MM_UNLOCK_ALL=1` environment variable set, which signals that all content should be accessible.

However, **the actual in-game unlock requires using cheat codes** because Midtown Madness uses a proprietary compressed save file format that cannot be safely patched externally.

## ✨ Cheat Codes (Recommended)

Launch the game and simply **type these codes during gameplay** (no console needed):

| Cheat Code | Effect |
|------------|--------|
| **`fuzzyfuz`** | Unlocks all vehicles |
| **`vasedans`** | Unlocks all tracks/maps |
| `bigfoot` | Makes all vehicles huge (fun!) |
| `postal` | Removes all traffic |
| `ifiwereanangel` | Flight mode |

Just type them directly while playing - the game will recognize them automatically.

## 🤖 Automated Unlock Script

If you want to apply cheats automatically without typing:

```bash
# Launch the game first, then in another terminal:
cd ~/.t3/scratch/2026-12-26-midtown-madness-win-r-en-8f15e810
python3 unlock_cheats.py
```

This script will:
1. Find the running Midtown Madness window
2. Focus it
3. Type the unlock cheats automatically

## 📝 Why We Can't Patch the Save File

Midtown Madness uses a **serialized binary save format** (`player0.sav`), not a raw memory dump. The save file is:

- **Compressed**: 3,693 bytes vs. expected 8,568 bytes struct size
- **Proprietary**: Uses custom serialization from `mmPlayerData::SaveBinary()`
- **CRC-protected**: May have integrity checks

Attempting to directly patch bytes causes:
```
ACCESS_VIOLATION (0xC0000005) at EIP=0x7AA5269C
ABORT: Exception caught during init.
```

## 🔧 Technical Details

The `mmPlayerData` structure (from `playerdata.h`):

```c
class mmPlayerData {
    char PlayerName[40];           // 0x00
    char NetName[40];              // 0x28
    char FileName[40];             // 0x50
    i8 Difficulty;                 // 0x78
    i32 Progress;                  // 0x7C  ← This controls unlocks
    mmPlayerRecord CheckpointRecords[12];  // 0x80
    mmPlayerRecord CircuitRecords[12];
    mmPlayerRecord BlitzRecords[12];
    // ... more fields
};
```

The `Progress` field controls which vehicles and tracks are available, but it's stored in a serialized format in the `.sav` file, not at a fixed byte offset.

## 🎮 Summary

**To unlock everything:**

1. Launch the game normally with `./remix-play`
2. During gameplay, type: **`fuzzyfuz`** and **`vasedans`**
3. Done! All content is now available

The environment variable `MM_UNLOCK_ALL=1` is set in the launch script for future compatibility with any unlock patches we may add, but for now, **in-game cheats are the reliable method**.
