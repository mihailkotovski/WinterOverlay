#include "renderer.h"
#include "shaders.h"

#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

using Microsoft::WRL::ComPtr;

namespace {

struct alignas(16) FrameCBData {
    float screenW;
    float screenH;
    float time;
    float opacity;

    float dpiScale;
    float frostHeight;
    float garlandEnabled;
    float monitorSeed;

    float snowStyle;
    float snowShape;
    float blurDirX;
    float blurDirY;

    float cornerFrost;
    float hasMeltMap;
    float weatherGust;
    float cornerWide;
};
static_assert(sizeof(FrameCBData) == 64, "FrameCBData must be 64 bytes");

std::wstring NarrowToWide(const char* str, size_t len) {
    if (!str || len == 0) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, str, static_cast<int>(len), nullptr, 0);
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str, static_cast<int>(len), out.data(), needed);
    return out;
}

}

bool OverlayRenderer::Initialize(std::wstring& outError) {
    Shutdown();
    if (!CreateDeviceAndComposition(outError)) {
        Shutdown();
        return false;
    }
    if (!CreatePipelines(outError)) {
        Shutdown();
        return false;
    }
    return true;
}

void OverlayRenderer::Shutdown() {
    m_snowBuf = {};
    m_snowCapBuf = {};
    m_debrisBuf = {};
    m_icicleBuf = {};
    m_dropBuf = {};
    m_wireBuf = {};
    m_bulbBuf = {};
    m_clickParticleBuf = {};
    m_frostMeltSrv.Reset();
    m_frostMeltTex.Reset();
    m_frostPatternSrv.Reset();

    m_vsSnow.Reset();
    m_psSnow.Reset();
    m_vsSnowCap.Reset();
    m_psSnowCap.Reset();
    m_vsDebris.Reset();
    m_psDebris.Reset();
    m_vsFrost.Reset();
    m_psFrost.Reset();
    m_vsCornerFrost.Reset();
    m_psCornerFrost.Reset();
    m_vsIcicle.Reset();
    m_psIcicle.Reset();
    m_vsDrop.Reset();
    m_psDrop.Reset();
    m_vsWire.Reset();
    m_psWire.Reset();
    m_vsBulbGlow.Reset();
    m_psBulbGlow.Reset();
    m_vsBulbBody.Reset();
    m_psBulbBody.Reset();
    m_vsClickParticle.Reset();
    m_psClickParticle.Reset();

    m_frameCB.Reset();
    m_linearClamp.Reset();
    m_rasterizer.Reset();
    m_premulBlend.Reset();
    m_dcompDevice.Reset();
    m_dxgiFactory.Reset();
    m_context.Reset();
    m_device.Reset();
}

bool OverlayRenderer::CreateDeviceAndComposition(std::wstring& outError) {
    UINT createFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#if defined(_DEBUG)
#endif

    const D3D_FEATURE_LEVEL featureLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0
    };

    HRESULT hr = D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        createFlags,
        featureLevels,
        _countof(featureLevels),
        D3D11_SDK_VERSION,
        &m_device,
        nullptr,
        &m_context
    );

    if (FAILED(hr)) {
        hr = D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_WARP,
            nullptr,
            createFlags,
            featureLevels,
            _countof(featureLevels),
            D3D11_SDK_VERSION,
            &m_device,
            nullptr,
            &m_context
        );
    }

    if (FAILED(hr)) {
        outError = L"Не удалось инициализировать Direct3D 11.";
        return false;
    }

    ComPtr<IDXGIDevice> dxgiDevice;
    hr = m_device.As(&dxgiDevice);
    if (FAILED(hr)) {
        outError = L"Не удалось получить IDXGIDevice.";
        return false;
    }

    ComPtr<IDXGIAdapter> adapter;
    hr = dxgiDevice->GetAdapter(&adapter);
    if (FAILED(hr)) {
        outError = L"Не удалось получить IDXGIAdapter.";
        return false;
    }

    hr = adapter->GetParent(IID_PPV_ARGS(&m_dxgiFactory));
    if (FAILED(hr)) {
        outError = L"Не удалось получить IDXGIFactory2.";
        return false;
    }

    hr = DCompositionCreateDevice(dxgiDevice.Get(), IID_PPV_ARGS(&m_dcompDevice));
    if (FAILED(hr)) {
        outError = L"Не удалось создать DirectComposition устройство (требуется Windows 10/11).";
        return false;
    }

    D3D11_BLEND_DESC blendDesc{};
    blendDesc.RenderTarget[0].BlendEnable = TRUE;
    blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;

    hr = m_device->CreateBlendState(&blendDesc, &m_premulBlend);
    if (FAILED(hr)) {
        outError = L"Не удалось создать BlendState.";
        return false;
    }

    D3D11_RASTERIZER_DESC rastDesc{};
    rastDesc.FillMode = D3D11_FILL_SOLID;
    rastDesc.CullMode = D3D11_CULL_NONE;
    rastDesc.DepthClipEnable = FALSE;
    hr = m_device->CreateRasterizerState(&rastDesc, &m_rasterizer);
    if (FAILED(hr)) {
        outError = L"Не удалось создать RasterizerState.";
        return false;
    }

    D3D11_SAMPLER_DESC sampDesc{};
    sampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sampDesc.MaxLOD = D3D11_FLOAT32_MAX;
    hr = m_device->CreateSamplerState(&sampDesc, &m_linearClamp);
    if (FAILED(hr)) {
        outError = L"Не удалось создать SamplerState.";
        return false;
    }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(FrameCBData);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    hr = m_device->CreateBuffer(&cbDesc, nullptr, &m_frameCB);
    if (FAILED(hr)) {
        outError = L"Не удалось создать ConstantBuffer.";
        return false;
    }

    return true;
}

