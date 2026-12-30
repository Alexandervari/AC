#pragma once
#ifdef _WIN32
#include <cstdint>
#include <vector>
#include <unordered_map>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <windows.h>

struct DX12Vertex
{
    float position[3];
    float color[4];
    float texcoord[2];
    float normal[3];
};

struct DX12Material
{
    float baseColor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    float roughness = 0.8f;
    float metallic = 0.0f;
    float ambientOcclusion = 1.0f;
    uint32_t normalTextureId = 0;
    uint32_t ormTextureId = 0;
};

class DX12Renderer {
public:
    DX12Renderer() = default;
    ~DX12Renderer();
    DX12Renderer(const DX12Renderer&) = delete;
    DX12Renderer& operator=(const DX12Renderer&) = delete;

    bool initialize(HWND window, uint32_t width, uint32_t height, bool enableDebugLayer = false);
    void shutdown();
    bool resize(uint32_t width, uint32_t height);
    bool beginFrame(float red, float green, float blue, float alpha = 1.0f);
    bool endFrame(bool vsync = true);
    bool drawTestTriangle();
    bool drawGeometry(const DX12Vertex* vertices, uint32_t vertexCount,
        const uint32_t* indices, uint32_t indexCount, const float* viewProjection,
        uint32_t textureId = 0, bool uploadVertices = true,
        const DX12Material* material = nullptr);
    void registerTexture(uint32_t textureId, const void* rgbaPixels, uint32_t width,
        uint32_t height, uint32_t rowPitch, bool clamp, bool mipmap);
    void setTextureFilterMode(uint32_t mode) { m_textureFilterMode = mode > 2 ? 2 : mode; }
    void waitForGpu();

    bool isInitialized() const { return m_initialized; }
    const char* lastError() const { return m_lastError; }
    ID3D12Device* device() const { return m_device.Get(); }
    ID3D12GraphicsCommandList* commandList() const { return m_commandList.Get(); }
    ID3D12CommandQueue* commandQueue() const { return m_commandQueue.Get(); }
    ID3D12DescriptorHeap* shaderVisibleHeap() const { return m_shaderVisibleHeap.Get(); }
    UINT shaderVisibleDescriptorSize() const { return m_shaderVisibleDescriptorSize; }
    UINT frameIndex() const { return m_frameIndex; }
    uint32_t width() const { return m_width; }
    uint32_t height() const { return m_height; }

private:
    bool createDevice();
    bool createCommandObjects();
    bool createSwapChain(HWND window, uint32_t width, uint32_t height);
    bool createRenderTargets();
    bool createHdrRenderTargets();
    bool createPostProcessPipeline();
    bool createDepthStencil();
    bool createGraphicsPipeline();
    bool createTestGeometry();
    bool createDynamicGeometryBuffers();
    bool moveToNextFrame();
    bool ensureTextureUploaded(uint32_t textureId, UINT& descriptorIndex);
    void setError(const char* message);

    static constexpr UINT FrameCount = 2;
    static constexpr UINT ShaderVisibleDescriptorCount = 1024;
    static constexpr uint32_t FallbackNormalTextureId = UINT_MAX - 1;
    static constexpr uint32_t FallbackOrmTextureId = UINT_MAX - 2;
    static constexpr UINT64 GeometryVertexCapacity = 4 * 1024 * 1024;
    static constexpr UINT64 GeometryIndexCapacity = 2 * 1024 * 1024;

    struct TextureEntry
    {
        std::vector<uint8_t> pixels;
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        UINT descriptorIndex = UINT_MAX;
        uint32_t width = 0;
        uint32_t height = 0;
        bool clamp = false;
        bool mipmap = true;
    };

    Microsoft::WRL::ComPtr<IDXGIFactory6> m_factory;
    Microsoft::WRL::ComPtr<ID3D12Device> m_device;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> m_commandQueue;
    Microsoft::WRL::ComPtr<IDXGISwapChain3> m_swapChain;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_dsvHeap;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_shaderVisibleHeap;
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> m_commandAllocators[FrameCount];
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> m_commandList;
    Microsoft::WRL::ComPtr<ID3D12Resource> m_renderTargets[FrameCount];
    Microsoft::WRL::ComPtr<ID3D12Resource> m_hdrRenderTargets[FrameCount];
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_hdrRtvHeap;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> m_postProcessRootSignature;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> m_postProcessPipelineState;
    UINT m_hdrDescriptorIndices[FrameCount] = {};
    Microsoft::WRL::ComPtr<ID3D12Resource> m_depthStencil;
    Microsoft::WRL::ComPtr<ID3D12Fence> m_fence;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> m_rootSignature;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pipelineState;
    Microsoft::WRL::ComPtr<ID3D12Resource> m_vertexBuffer;
    Microsoft::WRL::ComPtr<ID3D12Resource> m_indexBuffer;
    Microsoft::WRL::ComPtr<ID3D12Resource> m_frameVertexBuffers[FrameCount];
    Microsoft::WRL::ComPtr<ID3D12Resource> m_frameIndexBuffers[FrameCount];
    Microsoft::WRL::ComPtr<ID3D12Resource> m_frameCameraBuffers[FrameCount];
    void* m_frameVertexMapped[FrameCount] = {};
    void* m_frameIndexMapped[FrameCount] = {};
    void* m_frameCameraMapped[FrameCount] = {};
    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> m_uploadResources;
    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> m_textureUploadResources[FrameCount];
    std::unordered_map<uint32_t, TextureEntry> m_textures;
    UINT m_nextTextureDescriptor = 0;
    UINT64 m_frameVertexOffset = 0;
    UINT64 m_frameIndexOffset = 0;
    UINT64 m_currentVertexBaseOffset = 0;
    uint32_t m_textureFilterMode = 2;
    bool m_hasFrameVertices = false;
    D3D12_VERTEX_BUFFER_VIEW m_vertexBufferView = {};
    D3D12_INDEX_BUFFER_VIEW m_indexBufferView = {};

    HANDLE m_fenceEvent = nullptr;
    UINT64 m_fenceValues[FrameCount] = {};
    UINT64 m_nextFenceValue = 1;
    UINT m_rtvDescriptorSize = 0;
    UINT m_dsvDescriptorSize = 0;
    UINT m_shaderVisibleDescriptorSize = 0;
    UINT m_frameIndex = 0;
    uint32_t m_width = 0;
    uint32_t m_height = 0;
    bool m_initialized = false;
    bool m_frameOpen = false;
    const char* m_lastError = "Not initialized";
};
#endif
