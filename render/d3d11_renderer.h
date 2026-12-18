#pragma once

#include <windows.h>
#include <d3d11.h>
#include <memory>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct IDXGISwapChain;
struct ID3D11RenderTargetView;
struct HWND__;

namespace cheat::render {
class D3D11Renderer final {
public:
    D3D11Renderer();
    ~D3D11Renderer();

    D3D11Renderer(const D3D11Renderer&) = delete;
    D3D11Renderer& operator=(const D3D11Renderer&) = delete;

    bool init(HWND__* hwnd);
    void shutdown();

    void resize(int width, int height);
    void begin_frame();
    void end_frame();
    void present();

    [[nodiscard]] ID3D11Device* device() const;
    [[nodiscard]] ID3D11DeviceContext* context() const;

private:
    HWND__* hwnd_ = nullptr;
    ID3D11Device* device_ = nullptr;
    ID3D11DeviceContext* context_ = nullptr;
    IDXGISwapChain* swap_chain_ = nullptr;
    ID3D11RenderTargetView* rtv_ = nullptr;

    void create_rtv();
    void release_rtv();
};
} // namespace cheat::render