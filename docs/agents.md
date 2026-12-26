# Let an agent drive

Use a private game copy with Open1560 build 104 and the [mod installed](../packaging/README.md). For an unattended Linux session, set `MMR_AGENT_PAD=1` before starting Wine to supply a virtual gamepad when no physical pad is attached. Select Joystick in the game and use the combined trigger profile. The original game can switch back to keyboard after launching without a pad.

From the source checkout point the bridge at that same running game.

```sh
export MCB_AGENT="$HOME/Games/MidtownMadness/remix/agent.bin"
python3 mcb.py state
python3 mcb.py mcp
```

For an MCP client, use the absolute path to Python, arguments consisting of the absolute path to mcb.py followed by `mcp`, and the same environment variable. Check that the tick advances between game_state calls. Start a race, wait for in_race and give a short throttle command. Read speed and steering again, then release control. If the bridge dies, the game expires the virtual input after one second. A live bridge maintains its lease, so explicitly release control before handing the pad back.

Optional screenshots need X11, xdotool and ImageMagick import. They capture one visible Midtown Madness window into a new PNG under shots/. Use a dedicated display for unattended play. The optional HTTP service accepts loopback JSON requests only. Do not expose it to a network. The game and bridge trust processes on the same machine.
