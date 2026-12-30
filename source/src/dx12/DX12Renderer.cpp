#include "DX12Renderer.h"
#ifdef _WIN32
#include <d3dcompiler.h>
#include <cstring>
#include <utility>
#endif
#ifdef _WIN32
using Microsoft::WRL::ComPtr;

DX12Renderer::~DX12Renderer() { shutdown(); }
void DX12Renderer::setError(const char* message) { m_lastError = message; }

bool DX12Renderer::initialize(HWND window, uint32_t width, uint32_t height, bool enableDebugLayer)
{
    if(m_initialized || !window || !width || !height)
    {
        setError("Invalid initialization state or dimensions");
        return false;
    }
#if defined(_DEBUG)
    enableDebugLayer = true;
#endif
    if(enableDebugLayer)
    {
        ComPtr<ID3D12Debug> debug;
        if(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
    }

    UINT flags = 0;
#if defined(_DEBUG)
    if(enableDebugLayer) flags |= DXGI_CREATE_FACTORY_DEBUG;
#endif
    HRESULT hr = CreateDXGIFactory2(flags, IID_PPV_ARGS(&m_factory));
    if(FAILED(hr))
    {
        setError("CreateDXGIFactory2 failed");
        shutdown();
        return false;
    }

    m_width = width;
    m_height = height;
    if(!createDevice() || !createCommandObjects() ||
       !createSwapChain(window, width, height) ||
       !createRenderTargets() || !createDepthStencil() ||
       !createGraphicsPipeline() || !createDynamicGeometryBuffers() || !createTestGeometry())
    {
        shutdown();
        return false;
    }

    const uint8_t whitePixel[4] = { 255, 255, 255, 255 };
    const uint8_t flatNormalPixel[4] = { 128, 128, 255, 255 };
    const uint8_t defaultOrmPixel[4] = { 255, 255, 0, 255 };
    registerTexture(0, whitePixel, 1, 1, 4, false, false);
    registerTexture(FallbackNormalTextureId, flatNormalPixel, 1, 1, 4, false, false);
    registerTexture(FallbackOrmTextureId, defaultOrmPixel, 1, 1, 4, false, false);
    m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();
    m_initialized = true;
    setError("Success");
    return true;
}

bool DX12Renderer::createDevice()
{
    ComPtr<IDXGIAdapter1> adapter;
    for(UINT i = 0; m_factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i)
    {
        DXGI_ADAPTER_DESC1 desc = {};
        adapter->GetDesc1(&desc);
        if(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
        {
            adapter.Reset();
            continue;
        }
        if(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_device))))
            return true;
        adapter.Reset();
    }
    setError("No hardware adapter supports D3D_FEATURE_LEVEL_11_0");
    return false;
}

bool DX12Renderer::createCommandObjects()
{
    D3D12_COMMAND_QUEUE_DESC queueDesc = {};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    HRESULT hr = m_device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_commandQueue));
    if(FAILED(hr)) { setError("CreateCommandQueue failed"); return false; }

    for(UINT i = 0; i < FrameCount; ++i)
    {
        hr = m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_commandAllocators[i]));
        if(FAILED(hr)) { setError("CreateCommandAllocator failed"); return false; }
    }

    hr = m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
        m_commandAllocators[0].Get(), nullptr, IID_PPV_ARGS(&m_commandList));
    if(FAILED(hr)) { setError("CreateCommandList failed"); return false; }
    m_commandList->Close();

    hr = m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence));
    if(FAILED(hr)) { setError("CreateFence failed"); return false; }

    m_fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if(!m_fenceEvent) { setError("CreateEvent failed"); return false; }
    return true;
}

bool DX12Renderer::createSwapChain(HWND hwnd, uint32_t width, uint32_t height)
{
    DXGI_SWAP_CHAIN_DESC1 desc = {};
    desc.Width = width;
    desc.Height = height;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = FrameCount;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    ComPtr<IDXGISwapChain1> swapChain;
    HRESULT hr = m_factory->CreateSwapChainForHwnd(
        m_commandQueue.Get(), hwnd, &desc, nullptr, nullptr, &swapChain);
    if(FAILED(hr)) { setError("CreateSwapChainForHwnd failed"); return false; }
    hr = swapChain.As(&m_swapChain);
    if(FAILED(hr)) { setError("Query IDXGISwapChain3 failed"); return false; }

    m_factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    return true;
}

bool DX12Renderer::createRenderTargets()
{
    if(!m_rtvHeap)
    {
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
        heapDesc.NumDescriptors = FrameCount;
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        HRESULT hr = m_device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_rtvHeap));
        if(FAILED(hr)) { setError("Create RTV descriptor heap failed"); return false; }
        m_rtvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    }

    D3D12_CPU_DESCRIPTOR_HANDLE handle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    for(UINT i = 0; i < FrameCount; ++i)
    {
        HRESULT hr = m_swapChain->GetBuffer(i, IID_PPV_ARGS(&m_renderTargets[i]));
        if(FAILED(hr)) { setError("Swap-chain GetBuffer failed"); return false; }
        m_device->CreateRenderTargetView(m_renderTargets[i].Get(), nullptr, handle);
        handle.ptr += m_rtvDescriptorSize;
    }

    if(!m_shaderVisibleHeap)
    {
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
        heapDesc.NumDescriptors = ShaderVisibleDescriptorCount;
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        HRESULT hr = m_device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_shaderVisibleHeap));
        if(FAILED(hr)) { setError("Create shader-visible descriptor heap failed"); return false; }
        m_shaderVisibleDescriptorSize =
            m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }
    return true;
}