bool OverlayRenderer::CompileShader(const char* entry, const char* target, ComPtr<ID3DBlob>& blob, std::wstring& outError) {
    static const std::string hlslSource = Shaders::GetOverlayHLSL();
    ComPtr<ID3DBlob> errBlob;
    UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;

    HRESULT hr = D3DCompile(
        hlslSource.data(),
        hlslSource.size(),
        "overlay.hlsl",
        nullptr,
        nullptr,
        entry,
        target,
        flags,
        0,
        &blob,
        &errBlob
    );

    if (FAILED(hr)) {
        outError = L"Ошибка компиляции шейдера ";
        outError += NarrowToWide(entry, std::strlen(entry));
        if (errBlob && errBlob->GetBufferPointer()) {
            outError += L":\n";
            outError += NarrowToWide(
                static_cast<const char*>(errBlob->GetBufferPointer()),
                errBlob->GetBufferSize()
            );
        }
        return false;
    }
    return true;
}

bool OverlayRenderer::CreatePipelines(std::wstring& outError) {
    auto loadVS = [&](const char* entry, ComPtr<ID3D11VertexShader>& outVS) -> bool {
        ComPtr<ID3DBlob> blob;
        if (!CompileShader(entry, "vs_5_0", blob, outError)) return false;
        return SUCCEEDED(m_device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &outVS));
    };

    auto loadPS = [&](const char* entry, ComPtr<ID3D11PixelShader>& outPS) -> bool {
        ComPtr<ID3DBlob> blob;
        if (!CompileShader(entry, "ps_5_0", blob, outError)) return false;
        return SUCCEEDED(m_device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &outPS));
    };

    if (!loadVS("VS_Snow", m_vsSnow) || !loadPS("PS_Snow", m_psSnow)) return false;
    if (!loadVS("VS_SnowCap", m_vsSnowCap) || !loadPS("PS_SnowCap", m_psSnowCap)) return false;
    if (!loadVS("VS_Debris", m_vsDebris) || !loadPS("PS_Debris", m_psDebris)) return false;
    if (!loadVS("VS_Frost", m_vsFrost) || !loadPS("PS_Frost", m_psFrost)) return false;
    if (!loadVS("VS_CornerFrost", m_vsCornerFrost) || !loadPS("PS_CornerFrost", m_psCornerFrost)) return false;
    if (!CreateFrostPattern()) {
        outError = L"Не удалось создать текстуру инея.";
        return false;
    }
    if (!loadVS("VS_Icicle", m_vsIcicle) || !loadPS("PS_Icicle", m_psIcicle)) return false;
    if (!loadVS("VS_Drop", m_vsDrop) || !loadPS("PS_Drop", m_psDrop)) return false;
    if (!loadVS("VS_Wire", m_vsWire) || !loadPS("PS_Wire", m_psWire)) return false;
    if (!loadVS("VS_BulbGlow", m_vsBulbGlow) || !loadPS("PS_BulbGlow", m_psBulbGlow)) return false;
    if (!loadVS("VS_BulbBody", m_vsBulbBody) || !loadPS("PS_BulbBody", m_psBulbBody)) return false;
    if (!loadVS("VS_ClickParticle", m_vsClickParticle) || !loadPS("PS_ClickParticle", m_psClickParticle)) return false;

    return true;
}

