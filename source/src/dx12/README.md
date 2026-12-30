# DirectX 12 renderer foundation

This is a Windows-only rendering backend foundation. The existing Cube/OpenGL renderer remains available and is still the normal game renderer. The DX12 path is selected explicitly with `--renderer=dx12` and currently runs as a standalone backend preview.

## Implemented foundation

- DXGI factory and hardware-adapter selection at D3D feature level 11_0.
- D3D12 device, direct command queue, per-frame command allocators, graphics command list and monotonic fence sequencing.
- Two-buffer HWND swap chain with resize support.
- RTV and DSV descriptor heaps, a D32 depth-stencil resource and depth clear.
- Shader-visible CBV/SRV/UAV descriptor heap reserved for upcoming texture and buffer bindings.
- Viewport and scissor setup on each frame.
- Renderer accessors for the device, command list, queue, descriptor heap, frame index and back-buffer dimensions.
- SDL window resize events forwarded to the DX12 swap chain.

## Current limitations

- The preview still clears the frame; it does not draw AssaultCube world geometry, models, HUD or effects.
- The shader-visible descriptor heap is provisioned but does not yet have a descriptor allocator or resource views.
- Root signatures, graphics pipeline state objects, HLSL compilation, upload buffers and texture streaming are not implemented yet.
- The renderer is not yet connected to the game's world traversal or existing render submission code.
- Device-loss recovery and a full resize/minimize regression pass remain outstanding.

## Migration plan

1. Complete resource/descriptor allocation, upload buffers and shader compilation.
2. Build the first HLSL pipeline and draw a test triangle through the DX12 command list.
3. Add a DX12 world-geometry submission layer and port Cube world surfaces.
4. Port texture loading/binding, materials and world visibility integration.
5. Port models, animation, lighting, shadows, water, particles, HUD and text.
6. Keep OpenGL as a fallback until visual parity, map-editor behavior and gameplay regression tests pass.

The Cube world/map representation, visibility traversal, physics, networking, audio and gameplay systems remain unchanged during the renderer migration.
