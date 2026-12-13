#pragma once

#include "config.h"
#include "scene.h"

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <dcomp.h>
#include <wrl/client.h>

#include <cstdint>
#include <memory>
#include <string>

struct DynamicStructuredBuffer {
    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    uint32_t capacity = 0;
    uint32_t stride = 0;
};

struct MonitorRenderTarget {
    HWND hwnd = nullptr;
    int width = 0;
    int height = 0;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
    Microsoft::WRL::ComPtr<IDCompositionTarget> dcompTarget;
    Microsoft::WRL::ComPtr<IDCompositionVisual> dcompVisual;
};

class OverlayRenderer {
public:
    OverlayRenderer() = default;
    ~OverlayRenderer() = default;

    bool Initialize(std::wstring& outError);
    void Shutdown();

    std::unique_ptr<MonitorRenderTarget> CreateTargetForWindow(HWND hwnd, int width, int height);
    void DestroyTarget(MonitorRenderTarget& target);

    bool RenderMonitor(MonitorRenderTarget& target, const RenderData& data, const AppConfig& cfg);
    void CommitComposition();

    bool RenderPreviewBmp(int width, int height, const RenderData& data, const AppConfig& cfg, const std::wstring& bmpPath);

    ID3D11Device* GetD3DDevice() const { return m_device.Get(); }
    IDXGIFactory2* GetDXGIFactory() const { return m_dxgiFactory.Get(); }
    IDCompositionDevice* GetDCompDevice() const { return m_dcompDevice.Get(); }

private:
    void RenderSceneToRTV(
        ID3D11RenderTargetView* rtv,
        int width,
        int height,
        const RenderData& data,
        const AppConfig& cfg
    );
    void UpdateFrameCB(
        const RenderData& data,
        const AppConfig& cfg
    );
    void RenderSnowDirect(const std::vector<SnowInstance>& items);
    bool CreateDeviceAndComposition(std::wstring& outError);
    bool CreatePipelines(std::wstring& outError);
    bool CompileShader(const char* entry, const char* target, Microsoft::WRL::ComPtr<ID3DBlob>& blob, std::wstring& outError);

    template <typename T>
    bool UploadBuffer(DynamicStructuredBuffer& dst, const std::vector<T>& items);
    bool UploadFrostMeltAtlas(const float* data);
    bool CreateFrostPattern();

    Microsoft::WRL::ComPtr<ID3D11Device> m_device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
    Microsoft::WRL::ComPtr<IDXGIFactory2> m_dxgiFactory;
    Microsoft::WRL::ComPtr<IDCompositionDevice> m_dcompDevice;

    Microsoft::WRL::ComPtr<ID3D11BlendState> m_premulBlend;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> m_rasterizer;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> m_linearClamp;
    Microsoft::WRL::ComPtr<ID3D11Buffer> m_frameCB;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vsSnow;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  m_psSnow;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vsSnowCap;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  m_psSnowCap;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vsDebris;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  m_psDebris;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vsFrost;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  m_psFrost;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vsCornerFrost;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  m_psCornerFrost;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vsIcicle;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  m_psIcicle;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vsDrop;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  m_psDrop;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vsWire;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  m_psWire;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vsBulbGlow;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  m_psBulbGlow;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vsBulbBody;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  m_psBulbBody;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vsClickParticle;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  m_psClickParticle;

    DynamicStructuredBuffer m_snowBuf;
    DynamicStructuredBuffer m_snowCapBuf;
    DynamicStructuredBuffer m_debrisBuf;
    DynamicStructuredBuffer m_icicleBuf;
    DynamicStructuredBuffer m_dropBuf;
    DynamicStructuredBuffer m_wireBuf;
    DynamicStructuredBuffer m_bulbBuf;
    DynamicStructuredBuffer m_clickParticleBuf;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_frostMeltTex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_frostMeltSrv;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_frostPatternSrv;
};