bool DX12Renderer::createDepthStencil()
{
    if(!m_dsvHeap)
    {
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
        heapDesc.NumDescriptors = 1;
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        HRESULT hr = m_device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_dsvHeap));
        if(FAILED(hr)) { setError("Create DSV descriptor heap failed"); return false; }
        m_dsvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    }

    D3D12_RESOURCE_DESC resourceDesc = {};
    resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resourceDesc.Alignment = 0;
    resourceDesc.Width = m_width;
    resourceDesc.Height = m_height;
    resourceDesc.DepthOrArraySize = 1;
    resourceDesc.MipLevels = 1;
    resourceDesc.Format = DXGI_FORMAT_D32_FLOAT;
    resourceDesc.SampleDesc.Count = 1;
    resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_HEAP_PROPERTIES heapProperties = {};
    heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;

    D3D12_CLEAR_VALUE clearValue = {};
    clearValue.Format = DXGI_FORMAT_D32_FLOAT;
    clearValue.DepthStencil.Depth = 1.0f;
    clearValue.DepthStencil.Stencil = 0;

    HRESULT hr = m_device->CreateCommittedResource(
        &heapProperties, D3D12_HEAP_FLAG_NONE, &resourceDesc,
        D3D12_RESOURCE_STATE_DEPTH_WRITE, &clearValue, IID_PPV_ARGS(&m_depthStencil));
    if(FAILED(hr)) { setError("Create depth-stencil resource failed"); return false; }

    D3D12_DEPTH_STENCIL_VIEW_DESC viewDesc = {};
    viewDesc.Format = DXGI_FORMAT_D32_FLOAT;
    viewDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    viewDesc.Flags = D3D12_DSV_FLAG_NONE;
    m_device->CreateDepthStencilView(
        m_depthStencil.Get(), &viewDesc, m_dsvHeap->GetCPUDescriptorHandleForHeapStart());
    return true;
}