std::unique_ptr<MonitorRenderTarget> OverlayRenderer::CreateTargetForWindow(HWND hwnd, int width, int height) {
    if (!m_dxgiFactory || !m_dcompDevice || !m_device || !hwnd || width <= 0 || height <= 0) {
        return nullptr;
    }

    auto target = std::make_unique<MonitorRenderTarget>();
    target->hwnd = hwnd;
    target->width = width;
    target->height = height;

    DXGI_SWAP_CHAIN_DESC1 scDesc{};
    scDesc.Width = static_cast<UINT>(width);
    scDesc.Height = static_cast<UINT>(height);
    scDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scDesc.Stereo = FALSE;
    scDesc.SampleDesc.Count = 1;
    scDesc.SampleDesc.Quality = 0;
    scDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scDesc.BufferCount = 2;
    scDesc.Scaling = DXGI_SCALING_STRETCH;
    scDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    scDesc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    scDesc.Flags = 0;

    HRESULT hr = m_dxgiFactory->CreateSwapChainForComposition(
        m_device.Get(),
        &scDesc,
        nullptr,
        &target->swapChain
    );
    if (FAILED(hr)) {
        return nullptr;
    }

    ComPtr<ID3D11Texture2D> backBuffer;
    hr = target->swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(hr)) {
        return nullptr;
    }

    hr = m_device->CreateRenderTargetView(backBuffer.Get(), nullptr, &target->rtv);
    if (FAILED(hr)) {
        return nullptr;
    }

    hr = m_dcompDevice->CreateTargetForHwnd(hwnd, TRUE, &target->dcompTarget);
    if (FAILED(hr)) {
        return nullptr;
    }

    hr = m_dcompDevice->CreateVisual(&target->dcompVisual);
    if (FAILED(hr)) {
        return nullptr;
    }

    hr = target->dcompVisual->SetContent(target->swapChain.Get());
    if (FAILED(hr)) {
        return nullptr;
    }

    hr = target->dcompTarget->SetRoot(target->dcompVisual.Get());
    if (FAILED(hr)) {
        return nullptr;
    }

    return target;
}

void OverlayRenderer::DestroyTarget(MonitorRenderTarget& target) {
    if (target.dcompTarget) {
        target.dcompTarget->SetRoot(nullptr);
    }
    if (target.dcompVisual) {
        target.dcompVisual->SetContent(nullptr);
    }
    target.dcompVisual.Reset();
    target.dcompTarget.Reset();
    target.rtv.Reset();
    target.swapChain.Reset();
    target.hwnd = nullptr;
}

