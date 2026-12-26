# NPC director

`./remix-play` starts `npc_director.py` beside Wine and stops it when the session ends. The director exchanges telemetry and commands with the runtime through `remix/npc.bin` (NPC1, 2048 bytes). It blends commands at about 20 Hz and asks D3 for traffic flow, police posture, and aggression at up to 3 Hz by default. The worker allows one request at a time. The bridge expires command leases after 1.5 seconds.

The director starts its own `llama-server` on a private Unix socket and selects CUDA0. It requests full layer offload and places model tensors on CUDA0. It checks model placement before sending scenes. The host still handles tokenization, HTTP, telemetry, and deterministic traffic rules. If CUDA startup fails or a decision is missing, stale, or below the confidence threshold, the director uses deterministic traffic rules. The launcher keeps simulation braking disabled and writes director diagnostics to `npc-director.log`.

## Local setup

The default inference bundle is `~/Games/MidtownMadness/inference`. Set `MMR_D3_HOME` to point at a different bundle with the same layout. It must contain the SystemOne-capable server at `usr/bin/llama-server`, its libraries in `usr/lib`, `usr/lib/ggml/libggml-cuda.so`, and `vllm-d3-edge-Q8_0.gguf`. The NVIDIA driver and CUDA 13 runtime, cuBLAS, and NCCL must be available. With the existing bundle and NVIDIA driver, install the missing user-space libraries into the bundle with:

```sh
uv pip install --target "${MMR_D3_HOME:-$HOME/Games/MidtownMadness/inference}/cuda-deps" \
  'nvidia-cuda-runtime>=13,<14' 'nvidia-cublas>=13,<14' nvidia-nccl-cu13
```

CUDA0 is the first visible CUDA device. Set `CUDA_VISIBLE_DEVICES` to the desired NVIDIA GPU UUID on multi-GPU hosts.

## Verify without launching Wine

```sh
bash -n remix-play
python3 -m unittest -v test_npc
python3 npc_director.py bench --samples 6
```

The benchmark starts and stops the same private CUDA service used during play. It sends synthetic scenes and exits unsuccessfully if startup or any request fails. `python3 npc_director.py status` reads a telemetry snapshot. `run --no-d3` is available for deterministic-only bridge testing.

On the locally extracted Arch llama.cpp bundle, the loader also needs a host backend for initialization. If it reports `make_cpu_buft_list: no CPU backend found`, run the following once from the inference folder (only if the target exists and the link is absent).

```sh
ln -s ../lib/ggml/libggml-cpu-x64.so usr/bin/libggml-cpu-x64.so
```

The CUDA placement check still requires full layer offload before issuing decisions. The release machine logged 13/13 on CUDA0. Three synthetic requests completed in 67.4, 46.2 and 46.5 ms. These figures exclude server startup and are separate from the game's frame time.