bool DX12Renderer::createGraphicsPipeline()
{
    static const char* shaderSource =
        "cbuffer CameraConstants : register(b0) { row_major float4x4 viewProjection; float4 lightDirection; float4 lightColor; float4 ambientColor; };"
        "cbuffer MaterialConstants : register(b1) { float4 baseColorFactor; float roughnessFactor; float metallicFactor; float aoFactor; uint samplerIndex; };"
        "Texture2D worldTexture : register(t0); Texture2D normalTexture : register(t1); Texture2D ormTexture : register(t2);"
        "SamplerState bilinearWrap : register(s0); SamplerState trilinearWrap : register(s1); SamplerState anisotropicWrap : register(s2);"
        "SamplerState bilinearClamp : register(s3); SamplerState trilinearClamp : register(s4); SamplerState anisotropicClamp : register(s5);"
        "struct VSInput { float3 position : POSITION; float4 color : COLOR; float2 texcoord : TEXCOORD0; float3 normal : NORMAL; };"
        "struct PSInput { float4 position : SV_POSITION; float4 color : COLOR; float2 texcoord : TEXCOORD0; float3 normal : NORMAL; float3 worldPosition : TEXCOORD1; };"
        "PSInput VSMain(VSInput input) { PSInput o; o.position=mul(float4(input.position,1.0f),viewProjection); o.color=input.color; o.texcoord=input.texcoord; o.normal=input.normal; o.worldPosition=input.position; return o; }"
        "float3 FresnelSchlick(float cosTheta,float3 f0) { return f0+(1.0f-f0)*pow(saturate(1.0f-cosTheta),5.0f); }"
        "float DistributionGGX(float3 n,float3 h,float roughness) { float a=roughness*roughness; float a2=a*a; float nh=max(dot(n,h),0.0f); float nh2=nh*nh; float d=nh2*(a2-1.0f)+1.0f; return a2/max(3.14159265f*d*d,0.0001f); }"
        "float GeometrySchlickGGX(float nv,float roughness) { float r=roughness+1.0f; float k=(r*r)/8.0f; return nv/max(nv*(1.0f-k)+k,0.0001f); }"
        "float GeometrySmith(float3 n,float3 v,float3 l,float roughness) { return GeometrySchlickGGX(max(dot(n,v),0.0f),roughness)*GeometrySchlickGGX(max(dot(n,l),0.0f),roughness); }"
        "float4 PSMain(PSInput input) : SV_TARGET {"
        "float4 texel; if(samplerIndex==0) texel=worldTexture.Sample(bilinearWrap,input.texcoord); else if(samplerIndex==1) texel=worldTexture.Sample(trilinearWrap,input.texcoord); else if(samplerIndex==2) texel=worldTexture.Sample(anisotropicWrap,input.texcoord); else if(samplerIndex==3) texel=worldTexture.Sample(bilinearClamp,input.texcoord); else if(samplerIndex==4) texel=worldTexture.Sample(trilinearClamp,input.texcoord); else texel=worldTexture.Sample(anisotropicClamp,input.texcoord);"
        "float4 orm=ormTexture.Sample(bilinearWrap,input.texcoord); float3 n=normalize(input.normal);"
        "float3 dp1=ddx(input.worldPosition), dp2=ddy(input.worldPosition); float2 duv1=ddx(input.texcoord), duv2=ddy(input.texcoord);"
        "float3 tangent=normalize(dp1*duv2.y-dp2*duv1.y); float3 bitangent=normalize(-dp1*duv2.x+dp2*duv1.x);"
        "float3 tangentNormal=normalTexture.Sample(bilinearWrap,input.texcoord).xyz*2.0f-1.0f; n=normalize(tangent*tangentNormal.x+bitangent*tangentNormal.y+n*tangentNormal.z);"
        "float3 albedo=pow(saturate(texel.rgb*input.color.rgb*baseColorFactor.rgb),2.2f); float3 l=normalize(-lightDirection.xyz); float3 v=float3(0.0f,0.0f,1.0f); float3 h=normalize(v+l);"
        "float roughness=clamp(roughnessFactor*orm.g,0.045f,1.0f); float metallic=saturate(metallicFactor*orm.b); float ao=saturate(aoFactor*orm.r); float3 f0=lerp(float3(0.04f,0.04f,0.04f),albedo,metallic);"
        "float ndl=max(dot(n,l),0.0f); float ndv=max(dot(n,v),0.001f); float3 f=FresnelSchlick(max(dot(h,v),0.0f),f0);"
        "float d=DistributionGGX(n,h,roughness); float g=GeometrySmith(n,v,l,roughness); float3 specular=(d*g*f)/max(4.0f*ndv*max(dot(n,l),0.001f),0.001f);"
        "float3 kd=(1.0f-f)*(1.0f-metallic); float3 radiance=lightColor.rgb; float3 direct=(kd*albedo/3.14159265f+specular)*radiance*ndl;"
        "float3 ambient=ambientColor.rgb*albedo*(1.0f-metallic)*ao; float3 color=ambient+direct; color=color/(color+1.0f); color=pow(saturate(color),1.0f/2.2f);"
        "return float4(color,input.color.a*texel.a*baseColorFactor.a); }";

    ComPtr<ID3DBlob> vertexShader, pixelShader, errors;
    HRESULT hr = D3DCompile(shaderSource, strlen(shaderSource), "DX12EmbeddedTriangle.hlsl",
        nullptr, nullptr, "VSMain", "vs_5_0", D3DCOMPILE_ENABLE_STRICTNESS, 0,
        &vertexShader, &errors);
    if(FAILED(hr)) { setError("HLSL vertex shader compilation failed"); return false; }
    errors.Reset();
    hr = D3DCompile(shaderSource, strlen(shaderSource), "DX12EmbeddedTriangle.hlsl",
        nullptr, nullptr, "PSMain", "ps_5_0", D3DCOMPILE_ENABLE_STRICTNESS, 0,
        &pixelShader, &errors);
    if(FAILED(hr)) { setError("HLSL pixel shader compilation failed"); return false; }

    D3D12_DESCRIPTOR_RANGE textureRanges[3] = {};
    for(UINT i = 0; i < 3; ++i)
    {
        textureRanges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        textureRanges[i].NumDescriptors = 1;
        textureRanges[i].BaseShaderRegister = i;
        textureRanges[i].RegisterSpace = 0;
        textureRanges[i].OffsetInDescriptorsFromTableStart = 0;
    }

    D3D12_ROOT_PARAMETER rootParameters[5] = {};
    rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[0].Descriptor.ShaderRegister = 0;
    rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    for(UINT i = 0; i < 3; ++i)
    {
        rootParameters[1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        rootParameters[1 + i].DescriptorTable.NumDescriptorRanges = 1;
        rootParameters[1 + i].DescriptorTable.pDescriptorRanges = &textureRanges[i];
        rootParameters[1 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    rootParameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rootParameters[4].Constants.ShaderRegister = 1;
    rootParameters[4].Constants.Num32BitValues = 8;
    rootParameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC staticSamplers[6] = {};
    const D3D12_FILTER samplerFilters[3] = { D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT,
        D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_FILTER_ANISOTROPIC };
    for(UINT i = 0; i < 6; ++i)
    {
        D3D12_STATIC_SAMPLER_DESC& sampler = staticSamplers[i];
        sampler.Filter = samplerFilters[i % 3];
        sampler.AddressU = sampler.AddressV = sampler.AddressW =
            (i < 3 ? D3D12_TEXTURE_ADDRESS_MODE_WRAP : D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
        sampler.MipLODBias = 0.0f;
        sampler.MaxAnisotropy = 8;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
        sampler.MinLOD = 0.0f;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderRegister = i;
        sampler.RegisterSpace = 0;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }

    D3D12_ROOT_SIGNATURE_DESC rootDesc = {};
    rootDesc.NumParameters = 5;
    rootDesc.pParameters = rootParameters;
    rootDesc.NumStaticSamplers = 6;
    rootDesc.pStaticSamplers = staticSamplers;
    rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> serializedRoot, rootErrors;
    hr = D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1,
        &serializedRoot, &rootErrors);
    if(FAILED(hr)) { setError("Root signature serialization failed"); return false; }
    hr = m_device->CreateRootSignature(0, serializedRoot->GetBufferPointer(),
        serializedRoot->GetBufferSize(), IID_PPV_ARGS(&m_rootSignature));
    if(FAILED(hr)) { setError("CreateRootSignature failed"); return false; }

    D3D12_INPUT_ELEMENT_DESC inputLayout[] =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12,
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 28,
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 36,
          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso = {};
    pso.pRootSignature = m_rootSignature.Get();
    pso.VS = { vertexShader->GetBufferPointer(), vertexShader->GetBufferSize() };
    pso.PS = { pixelShader->GetBufferPointer(), pixelShader->GetBufferSize() };
    pso.BlendState.AlphaToCoverageEnable = FALSE;
    pso.BlendState.IndependentBlendEnable = FALSE;
    const D3D12_RENDER_TARGET_BLEND_DESC defaultBlend =
    {
        FALSE, FALSE,
        D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
        D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
        D3D12_LOGIC_OP_NOOP,
        D3D12_COLOR_WRITE_ENABLE_ALL
    };
    for(UINT i = 0; i < 8; ++i) pso.BlendState.RenderTarget[i] = defaultBlend;
    pso.SampleMask = UINT_MAX;
    pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pso.RasterizerState.DepthClipEnable = TRUE;
    pso.DepthStencilState.DepthEnable = TRUE;
    pso.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    pso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    pso.DepthStencilState.StencilEnable = FALSE;
    pso.InputLayout = { inputLayout, _countof(inputLayout) };
    pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pso.NumRenderTargets = 1;
    pso.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    pso.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    pso.SampleDesc.Count = 1;

    hr = m_device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&m_pipelineState));
    if(FAILED(hr)) { setError("CreateGraphicsPipelineState failed"); return false; }
    return true;
}

bool DX12Renderer::createDynamicGeometryBuffers()
{
    D3D12_HEAP_PROPERTIES heap = {};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;

    auto createMappedBuffer = [&](UINT64 size, ComPtr<ID3D12Resource>& resource, void*& mapped)
    {
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        HRESULT hr = m_device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&resource));
        if(FAILED(hr)) return false;
        D3D12_RANGE readRange = { 0, 0 };
        return SUCCEEDED(resource->Map(0, &readRange, &mapped));
    };

    for(UINT i = 0; i < FrameCount; ++i)
    {
        if(!createMappedBuffer(GeometryVertexCapacity, m_frameVertexBuffers[i], m_frameVertexMapped[i]) ||
           !createMappedBuffer(GeometryIndexCapacity, m_frameIndexBuffers[i], m_frameIndexMapped[i]) ||
           !createMappedBuffer(256, m_frameCameraBuffers[i], m_frameCameraMapped[i]))
        {
            setError("Create or map per-frame geometry upload buffers failed");
            return false;
        }
    }
    return true;
}

