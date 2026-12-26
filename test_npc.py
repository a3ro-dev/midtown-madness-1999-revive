#!/usr/bin/env python3
"""Hardware-independent tests for the NPC director."""
import json
import sys
import tempfile
import threading
import unittest
from unittest.mock import Mock
from pathlib import Path

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT))

import npc_director as nd


class TestNpcDirector(unittest.TestCase):
    def test_struct_sizes_match_c(self):
        self.assertEqual(nd.HDR_FMT.size, 64)
        self.assertEqual(nd.PLAYER_FMT.size, 64)
        self.assertEqual(nd.ENTRY_FMT.size, 64)
        self.assertEqual(nd.CMD_FMT.size, 32)
        self.assertEqual(nd.CMD_OFFSET, 1152)
        self.assertEqual(nd.NPC_SHM_SIZE, 2048)

    def test_shm_roundtrip_and_seqlock(self):
        with tempfile.TemporaryDirectory() as td:
            path = Path(td) / "npc.bin"
            shm = nd.NpcShmClient(path)
            try:
                # Populate valid telemetry as the DLL would
                import struct
                struct.pack_into("<16I", shm.mm, 0,
                                 2, nd.NPC_MAGIC, 0, nd.FLAG_TELEMETRY_VALID,
                                 1234, 2, 3, 1, 2, 10, 2, 1, 0, 0, 1500, 0)
                nd.PLAYER_FMT.pack_into(
                    shm.mm, 64,
                    0.0, 0.0, 0.0,      # pos
                    0.0, 0.0, -20.0,    # vel
                    0.0, 0.0, -1.0,     # fwd
                    20.0, 0.2, 0.1, 0.5, 0.0, nd.PFLAG_SIG_LEFT, 0.0
                )
                nd.ENTRY_FMT.pack_into(
                    shm.mm, 128,
                    0x10001, nd.KIND_AMBIENT,
                    0.5, 0.0, -18.0,
                    0.0, 0.0, -12.0,
                    0.0, -1.0,
                    12.0, 18.0, 0, 2, 1, nd.VFLAG_BRAKING
                )
                nd.ENTRY_FMT.pack_into(
                    shm.mm, 192,
                    0x30000, nd.KIND_POLICE,
                    -2.0, 0.0, 20.0,
                    0.0, 0.0, -28.0,
                    0.0, -1.0,
                    28.0, 20.1, 0, 2, 4, nd.VFLAG_IN_PURSUIT | nd.VFLAG_SIREN_ON
                )
                snap = shm.read_snapshot()
                self.assertIsNotNone(snap)
                self.assertEqual(snap["weather"], 2)
                self.assertEqual(snap["tod"], 3)
                self.assertTrue(snap["dash_view"])
                self.assertEqual(len(snap["npcs"]), 2)
                self.assertAlmostEqual(snap["npcs"][0]["rel"]["rel_fwd"], 18.0, places=1)
                self.assertGreater(snap["npcs"][0]["rel"]["closing_mps"], 7.0)

                d = nd.AsyncNpcDirector(shm)
                dec, cmds = d.step(snap)
                self.assertEqual(dec["source"], "heuristic")
                self.assertEqual(len(cmds), 2)
                self.assertEqual(cmds[0]["id"], 0x10001)
                # Ensure telemetry-valid bit preserved and director active set
                hdr_flags = struct.unpack_from("<I", shm.mm, 12)[0]
                self.assertTrue(hdr_flags & nd.FLAG_TELEMETRY_VALID)
                self.assertTrue(hdr_flags & nd.FLAG_DIRECTOR_ACTIVE)
                self.assertTrue(hdr_flags & nd.FLAG_APPLY_ENABLED)
                self.assertEqual(struct.unpack_from("<I", shm.mm, 8)[0], 1)
            finally:
                shm.close()

    def test_one_inflight_request_keeps_committing(self):
        scene = nd.synthetic_scenes()[0]
        director = nd.AsyncNpcDirector(Mock(), d3_socket="/unused.sock")
        started = threading.Event()
        release = threading.Event()
        finished = threading.Event()
        worker = director._d3_worker

        def decide(_state):
            started.set()
            if not release.wait(2):
                raise TimeoutError("test did not release inference")
            return dict(nd.heuristic_decision(scene), source="d3")

        def track_worker(state):
            worker(state)
            finished.set()

        director.client.decide = Mock(side_effect=decide)
        director._d3_worker = track_worker
        try:
            self.assertEqual(director.step(scene)[0]["source"], "heuristic")
            self.assertTrue(started.wait(2))
            self.assertEqual(director.step(scene)[0]["source"], "heuristic")
            self.assertEqual(director.shm.write_commands.call_count, 2)
            director.client.decide.assert_called_once()
        finally:
            release.set()
        self.assertTrue(finished.wait(2))
        self.assertEqual(director.step(scene)[0]["source"], "d3")

    def test_high_speed_no_slam_brake_safety_rail(self):
        scenes = nd.synthetic_scenes()
        highway = scenes[0]
        # Force a high-speed ambient vehicle (28 m/s = 100.8 km/h) far ahead (ttc > 2s)
        npc = dict(highway["npcs"][0])
        npc["speed"] = 28.0
        npc["rel"] = {"rel_fwd": 45.0, "rel_right": 0.0, "dist": 45.0,
                      "closing_mps": 5.0, "ttc_s": 9.0, "align": 1.0}
        snap = dict(highway)
        snap["npcs"] = [npc]
        dec = {"source": "d3", "flow": "hold_brake", "police": "patrol", "aggression": 0}
        cmds, _ = nd.compute_npc_commands(snap, dec, {})
        self.assertLessEqual(cmds[0]["brakeBias"], 0.35)
        self.assertGreaterEqual(cmds[0]["targetSpeedScale"], 0.55)

    def test_exponential_smoothing_and_compact_prompt(self):
        sc = nd.synthetic_scenes()[1]  # rain_tailgate
        compact = nd.build_d3_state(sc)
        # Keep serialized state comfortably compact for low-latency inference
        self.assertLess(len(json.dumps(compact)), 380)
        prev = {sc["npcs"][0]["id"]: {
            "id": sc["npcs"][0]["id"],
            "kind": sc["npcs"][0]["kind"],
            "targetSpeedScale": 1.0,
            "brakeBias": 0.0,
            "laneBias": 0.0,
            "yieldFlag": 0,
            "aggression": 2,
            "ttlMs": 1500,
        }}
        dec = {"source": "heuristic", "flow": "yield", "police": "standoff", "aggression": 1}
        cmds, _ = nd.compute_npc_commands(sc, dec, prev, alpha=0.35)
        # Must move smoothly partway from 1.0 toward target, not snap instantly
        self.assertLess(cmds[0]["targetSpeedScale"], 1.0)
        self.assertGreater(cmds[0]["targetSpeedScale"], 0.55)

    def test_all_heuristic_scenes_bounded(self):
        for sc in nd.synthetic_scenes():
            dec = nd.heuristic_decision(sc)
            cmds, _ = nd.compute_npc_commands(sc, dec, {})
            for c in cmds:
                self.assertGreaterEqual(c["targetSpeedScale"], 0.35)
                self.assertLessEqual(c["targetSpeedScale"], 1.35)
                self.assertGreaterEqual(c["brakeBias"], 0.0)
                self.assertLessEqual(c["brakeBias"], 1.0)
                self.assertGreaterEqual(c["laneBias"], -1.0)
                self.assertLessEqual(c["laneBias"], 1.0)
                self.assertIn(c["aggression"], (0, 1, 2, 3, 4))


if __name__ == "__main__":
    unittest.main(verbosity=2)
