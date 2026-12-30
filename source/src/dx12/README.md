# DirectX 12 world-rendering migration

This is a Windows-only rendering backend migration. The existing Cube/OpenGL path remains the fallback. Use `--renderer=dx12` to run the game with the first DX12 world-geometry pass, or `--renderer=dx12-preview` to open the standalone triangle smoke test.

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

- The DX12 game path now submits the Cube world's generated floor, ceiling and wall batches as indexed triangle geometry, and uses the active OpenGL projection/model-view matrices as the camera source.
- The world pass now carries UV coordinates and generated face normals, and uses an HLSL directional diffuse + ambient lighting shader. World textures are not yet sampled; sky rendering, models, HUD, particles, water, shadow maps and post-processing remain unported.
- The legacy OpenGL renderer still runs to provide the existing game systems and to generate the current world geometry; its framebuffer is not presented in DX12 game mode.
- The shader-visible descriptor heap is provisioned but does not yet have a descriptor allocator or resource views.
- Device-loss recovery and a full resize/minimize regression pass remain outstanding.
- The DX12 game path has not yet been built or run through a full map/gameplay test; this must be verified on Windows.

## Migration plan

1. Port world texture loading/binding and sky rendering.
2. Port models, animation, lighting, shadows, water, particles, HUD and text.
3. Replace the temporary OpenGL matrix readback with a native DX12 camera constant update.
4. Keep OpenGL as a fallback until visual parity, map-editor behavior and gameplay regression tests pass.

The Cube world/map representation, visibility traversal, physics, networking, audio and gameplay systems remain unchanged during the renderer migration.

## Dynamic geometry submission

The renderer now owns per-frame persistently mapped upload buffers for vertex data, 32-bit indices, and camera constants. The buffers are separated by swap-chain frame so CPU writes do not overwrite geometry still being consumed by the GPU. Geometry can be submitted with `drawGeometry` using `DX12Vertex` data, triangle-list indices, and a row-major row-vector view-projection matrix (16 floats). The initial test-triangle path remains available as a pipeline smoke test.

The first world pass converts the engine's existing triangle, triangle-strip and quad batches into a triangle list before submission. Position, baked vertex colour and UV data are preserved; face normals are accumulated from submitted triangles for the initial directional-light shader. The camera matrix is composed from the current OpenGL projection and model-view matrices, then adjusted for Direct3D clip-space depth and viewport orientation.


## HDR and bloom post-processing

- The DX12 world pass now renders into per-frame R16G16B16A16_FLOAT targets rather than directly into the swap-chain buffers.
- The world PBR shader preserves linear HDR lighting values; the final full-screen pass applies an ACES-style tone map and gamma conversion.
- A lightweight thresholded bloom contribution is sampled in the final pass before tone mapping.
- HDR resources and SRVs are recreated on resize, and the two frame targets remain isolated by swap-chain frame index.
- Dynamic shadow maps are not yet enabled. The current world submission sends batches directly to the color pass and does not retain a complete frame geometry list for a correctly ordered shadow-depth pass. The next renderer step is a frame geometry queue and native world/light camera matrices, followed by shadow depth rendering and shadow sampling.