bool DX12Renderer::createTestGeometry()
{
    struct Vertex { float position[3]; float color[4]; float texcoord[2]; float normal[3]; };
    const Vertex vertices[] =
    {
        { {  0.0f,  0.55f, 0.5f }, { 1.0f, 0.25f, 0.18f, 1.0f }, { 0.5f, 0.0f }, { 0.0f, 0.0f, -1.0f } },
        { {  0.55f, -0.45f, 0.5f }, { 0.2f, 0.85f, 0.4f, 1.0f }, { 1.0f, 1.0f }, { 0.0f, 0.0f, -1.0f } },
        { { -0.55f, -0.45f, 0.5f }, { 0.2f, 0.55f, 1.0f, 1.0f }, { 0.0f, 1.0f }, { 0.0f, 0.0f, -1.0f } }
    };
    const uint16_t indices[] = { 0, 1, 2 };

    D3D12_HEAP_PROPERTIES defaultHeap = {};
    defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
    defaultHeap.CreationNodeMask = 1;
    defaultHeap.VisibleNodeMask = 1;
    D3D12_HEAP_PROPERTIES uploadHeap = {};
    uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
    uploadHeap.CreationNodeMask = 1;
    uploadHeap.VisibleNodeMask = 1;

    auto createUploadedBuffer = [&](const void* data, UINT64 size,
        D3D12_RESOURCE_STATES finalState, ComPtr<ID3D12Resource>& destination)
    {
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        ComPtr<ID3D12Resource> upload;
        HRESULT result = m_device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE,
            &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&destination));
        if(FAILED(result)) return false;
        result = m_device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE,
            &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload));
        if(FAILED(result)) return false;
        void* mapped = nullptr;
        D3D12_RANGE readRange = { 0, 0 };
        result = upload->Map(0, &readRange, &mapped);
        if(FAILED(result)) return false;
        memcpy(mapped, data, static_cast<size_t>(size));
        upload->Unmap(0, nullptr);
        m_uploadResources.push_back(upload);
        m_commandList->CopyBufferRegion(destination.Get(), 0, upload.Get(), 0, size);
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = destination.Get();
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter = finalState;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        m_commandList->ResourceBarrier(1, &barrier);
        return true;
    };

    HRESULT hr = m_commandAllocators[0]->Reset();
    if(FAILED(hr)) { setError("Geometry command allocator reset failed"); return false; }
    hr = m_commandList->Reset(m_commandAllocators[0].Get(), nullptr);
    if(FAILED(hr)) { setError("Geometry command list reset failed"); return false; }

    if(!createUploadedBuffer(vertices, sizeof(vertices),
        D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, m_vertexBuffer) ||
       !createUploadedBuffer(indices, sizeof(indices),
        D3D12_RESOURCE_STATE_INDEX_BUFFER, m_indexBuffer))
    {
        setError("GPU geometry buffer creation or upload failed");
        return false;
    }

    hr = m_commandList->Close();
    if(FAILED(hr)) { setError("Geometry command list close failed"); return false; }
    ID3D12CommandList* lists[] = { m_commandList.Get() };
    m_commandQueue->ExecuteCommandLists(1, lists);
    waitForGpu();
    m_uploadResources.clear();

    m_vertexBufferView.BufferLocation = m_vertexBuffer->GetGPUVirtualAddress();
    m_vertexBufferView.SizeInBytes = sizeof(vertices);
    m_vertexBufferView.StrideInBytes = sizeof(Vertex);
    m_indexBufferView.BufferLocation = m_indexBuffer->GetGPUVirtualAddress();
    m_indexBufferView.SizeInBytes = sizeof(indices);
    m_indexBufferView.Format = DXGI_FORMAT_R16_UINT;
    return true;
}

void DX12Renderer::registerTexture(uint32_t textureId, const void* rgbaPixels,
    uint32_t width, uint32_t height, uint32_t rowPitch, bool clamp, bool mipmap)
{
    if(!rgbaPixels || !width || !height || rowPitch < width * 4) return;
    if(m_textures.find(textureId) != m_textures.end()) return;

    TextureEntry entry;
    entry.width = width;
    entry.height = height;
    entry.clamp = clamp;
    entry.mipmap = mipmap;
    entry.pixels.resize(static_cast<size_t>(width) * height * 4);
    const uint8_t* source = static_cast<const uint8_t*>(rgbaPixels);
    for(uint32_t y = 0; y < height; ++y)
        memcpy(entry.pixels.data() + static_cast<size_t>(y) * width * 4,
            source + static_cast<size_t>(y) * rowPitch, static_cast<size_t>(width) * 4);
    m_textures.emplace(textureId, std::move(entry));
}

