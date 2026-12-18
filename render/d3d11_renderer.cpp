#include "d3d11_renderer.h"

#include <d3d11.h>
#include <dxgi.h>

#pragma comment(lib, "d3d11.lib")

namespace cheat::render {
D3D11Renderer::D3D11Renderer() = default;
D3D11Renderer::~D3D11Renderer() { shutdown(); }

bool D3D11Renderer::init(HWND__* hwnd) {
    hwnd_ = hwnd;
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount = 2;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = reinterpret_cast<HWND>(hwnd);
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const auto result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
        D3D11_SDK_VERSION, &desc, &swap_chain_, &device_, nullptr, &context_);
    if (FAILED(result)) return false;
    create_rtv();
    return rtv_ != nullptr;
}

void D3D11Renderer::create_rtv() {
    ID3D11Texture2D* back_buffer = nullptr;
    if (swap_chain_ && SUCCEEDED(swap_chain_->GetBuffer(0, IID_PPV_ARGS(&back_buffer)))) {
        device_->CreateRenderTargetView(back_buffer, nullptr, &rtv_);
        back_buffer->Release();
    }
}

void D3D11Renderer::release_rtv() { if (rtv_) { rtv_->Release(); rtv_ = nullptr; } }

void D3D11Renderer::shutdown() {
    release_rtv();
    if (swap_chain_) { swap_chain_->Release(); swap_chain_ = nullptr; }
    if (context_) { context_->Release(); context_ = nullptr; }
    if (device_) { device_->Release(); device_ = nullptr; }
}

void D3D11Renderer::resize(int width, int height) {
    if (!swap_chain_ || !context_ || width < 1 || height < 1) return;
    context_->OMSetRenderTargets(0, nullptr, nullptr);
    release_rtv();
    swap_chain_->ResizeBuffers(0, static_cast<UINT>(width), static_cast<UINT>(height), DXGI_FORMAT_UNKNOWN, 0);
    create_rtv();
}

void D3D11Renderer::begin_frame() {
    const float clear[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    context_->OMSetRenderTargets(1, &rtv_, nullptr);
    context_->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    context_->ClearRenderTargetView(rtv_, clear);
}

void D3D11Renderer::end_frame() {}
void D3D11Renderer::present() { if (swap_chain_) swap_chain_->Present(0, DXGI_PRESENT_DO_NOT_WAIT); }
ID3D11Device* D3D11Renderer::device() const { return device_; }
ID3D11DeviceContext* D3D11Renderer::context() const { return context_; }
} // namespace cheat::render
