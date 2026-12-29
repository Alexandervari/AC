# DirectX 12 renderer foundation

This is an isolated Windows-only backend foundation. The current Cube/OpenGL renderer remains active and unchanged.

## Implemented foundation
- DXGI factory and hardware-adapter selection with Direct3D feature level 11_0.
- D3D12 device, direct command queue, per-frame command allocators, graphics command list and fence.
- Two-buffer HWND swap chain and render-target views.
- Clear-and-present frame path.

## Not yet integrated
The current game creates its window through SDL and owns an SDL OpenGL context. A Windows native-window bridge and explicit renderer-selection path are required before this backend can be activated. This directory is not yet added to the build files; compile it only on Windows and link d3d12, dxgi and dxguid.

## Migration sequence
1. Add the backend to the Windows build and expose explicit renderer selection.
2. Add HWND access/window lifecycle integration while preserving OpenGL.
3. Validate clear/present, resize, synchronization, device removal and shutdown.
4. Add root signatures, PSOs and HLSL shader compilation.
5. Port world geometry from rendercubes.cpp and worldrender.cpp.
6. Port model rendering, texture upload/material binding, lighting and shadow passes.
7. Keep OpenGL as fallback until parity and gameplay regression tests pass.

The Cube world/map representation, visibility traversal, physics, networking, audio and gameplay systems remain unchanged.