bool DX12Renderer::ensureTextureUploaded(uint32_t textureId, UINT& descriptorIndex)
{
    auto found = m_textures.find(textureId);
    if(found == m_textures.end()) found = m_textures.find(0);
    if(found == m_textures.end()) { setError("DX12 fallback texture is unavailable"); return false; }
    TextureEntry& texture = found->second;
    if(texture.resource)
    {
        descriptorIndex = texture.descriptorIndex;
        return true;
    }
    if(texture.pixels.empty()) { setError("DX12 texture CPU data is unavailable"); return false; }
    if(m_nextTextureDescriptor >= ShaderVisibleDescriptorCount)
    {
        setError("DX12 shader-visible texture descriptor heap is full");
        return false;
    }

    std::vector<std::vector<uint8_t>> mipPixels;
    std::vector<uint32_t> mipWidths, mipHeights;
    mipPixels.push_back(texture.pixels);
    mipWidths.push_back(texture.width);
    mipHeights.push_back(texture.height);
    while(texture.mipmap && (mipWidths.back() > 1 || mipHeights.back() > 1))
    {
        const uint32_t sourceWidth = mipWidths.back(), sourceHeight = mipHeights.back();
        const uint32_t nextWidth = sourceWidth > 1 ? sourceWidth / 2 : 1;
        const uint32_t nextHeight = sourceHeight > 1 ? sourceHeight / 2 : 1;
        std::vector<uint8_t> nextPixels(static_cast<size_t>(nextWidth) * nextHeight * 4);
        const std::vector<uint8_t>& previous = mipPixels.back();
        for(uint32_t y = 0; y < nextHeight; ++y)
            for(uint32_t x = 0; x < nextWidth; ++x)
                for(uint32_t channel = 0; channel < 4; ++channel)
                {
                    uint32_t sum = 0;
                    for(uint32_t oy = 0; oy < 2; ++oy)
                        for(uint32_t ox = 0; ox < 2; ++ox)
                        {
                            const uint32_t candidateX = x * 2 + ox;
                            const uint32_t sx = candidateX < sourceWidth ? candidateX : sourceWidth - 1;
                            const uint32_t candidateY = y * 2 + oy;
                            const uint32_t sy = candidateY < sourceHeight ? candidateY : sourceHeight - 1;
                            sum += previous[(static_cast<size_t>(sy) * sourceWidth + sx) * 4 + channel];
                        }
                    nextPixels[(static_cast<size_t>(y) * nextWidth + x) * 4 + channel] =
                        static_cast<uint8_t>(sum / 4);
                }
        mipPixels.push_back(std::move(nextPixels));
        mipWidths.push_back(nextWidth);
        mipHeights.push_back(nextHeight);
    }
    const UINT mipLevels = static_cast<UINT>(mipPixels.size());

    D3D12_RESOURCE_DESC textureDesc = {};
    textureDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    textureDesc.Width = texture.width;
    textureDesc.Height = texture.height;
    textureDesc.DepthOrArraySize = 1;
    textureDesc.MipLevels = static_cast<UINT16>(mipLevels);
    textureDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    textureDesc.SampleDesc.Count = 1;
    textureDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

    D3D12_HEAP_PROPERTIES defaultHeap = {};
    defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
    defaultHeap.CreationNodeMask = 1;
    defaultHeap.VisibleNodeMask = 1;
    HRESULT hr = m_device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE,
        &textureDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture.resource));
    if(FAILED(hr)) { setError("Create DX12 texture resource failed"); return false; }

    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(mipLevels);
    std::vector<UINT> rowCounts(mipLevels);
    std::vector<UINT64> rowSizes(mipLevels);
    UINT64 uploadBytes = 0;
    m_device->GetCopyableFootprints(&textureDesc, 0, mipLevels, 0,
        footprints.data(), rowCounts.data(), rowSizes.data(), &uploadBytes);
    D3D12_RESOURCE_DESC uploadDesc = {};
    uploadDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    uploadDesc.Width = uploadBytes;
    uploadDesc.Height = 1;
    uploadDesc.DepthOrArraySize = 1;
    uploadDesc.MipLevels = 1;
    uploadDesc.SampleDesc.Count = 1;
    uploadDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_HEAP_PROPERTIES uploadHeap = {};
    uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
    uploadHeap.CreationNodeMask = 1;
    uploadHeap.VisibleNodeMask = 1;
    ComPtr<ID3D12Resource> upload;
    hr = m_device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE,
        &uploadDesc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload));
    if(FAILED(hr)) { texture.resource.Reset(); setError("Create DX12 texture upload buffer failed"); return false; }

    uint8_t* mapped = nullptr;
    D3D12_RANGE readRange = { 0, 0 };
    hr = upload->Map(0, &readRange, reinterpret_cast<void**>(&mapped));
    if(FAILED(hr)) { texture.resource.Reset(); setError("Map DX12 texture upload buffer failed"); return false; }
    for(UINT mip = 0; mip < mipLevels; ++mip)
        for(UINT y = 0; y < rowCounts[mip]; ++y)
            memcpy(mapped + footprints[mip].Offset + static_cast<size_t>(y) * footprints[mip].Footprint.RowPitch,
                mipPixels[mip].data() + static_cast<size_t>(y) * mipWidths[mip] * 4,
                static_cast<size_t>(rowSizes[mip]));
    upload->Unmap(0, nullptr);

    for(UINT mip = 0; mip < mipLevels; ++mip)
    {
        D3D12_TEXTURE_COPY_LOCATION destination = {};
        destination.pResource = texture.resource.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        destination.SubresourceIndex = mip;
        D3D12_TEXTURE_COPY_LOCATION source = {};
        source.pResource = upload.Get();
        source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        source.PlacedFootprint = footprints[mip];
        m_commandList->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    }

    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = texture.resource.Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    m_commandList->ResourceBarrier(1, &barrier);

    texture.descriptorIndex = m_nextTextureDescriptor++;
    D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Texture2D.MipLevels = mipLevels;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = m_shaderVisibleHeap->GetCPUDescriptorHandleForHeapStart();
    cpu.ptr += static_cast<SIZE_T>(texture.descriptorIndex) * m_shaderVisibleDescriptorSize;
    m_device->CreateShaderResourceView(texture.resource.Get(), &srv, cpu);
    m_textureUploadResources[m_frameIndex].push_back(upload);
    texture.pixels.clear();
    texture.pixels.shrink_to_fit();
    descriptorIndex = texture.descriptorIndex;
    return true;
}

