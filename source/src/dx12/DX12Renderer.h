#pragma once
#ifdef _WIN32
#include <cstdint>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <windows.h>

class DX12Renderer {
public:
    DX12Renderer() = default;
    ~DX12Renderer();
    DX12Renderer(const DX12Renderer&) = delete;
    DX12Renderer& operator=(const DX12Renderer&) = delete;
    bool initialize(HWND window, uint32_t width, uint32_t height, bool enableDebugLayer = false);
    void shutdown();
    bool beginFrame(float red, float green, float blue, float alpha = 1.0f);
    bool endFrame(bool vsync = true);
    void waitForGpu();
    bool isInitialized() const { return m_initialized; }
    const char* lastError() const { return m_lastError; }
private:
    bool createDevice();
    bool createCommandObjects();
    bool createSwapChain(HWND window, uint32_t width, uint32_t height);
    bool createRenderTargets();
    bool moveToNextFrame();
    void setError(const char* message);
    static constexpr UINT FrameCount = 2;
    Microsoft::WRL::ComPtr<IDXGIFactory6> m_factory;
    Microsoft::WRL::ComPtr<ID3D12Device> m_device;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> m_commandQueue;
    Microsoft::WRL::ComPtr<IDXGISwapChain3> m_swapChain;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> m_commandAllocators[FrameCount];
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> m_commandList;
    Microsoft::WRL::ComPtr<ID3D12Resource> m_renderTargets[FrameCount];
    Microsoft::WRL::ComPtr<ID3D12Fence> m_fence;
    HANDLE m_fenceEvent = nullptr;
    UINT64 m_fenceValues[FrameCount] = {};
    UINT m_rtvDescriptorSize = 0;
    UINT m_frameIndex = 0;
    bool m_initialized = false;
    bool m_frameOpen = false;
    const char* m_lastError = "Not initialized";
};
#endif