template <typename T>
bool OverlayRenderer::UploadBuffer(DynamicStructuredBuffer& dst, const std::vector<T>& items) {
    if (items.empty()) {
        return true;
    }

    const uint32_t count = static_cast<uint32_t>(items.size());
    const uint32_t stride = static_cast<uint32_t>(sizeof(T));

    if (!dst.buffer || dst.capacity < count || dst.stride != stride) {
        dst.srv.Reset();
        dst.buffer.Reset();

        uint32_t newCap = std::max(count, dst.capacity * 2u);
        newCap = std::max(newCap, 64u);

        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = newCap * stride;
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        bd.StructureByteStride = stride;

        if (FAILED(m_device->CreateBuffer(&bd, nullptr, &dst.buffer))) {
            return false;
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
        srvd.Format = DXGI_FORMAT_UNKNOWN;
        srvd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        srvd.Buffer.FirstElement = 0;
        srvd.Buffer.NumElements = newCap;

        if (FAILED(m_device->CreateShaderResourceView(dst.buffer.Get(), &srvd, &dst.srv))) {
            dst.buffer.Reset();
            return false;
        }

        dst.capacity = newCap;
        dst.stride = stride;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(m_context->Map(dst.buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return false;
    }
    std::memcpy(mapped.pData, items.data(), static_cast<size_t>(count) * stride);
    m_context->Unmap(dst.buffer.Get(), 0);
    return true;
}

bool OverlayRenderer::UploadFrostMeltAtlas(const float* data) {
    if (!data || !m_device || !m_context) {
        return false;
    }

    if (!m_frostMeltTex || !m_frostMeltSrv) {
        m_frostMeltSrv.Reset();
        m_frostMeltTex.Reset();

        D3D11_TEXTURE2D_DESC td{};
        td.Width = static_cast<UINT>(kCornerMeltAtlasW);
        td.Height = static_cast<UINT>(kCornerMeltAtlasH);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R32_FLOAT;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DYNAMIC;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

        if (FAILED(m_device->CreateTexture2D(&td, nullptr, &m_frostMeltTex))) {
            return false;
        }
        if (FAILED(m_device->CreateShaderResourceView(m_frostMeltTex.Get(), nullptr, &m_frostMeltSrv))) {
            m_frostMeltTex.Reset();
            return false;
        }
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(m_context->Map(m_frostMeltTex.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return false;
    }

    auto* dstBytes = static_cast<uint8_t*>(mapped.pData);
    const size_t rowBytes = static_cast<size_t>(kCornerMeltAtlasW) * sizeof(float);
    for (int y = 0; y < kCornerMeltAtlasH; ++y) {
        std::memcpy(
            dstBytes + static_cast<size_t>(y) * mapped.RowPitch,
            data + static_cast<size_t>(y) * kCornerMeltAtlasW,
            rowBytes
        );
    }
    m_context->Unmap(m_frostMeltTex.Get(), 0);
    return true;
}

void OverlayRenderer::UpdateFrameCB(
    const RenderData& data,
    const AppConfig& cfg
) {
    D3D11_MAPPED_SUBRESOURCE cbMap{};
    if (SUCCEEDED(m_context->Map(m_frameCB.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &cbMap))) {
        auto* cb = static_cast<FrameCBData*>(cbMap.pData);
        cb->screenW = data.width;
        cb->screenH = data.height;
        cb->time = data.time;
        cb->opacity = cfg.opacity;
        cb->dpiScale = data.dpiScale;
        cb->frostHeight = data.frostHeight;
        cb->garlandEnabled = cfg.showGarland ? 1.0f : 0.0f;
        cb->monitorSeed = data.monitorSeed;
        cb->snowStyle = static_cast<float>(static_cast<int>(cfg.snowStyle));
        cb->snowShape = static_cast<float>(static_cast<int>(cfg.snowShape));
        cb->blurDirX = 0.0f;
        cb->blurDirY = 0.0f;
        cb->cornerFrost = cfg.showCornerFrost ? data.cornerFrostGrowth : 0.0f;
        cb->hasMeltMap = data.cornerMeltAtlas ? 1.0f : 0.0f;
        cb->weatherGust = data.weatherGust;
        cb->cornerWide = data.cornerFrostWide ? 1.0f : 0.0f;
        m_context->Unmap(m_frameCB.Get(), 0);
    }
}

void OverlayRenderer::RenderSnowDirect(const std::vector<SnowInstance>& items) {
    if (items.empty()) return;
    if (!UploadBuffer(m_snowBuf, items)) return;

    ID3D11ShaderResourceView* nullSRV[1] = { nullptr };
    ID3D11ShaderResourceView* srv = m_snowBuf.srv.Get();
    m_context->VSSetShader(m_vsSnow.Get(), nullptr, 0);
    m_context->PSSetShader(m_psSnow.Get(), nullptr, 0);
    m_context->VSSetShaderResources(0, 1, &srv);
    m_context->DrawInstanced(6, static_cast<UINT>(items.size()), 0, 0);
    m_context->VSSetShaderResources(0, 1, nullSRV);
}

void OverlayRenderer::RenderSceneToRTV(
    ID3D11RenderTargetView* rtv,
    int width,
    int height,
    const RenderData& data,
    const AppConfig& cfg
) {
    const float clearColor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    m_context->OMSetRenderTargets(1, &rtv, nullptr);
    m_context->ClearRenderTargetView(rtv, clearColor);

    D3D11_VIEWPORT vp{};
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = static_cast<float>(width);
    vp.Height = static_cast<float>(height);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    m_context->RSSetViewports(1, &vp);
    m_context->RSSetState(m_rasterizer.Get());

    const float blendFactor[4] = { 0, 0, 0, 0 };
    m_context->OMSetBlendState(m_premulBlend.Get(), blendFactor, 0xFFFFFFFF);
    m_context->IASetInputLayout(nullptr);
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    UpdateFrameCB(data, cfg);

    ID3D11Buffer* cbs[1] = { m_frameCB.Get() };
    m_context->VSSetConstantBuffers(0, 1, cbs);
    m_context->PSSetConstantBuffers(0, 1, cbs);

    ID3D11ShaderResourceView* nullSRV[1] = { nullptr };

    if (cfg.showSnow && data.snowBlurBack && !data.snowBlurBack->empty()) {
        RenderSnowDirect(*data.snowBlurBack);
    }

    if (cfg.showSnow && data.snow && !data.snow->empty()) {
        RenderSnowDirect(*data.snow);
    }

    // Let the snow overhang cover the roots of the icicles.
    if (cfg.showIcicles && data.icicles && !data.icicles->empty()) {
        if (UploadBuffer(m_icicleBuf, *data.icicles)) {
            ID3D11ShaderResourceView* srv = m_icicleBuf.srv.Get();
            m_context->VSSetShader(m_vsIcicle.Get(), nullptr, 0);
            m_context->PSSetShader(m_psIcicle.Get(), nullptr, 0);
            m_context->VSSetShaderResources(0, 1, &srv);
            m_context->DrawInstanced(6, static_cast<UINT>(data.icicles->size()), 0, 0);
            m_context->VSSetShaderResources(0, 1, nullSRV);
        }
    }

    if ((cfg.showWindowSnow || cfg.showUiElementSnow) && data.snowCaps && !data.snowCaps->empty()) {
        if (UploadBuffer(m_snowCapBuf, *data.snowCaps)) {
            ID3D11ShaderResourceView* srv = m_snowCapBuf.srv.Get();
            m_context->VSSetShader(m_vsSnowCap.Get(), nullptr, 0);
            m_context->PSSetShader(m_psSnowCap.Get(), nullptr, 0);
            m_context->VSSetShaderResources(0, 1, &srv);
            m_context->DrawInstanced(6, static_cast<UINT>(data.snowCaps->size()), 0, 0);
            m_context->VSSetShaderResources(0, 1, nullSRV);
        }
    }

    if (data.debris && !data.debris->empty()) {
        if (UploadBuffer(m_debrisBuf, *data.debris)) {
            ID3D11ShaderResourceView* srv = m_debrisBuf.srv.Get();
            m_context->VSSetShader(m_vsDebris.Get(), nullptr, 0);
            m_context->PSSetShader(m_psDebris.Get(), nullptr, 0);
            m_context->VSSetShaderResources(0, 1, &srv);
            m_context->DrawInstanced(6, static_cast<UINT>(data.debris->size()), 0, 0);
            m_context->VSSetShaderResources(0, 1, nullSRV);
        }
    }

    if (cfg.showSnow && data.snowBlurFront && !data.snowBlurFront->empty()) {
        RenderSnowDirect(*data.snowBlurFront);
    }

    if (cfg.showCornerFrost && data.cornerFrostGrowth > 0.005f && m_vsCornerFrost && m_psCornerFrost) {
        ID3D11ShaderResourceView* frostViews[2] = { nullptr, m_frostPatternSrv.Get() };
        if (data.cornerMeltAtlas && UploadFrostMeltAtlas(data.cornerMeltAtlas)) {
            frostViews[0] = m_frostMeltSrv.Get();
        }
        ID3D11SamplerState* samp[1] = { m_linearClamp.Get() };
        m_context->VSSetShader(m_vsCornerFrost.Get(), nullptr, 0);
        m_context->PSSetShader(m_psCornerFrost.Get(), nullptr, 0);
        m_context->PSSetShaderResources(0, 2, frostViews);
        m_context->PSSetSamplers(0, 1, samp);
        m_context->Draw(24, 0);
        frostViews[0] = frostViews[1] = nullptr;
        m_context->PSSetShaderResources(0, 2, frostViews);
    }

    if (cfg.showIcicles) {
        m_context->VSSetShader(m_vsFrost.Get(), nullptr, 0);
        m_context->PSSetShader(m_psFrost.Get(), nullptr, 0);
        m_context->Draw(6, 0);

        if (data.drops && !data.drops->empty()) {
            if (UploadBuffer(m_dropBuf, *data.drops)) {
                ID3D11ShaderResourceView* srv = m_dropBuf.srv.Get();
                m_context->VSSetShader(m_vsDrop.Get(), nullptr, 0);
                m_context->PSSetShader(m_psDrop.Get(), nullptr, 0);
                m_context->VSSetShaderResources(0, 1, &srv);
                m_context->DrawInstanced(6, static_cast<UINT>(data.drops->size()), 0, 0);
                m_context->VSSetShaderResources(0, 1, nullSRV);
            }
        }
    }

    if (cfg.showGarland) {
        const bool hasBulbs = data.bulbs && !data.bulbs->empty();
        bool bulbsUploaded = false;
        if (hasBulbs) {
            bulbsUploaded = UploadBuffer(m_bulbBuf, *data.bulbs);
        }

        if (hasBulbs && bulbsUploaded) {
            ID3D11ShaderResourceView* srv = m_bulbBuf.srv.Get();
            m_context->VSSetShader(m_vsBulbGlow.Get(), nullptr, 0);
            m_context->PSSetShader(m_psBulbGlow.Get(), nullptr, 0);
            m_context->VSSetShaderResources(0, 1, &srv);
            m_context->DrawInstanced(6, static_cast<UINT>(data.bulbs->size()), 0, 0);
            m_context->VSSetShaderResources(0, 1, nullSRV);
        }

        if (data.wire && data.wire->size() >= 2) {
            if (UploadBuffer(m_wireBuf, *data.wire)) {
                ID3D11ShaderResourceView* srv = m_wireBuf.srv.Get();
                m_context->VSSetShader(m_vsWire.Get(), nullptr, 0);
                m_context->PSSetShader(m_psWire.Get(), nullptr, 0);
                m_context->VSSetShaderResources(0, 1, &srv);
                m_context->DrawInstanced(6, static_cast<UINT>(data.wire->size() - 1), 0, 0);
                m_context->VSSetShaderResources(0, 1, nullSRV);
            }
        }

        if (hasBulbs && bulbsUploaded) {
            ID3D11ShaderResourceView* srv = m_bulbBuf.srv.Get();
            m_context->VSSetShader(m_vsBulbBody.Get(), nullptr, 0);
            m_context->PSSetShader(m_psBulbBody.Get(), nullptr, 0);
            m_context->VSSetShaderResources(0, 1, &srv);
            m_context->DrawInstanced(6, static_cast<UINT>(data.bulbs->size()), 0, 0);
            m_context->VSSetShaderResources(0, 1, nullSRV);
        }
    }

    if (cfg.showClickEffects && data.clickParticles && !data.clickParticles->empty() &&
        m_vsClickParticle && m_psClickParticle) {
        if (UploadBuffer(m_clickParticleBuf, *data.clickParticles)) {
            ID3D11ShaderResourceView* srv = m_clickParticleBuf.srv.Get();
            m_context->VSSetShader(m_vsClickParticle.Get(), nullptr, 0);
            m_context->PSSetShader(m_psClickParticle.Get(), nullptr, 0);
            m_context->VSSetShaderResources(0, 1, &srv);
            m_context->DrawInstanced(6, static_cast<UINT>(data.clickParticles->size()), 0, 0);
            m_context->VSSetShaderResources(0, 1, nullSRV);
        }
    }

    ID3D11RenderTargetView* nullRTV = nullptr;
    m_context->OMSetRenderTargets(1, &nullRTV, nullptr);
}

bool OverlayRenderer::RenderMonitor(MonitorRenderTarget& target, const RenderData& data, const AppConfig& cfg) {
    if (!m_context || !target.swapChain || !target.rtv) {
        return true;
    }

    RenderSceneToRTV(target.rtv.Get(), target.width, target.height, data, cfg);

    HRESULT hr = target.swapChain->Present(0, 0);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        return false;
    }
    return true;
}

bool OverlayRenderer::RenderPreviewBmp(int width, int height, const RenderData& data, const AppConfig& cfg, const std::wstring& bmpPath) {
    if (!m_device || !m_context || width <= 0 || height <= 0) return false;

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(width);
    td.Height = static_cast<UINT>(height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;

    ComPtr<ID3D11Texture2D> tex;
    if (FAILED(m_device->CreateTexture2D(&td, nullptr, &tex))) return false;

    ComPtr<ID3D11RenderTargetView> rtv;
    if (FAILED(m_device->CreateRenderTargetView(tex.Get(), nullptr, &rtv))) return false;

    RenderSceneToRTV(rtv.Get(), width, height, data, cfg);

    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(m_device->CreateTexture2D(&td, nullptr, &staging))) return false;

    m_context->CopyResource(staging.Get(), tex.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(m_context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;

    const uint32_t rowStride = (static_cast<uint32_t>(width) * 3u + 3u) & ~3u;
    const uint32_t imgSize = rowStride * static_cast<uint32_t>(height);

    BITMAPFILEHEADER bfh{};
    bfh.bfType = 0x4D42;
    bfh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    bfh.bfSize = bfh.bfOffBits + imgSize;

    BITMAPINFOHEADER bih{};
    bih.biSize = sizeof(BITMAPINFOHEADER);
    bih.biWidth = width;
    bih.biHeight = -height;
    bih.biPlanes = 1;
    bih.biBitCount = 24;
    bih.biCompression = BI_RGB;
    bih.biSizeImage = imgSize;

    std::vector<uint8_t> out(imgSize, 0);
    const auto* srcBytes = static_cast<const uint8_t*>(mapped.pData);

    for (int y = 0; y < height; ++y) {
        const uint8_t* srcRow = srcBytes + static_cast<size_t>(y) * mapped.RowPitch;
        uint8_t* dstRow = out.data() + static_cast<size_t>(y) * rowStride;
        float fy = static_cast<float>(y) / static_cast<float>(height);

        for (int x = 0; x < width; ++x) {
            float bgR = 14.0f + 16.0f * fy;
            float bgG = 22.0f + 26.0f * fy;
            float bgB = 42.0f + 38.0f * fy;

            if (x >= 110 && x <= 650 && y >= 210 && y <= 590) {
                bgR = (y < 244) ? 34.0f : 26.0f;
                bgG = (y < 244) ? 39.0f : 30.0f;
                bgB = (y < 244) ? 50.0f : 40.0f;
                if (x >= 155 && x <= 465 && y >= 320 && y <= 360) {
                    bgR = 46.0f; bgG = 53.0f; bgB = 68.0f;
                }
                if (x >= 485 && x <= 605 && y >= 320 && y <= 360) {
                    bgR = 56.0f; bgG = 112.0f; bgB = 205.0f;
                }
            }

            if (x >= 740 && x <= 1190 && y >= 250 && y <= 610) {
                bgR = (y < 284) ? 232.0f : 246.0f;
                bgG = (y < 284) ? 236.0f : 248.0f;
                bgB = (y < 284) ? 243.0f : 252.0f;
                if (x >= 780 && x <= 1140 && y >= 380 && y <= 520) {
                    bgR = 255.0f; bgG = 255.0f; bgB = 255.0f;
                }
            }

            if (y >= 672) {
                bgR = 24.0f; bgG = 30.0f; bgB = 42.0f;
            }

            float sb = static_cast<float>(srcRow[x * 4 + 0]);
            float sg = static_cast<float>(srcRow[x * 4 + 1]);
            float sr = static_cast<float>(srcRow[x * 4 + 2]);
            float sa = static_cast<float>(srcRow[x * 4 + 3]) / 255.0f;
            float invA = 1.0f - sa;

            dstRow[x * 3 + 0] = static_cast<uint8_t>(std::clamp(sb + bgB * invA, 0.0f, 255.0f));
            dstRow[x * 3 + 1] = static_cast<uint8_t>(std::clamp(sg + bgG * invA, 0.0f, 255.0f));
            dstRow[x * 3 + 2] = static_cast<uint8_t>(std::clamp(sr + bgR * invA, 0.0f, 255.0f));
        }
    }

    m_context->Unmap(staging.Get(), 0);

    std::ofstream f(bmpPath.c_str(), std::ios::binary);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(&bfh), sizeof(bfh));
    f.write(reinterpret_cast<const char*>(&bih), sizeof(bih));
    f.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return f.good();
}

void OverlayRenderer::CommitComposition() {
    if (m_dcompDevice) {
        m_dcompDevice->Commit();
    }
}