bool DX12Renderer::drawGeometry(const DX12Vertex* vertices, uint32_t vertexCount,
    const uint32_t* indices, uint32_t indexCount, const float* viewProjection,
    uint32_t textureId, bool uploadVertices, const DX12Material* material)
{
    if(!m_initialized || !m_frameOpen || !indices || !viewProjection ||
       !vertexCount || !indexCount || indexCount % 3 != 0 ||
       (uploadVertices && !vertices) || (!uploadVertices && !m_hasFrameVertices)) return false;

    const UINT64 vertexBytes = static_cast<UINT64>(vertexCount) * sizeof(DX12Vertex);
    const UINT64 indexBytes = static_cast<UINT64>(indexCount) * sizeof(uint32_t);
    if((uploadVertices && m_frameVertexOffset + vertexBytes > GeometryVertexCapacity) ||
       m_frameIndexOffset + indexBytes > GeometryIndexCapacity)
    {
        setError("Submitted geometry exceeds per-frame upload buffer capacity");
        return false;
    }

    if(uploadVertices)
    {
        m_currentVertexBaseOffset = m_frameVertexOffset;
        memcpy(static_cast<uint8_t*>(m_frameVertexMapped[m_frameIndex]) + m_frameVertexOffset,
            vertices, static_cast<size_t>(vertexBytes));
        m_frameVertexOffset += vertexBytes;
        m_hasFrameVertices = true;
    }
    memcpy(static_cast<uint8_t*>(m_frameIndexMapped[m_frameIndex]) + m_frameIndexOffset,
        indices, static_cast<size_t>(indexBytes));

    float cameraConstants[28] = {};
    memcpy(cameraConstants, viewProjection, sizeof(float) * 16);
    cameraConstants[16] = 0.35f;
    cameraConstants[17] = -0.8f;
    cameraConstants[18] = 0.45f;
    cameraConstants[20] = 0.85f;
    cameraConstants[21] = 0.82f;
    cameraConstants[22] = 0.78f;
    cameraConstants[23] = 0.72f;
    cameraConstants[24] = 0.28f;
    cameraConstants[25] = 0.30f;
    cameraConstants[26] = 0.34f;
    cameraConstants[27] = 0.0f;
    memcpy(m_frameCameraMapped[m_frameIndex], cameraConstants, sizeof(cameraConstants));

    const DX12Material defaultMaterial = {};
    const DX12Material& activeMaterial = material ? *material : defaultMaterial;
    UINT albedoDescriptor = 0, normalDescriptor = 0, ormDescriptor = 0;
    const uint32_t normalId = activeMaterial.normalTextureId ? activeMaterial.normalTextureId : FallbackNormalTextureId;
    const uint32_t ormId = activeMaterial.ormTextureId ? activeMaterial.ormTextureId : FallbackOrmTextureId;
    if(!ensureTextureUploaded(0, albedoDescriptor) ||
       !ensureTextureUploaded(textureId, albedoDescriptor) ||
       !ensureTextureUploaded(normalId, normalDescriptor) ||
       !ensureTextureUploaded(ormId, ormDescriptor)) return false;
    auto texture = m_textures.find(textureId);
    if(texture == m_textures.end()) texture = m_textures.find(0);
    const UINT samplerIndex = texture != m_textures.end()
        ? ((texture->second.clamp ? 3u : 0u) + (texture->second.mipmap ? m_textureFilterMode : 0u)) : 2u;

    const float materialConstants[8] = {
        activeMaterial.baseColor[0], activeMaterial.baseColor[1],
        activeMaterial.baseColor[2], activeMaterial.baseColor[3],
        activeMaterial.roughness, activeMaterial.metallic,
        activeMaterial.ambientOcclusion, static_cast<float>(samplerIndex)
    };

    D3D12_VERTEX_BUFFER_VIEW vbv = {};
    vbv.BufferLocation = m_frameVertexBuffers[m_frameIndex]->GetGPUVirtualAddress() + m_currentVertexBaseOffset;
    vbv.SizeInBytes = static_cast<UINT>(vertexBytes);
    vbv.StrideInBytes = sizeof(DX12Vertex);

    D3D12_INDEX_BUFFER_VIEW ibv = {};
    ibv.BufferLocation = m_frameIndexBuffers[m_frameIndex]->GetGPUVirtualAddress() + m_frameIndexOffset;
    ibv.SizeInBytes = static_cast<UINT>(indexBytes);
    ibv.Format = DXGI_FORMAT_R32_UINT;

    D3D12_GPU_DESCRIPTOR_HANDLE textureHandle = m_shaderVisibleHeap->GetGPUDescriptorHandleForHeapStart();
    textureHandle.ptr += static_cast<UINT64>(albedoDescriptor) * m_shaderVisibleDescriptorSize;
    D3D12_GPU_DESCRIPTOR_HANDLE normalHandle = m_shaderVisibleHeap->GetGPUDescriptorHandleForHeapStart();
    normalHandle.ptr += static_cast<UINT64>(normalDescriptor) * m_shaderVisibleDescriptorSize;
    D3D12_GPU_DESCRIPTOR_HANDLE ormHandle = m_shaderVisibleHeap->GetGPUDescriptorHandleForHeapStart();
    ormHandle.ptr += static_cast<UINT64>(ormDescriptor) * m_shaderVisibleDescriptorSize;
    m_commandList->SetGraphicsRootSignature(m_rootSignature.Get());
    m_commandList->SetPipelineState(m_pipelineState.Get());
    m_commandList->SetGraphicsRootConstantBufferView(0,
        m_frameCameraBuffers[m_frameIndex]->GetGPUVirtualAddress());
    m_commandList->SetGraphicsRootDescriptorTable(1, textureHandle);
    m_commandList->SetGraphicsRootDescriptorTable(2, normalHandle);
    m_commandList->SetGraphicsRootDescriptorTable(3, ormHandle);
    m_commandList->SetGraphicsRoot32BitConstants(4, 8, materialConstants, 0);
    m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_commandList->IASetVertexBuffers(0, 1, &vbv);
    m_commandList->IASetIndexBuffer(&ibv);
    m_commandList->DrawIndexedInstanced(indexCount, 1, 0, 0, 0);
    m_frameIndexOffset += indexBytes;
    return true;
}

