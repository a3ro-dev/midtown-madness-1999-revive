# 🎮 Gamepad Controls - Stalling and Recovery

## 🔴 "Engine stalled - Put in neutral and restart"

**On keyboard:** Press `N` (neutral), then `I` (ignition)

**On gamepad:** Currently, **ignition controls are keyboard-only** in the game

---

## ⚡ Quick Solutions for Gamepad Players:

### Option 1: Keep a keyboard nearby (Recommended)
When you stall:
1. Press **N** key (neutral)
2. Press **I** key (ignition/restart)
3. Put back in Drive and continue with gamepad

### Option 2: Avoid stalling in the first place! 🏎️

**Pro tips to never stall:**

1. **Don't stop too abruptly**
   - If you're in manual transmission, downshift as you slow down
   - Or just use automatic transmission (easier!)

2. **Use automatic transmission**
   - In vehicle selection, pick "Automatic" if available
   - The game will handle gears for you = no stalling!

3. **Give it gas when starting from a stop**
   - Press RT (throttle) gently as you start moving
   - Don't let the car roll at idle from a complete stop

4. **Don't stay in too high a gear at low speed**
   - If you're in manual, shift down (LB) as you slow down
   - Rule of thumb: 1st gear = 0-20 km/h, 2nd = 20-40, etc.

---

## 🎮 Current Gamepad Limitations

The ignition system uses keyboard scancodes that aren't mapped to gamepad buttons yet. Here's what's keyboard-only:

| Feature | Keyboard | Gamepad |
|---------|----------|---------|
| **Ignition cycle** | J key | ❌ Not mapped |
| **Restart/crank** | N key | ❌ Not mapped |
| **Neutral gear** | N key | ❌ (auto transmission doesn't need it) |
| **Park gear** | P key | ❌ Not mapped |

---

## 💡 Workaround: Use Automatic Transmission

The easiest solution if you're playing with gamepad only:

**Automatic transmission won't let you stall!**

The game automatically manages:
- ✅ Gear selection
- ✅ Clutch operation  
- ✅ Starting from stops
- ✅ No neutral/park confusion

**How to tell if you're in automatic:**
- Look at the HUD - if it shows "D" or "R" instead of "1, 2, 3, 4, 5", you're in automatic
- In automatic mode, LB/RB still work as manual gear requests (downshift/upshift)

---

## 🔧 Technical Note

The ignition and park controls use the `signals.h` system which currently binds to keyboard scancodes:

```c
#define SIG_SC_J  13 /* J  ignition cycle */
#define SIG_SC_N  17 /* N  ignition start/crank (hold) */
#define SIG_SC_P  19 /* P  park gear toggle */
```

These could be mapped to gamepad chord combos (like **LB+RB+Start** = restart) in a future update, but for now they're keyboard-only.

---

## 🏁 Bottom Line for Gamepad Players:

**Best approach:** Keep a keyboard nearby for the rare times you need to restart after stalling, OR just use automatic transmission and never worry about stalling in the first place! 🎮✨

The game is designed to be playable with gamepad for 99% of driving - ignition controls are only needed if you stall (which shouldn't happen often with automatic).