bool DX12Renderer::drawTestTriangle()
{
    if(!m_initialized || !m_frameOpen || !m_pipelineState || !m_rootSignature) return false;
    float identity[16] = {};
    identity[0] = identity[5] = identity[10] = identity[15] = 1.0f;
    memcpy(m_frameCameraMapped[m_frameIndex], identity, sizeof(identity));
    UINT fallbackDescriptor = 0, normalDescriptor = 0, ormDescriptor = 0;
    if(!ensureTextureUploaded(0, fallbackDescriptor) ||
       !ensureTextureUploaded(FallbackNormalTextureId, normalDescriptor) ||
       !ensureTextureUploaded(FallbackOrmTextureId, ormDescriptor)) return false;
    D3D12_GPU_DESCRIPTOR_HANDLE fallbackHandle = m_shaderVisibleHeap->GetGPUDescriptorHandleForHeapStart();
    fallbackHandle.ptr += static_cast<UINT64>(fallbackDescriptor) * m_shaderVisibleDescriptorSize;
    D3D12_GPU_DESCRIPTOR_HANDLE normalHandle = m_shaderVisibleHeap->GetGPUDescriptorHandleForHeapStart();
    normalHandle.ptr += static_cast<UINT64>(normalDescriptor) * m_shaderVisibleDescriptorSize;
    D3D12_GPU_DESCRIPTOR_HANDLE ormHandle = m_shaderVisibleHeap->GetGPUDescriptorHandleForHeapStart();
    ormHandle.ptr += static_cast<UINT64>(ormDescriptor) * m_shaderVisibleDescriptorSize;
    m_commandList->SetGraphicsRootSignature(m_rootSignature.Get());
    m_commandList->SetPipelineState(m_pipelineState.Get());
    m_commandList->SetGraphicsRootConstantBufferView(0,
        m_frameCameraBuffers[m_frameIndex]->GetGPUVirtualAddress());
    m_commandList->SetGraphicsRootDescriptorTable(1, fallbackHandle);
    m_commandList->SetGraphicsRootDescriptorTable(2, normalHandle);
    m_commandList->SetGraphicsRootDescriptorTable(3, ormHandle);
    const float materialConstants[8] = { 1.0f, 1.0f, 1.0f, 1.0f, 0.8f, 0.0f, 1.0f, 0.0f };
    m_commandList->SetGraphicsRoot32BitConstants(4, 8, materialConstants, 0);
    m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_commandList->IASetVertexBuffers(0, 1, &m_vertexBufferView);
    m_commandList->IASetIndexBuffer(&m_indexBufferView);
    m_commandList->DrawIndexedInstanced(3, 1, 0, 0, 0);
    return true;
}

bool DX12Renderer::resize(uint32_t width, uint32_t height)
{
    if(!m_initialized || m_frameOpen || !width || !height) return false;
    if(width == m_width && height == m_height) return true;

    waitForGpu();
    for(auto& target : m_renderTargets) target.Reset();
    m_depthStencil.Reset();

    HRESULT hr = m_swapChain->ResizeBuffers(FrameCount, width, height, DXGI_FORMAT_UNKNOWN, 0);
    if(FAILED(hr)) { setError("Swap-chain ResizeBuffers failed"); return false; }

    m_width = width;
    m_height = height;
    if(!createRenderTargets() || !createDepthStencil()) return false;
    m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();
    return true;
}

bool DX12Renderer::beginFrame(float red, float green, float blue, float alpha)
{
    if(!m_initialized || m_frameOpen) return false;

    HRESULT hr = m_commandAllocators[m_frameIndex]->Reset();
    if(FAILED(hr)) { setError("Command allocator Reset failed"); return false; }
    m_textureUploadResources[m_frameIndex].clear();
    hr = m_commandList->Reset(m_commandAllocators[m_frameIndex].Get(), nullptr);
    if(FAILED(hr)) { setError("Command list Reset failed"); return false; }

    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = m_renderTargets[m_frameIndex].Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    m_commandList->ResourceBarrier(1, &barrier);

    D3D12_CPU_DESCRIPTOR_HANDLE rtv = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += static_cast<SIZE_T>(m_frameIndex) * m_rtvDescriptorSize;
    D3D12_CPU_DESCRIPTOR_HANDLE dsv = m_dsvHeap->GetCPUDescriptorHandleForHeapStart();

    D3D12_VIEWPORT viewport = {};
    viewport.TopLeftX = 0.0f;
    viewport.TopLeftY = 0.0f;
    viewport.Width = static_cast<float>(m_width);
    viewport.Height = static_cast<float>(m_height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    D3D12_RECT scissor = { 0, 0, static_cast<LONG>(m_width), static_cast<LONG>(m_height) };
    m_commandList->RSSetViewports(1, &viewport);
    m_commandList->RSSetScissorRects(1, &scissor);
    ID3D12DescriptorHeap* descriptorHeaps[] = { m_shaderVisibleHeap.Get() };
    m_commandList->SetDescriptorHeaps(1, descriptorHeaps);
    m_commandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);

    const float clearColor[] = { red, green, blue, alpha };
    m_commandList->ClearRenderTargetView(rtv, clearColor, 0, nullptr);
    m_commandList->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    m_frameVertexOffset = 0;
    m_frameIndexOffset = 0;
    m_currentVertexBaseOffset = 0;
    m_hasFrameVertices = false;
    m_frameOpen = true;
    return true;
}

bool DX12Renderer::endFrame(bool vsync)
{
    if(!m_initialized || !m_frameOpen) return false;

    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = m_renderTargets[m_frameIndex].Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    m_commandList->ResourceBarrier(1, &barrier);

    HRESULT hr = m_commandList->Close();
    if(FAILED(hr)) { setError("Command list Close failed"); m_frameOpen = false; return false; }

    ID3D12CommandList* lists[] = { m_commandList.Get() };
    m_commandQueue->ExecuteCommandLists(1, lists);
    hr = m_swapChain->Present(vsync ? 1 : 0, 0);
    m_frameOpen = false;
    if(FAILED(hr)) { setError("Present failed"); return false; }
    return moveToNextFrame();
}

bool DX12Renderer::moveToNextFrame()
{
    const UINT64 value = m_nextFenceValue++;
    HRESULT hr = m_commandQueue->Signal(m_fence.Get(), value);
    if(FAILED(hr)) { setError("Fence Signal failed"); return false; }
    m_fenceValues[m_frameIndex] = value;

    m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();
    if(m_fence->GetCompletedValue() < m_fenceValues[m_frameIndex])
    {
        hr = m_fence->SetEventOnCompletion(m_fenceValues[m_frameIndex], m_fenceEvent);
        if(FAILED(hr)) { setError("Fence wait setup failed"); return false; }
        WaitForSingleObject(m_fenceEvent, INFINITE);
    }
    return true;
}

void DX12Renderer::waitForGpu()
{
    if(!m_commandQueue || !m_fence || !m_fenceEvent) return;
    const UINT64 value = m_nextFenceValue++;
    if(SUCCEEDED(m_commandQueue->Signal(m_fence.Get(), value)) &&
       SUCCEEDED(m_fence->SetEventOnCompletion(value, m_fenceEvent)))
        WaitForSingleObject(m_fenceEvent, INFINITE);
}

void DX12Renderer::shutdown()
{
    if(m_commandQueue) waitForGpu();
    if(m_fenceEvent) { CloseHandle(m_fenceEvent); m_fenceEvent = nullptr; }

    for(auto& target : m_renderTargets) target.Reset();
    for(auto& allocator : m_commandAllocators) allocator.Reset();
    m_depthStencil.Reset();
    m_uploadResources.clear();
    for(auto& uploads : m_textureUploadResources) uploads.clear();
    m_textures.clear();
    m_nextTextureDescriptor = 0;
    m_frameVertexOffset = m_frameIndexOffset = m_currentVertexBaseOffset = 0;
    m_hasFrameVertices = false;
    for(UINT i = 0; i < FrameCount; ++i)
    {
        if(m_frameVertexBuffers[i] && m_frameVertexMapped[i]) m_frameVertexBuffers[i]->Unmap(0, nullptr);
        if(m_frameIndexBuffers[i] && m_frameIndexMapped[i]) m_frameIndexBuffers[i]->Unmap(0, nullptr);
        if(m_frameCameraBuffers[i] && m_frameCameraMapped[i]) m_frameCameraBuffers[i]->Unmap(0, nullptr);
        m_frameVertexMapped[i] = m_frameIndexMapped[i] = m_frameCameraMapped[i] = nullptr;
        m_frameVertexBuffers[i].Reset();
        m_frameIndexBuffers[i].Reset();
        m_frameCameraBuffers[i].Reset();
    }
    m_indexBuffer.Reset();
    m_vertexBuffer.Reset();
    m_pipelineState.Reset();
    m_rootSignature.Reset();
    m_commandList.Reset();
    m_shaderVisibleHeap.Reset();
    m_dsvHeap.Reset();
    m_rtvHeap.Reset();
    m_swapChain.Reset();
    m_fence.Reset();
    m_commandQueue.Reset();
    m_device.Reset();
    m_factory.Reset();

    m_initialized = false;
    m_frameOpen = false;
    m_frameIndex = 0;
    m_width = 0;
    m_height = 0;
    m_fenceValues[0] = m_fenceValues[1] = 0;
    m_nextFenceValue = 1;
    m_rtvDescriptorSize = 0;
    m_dsvDescriptorSize = 0;
    m_shaderVisibleDescriptorSize = 0;
}
#endif
