#include "core/RenderTarget.h"
#include "renderers/VulkanRenderer.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <array>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class TestWindow {
  public:
    static constexpr int initialWidth = 64;
    static constexpr int initialHeight = 48;

    TestWindow() {
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = module;
        windowClass.lpszClassName = className;
        require(RegisterClassW(&windowClass) != 0, "RegisterClassW failed");

        const int x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 64;
        const int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
        window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, className,
            L"three.cpp Vulkan presentation test", WS_POPUP, x, y, initialWidth, initialHeight,
            nullptr, nullptr, module, nullptr);
        if (!window) {
            UnregisterClassW(className, module);
            throw std::runtime_error("CreateWindowExW failed");
        }

        show(SW_SHOWNOACTIVATE);
    }

    ~TestWindow() {
        DestroyWindow(window);
        UnregisterClassW(className, module);
    }

    TestWindow(const TestWindow&) = delete;
    TestWindow& operator=(const TestWindow&) = delete;
    HWND handle() const { return window; }

    void show(int command) const {
        ShowWindow(window, command);
        pump();
    }

    void resize(int width, int height) const {
        require(SetWindowPos(window, nullptr, 0, 0, width, height,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != 0, "SetWindowPos failed");
        pump();
    }

    void pump() const {
        MSG message{};
        while (PeekMessageW(&message, window, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }

    void expectSize(int width, int height) const {
        RECT client{};
        require(GetClientRect(window, &client) != 0, "GetClientRect failed");
        require(client.right - client.left == width && client.bottom - client.top == height,
                "Unexpected window client extent");
    }

  private:
    static constexpr wchar_t className[] = L"ThreeCppVulkanPresentationTest";
    HINSTANCE module = GetModuleHandleW(nullptr);
    HWND window = nullptr;
};

void clear(VulkanRenderer& renderer, const Color& color) {
    renderer.setClearColor(color);
    renderer.clear();
}

void expectReadback(VulkanRenderer& renderer, std::uint32_t width, std::uint32_t height,
                    const std::array<std::uint8_t, 4>& expected) {
    const auto pixels = renderer.readPixels();
    require(renderer.getWidth() == width && renderer.getHeight() == height, "Renderer extent changed unexpectedly");
    require(pixels.size() == width * height * 4, "Unexpected framebuffer readback size");
    const auto offset = (height / 2 * width + width / 2) * 4;
    for (std::size_t channel = 0; channel < expected.size(); ++channel) {
        require(pixels.at(offset + channel) == expected[channel], "Unexpected framebuffer color after present");
    }
}

void run(bool validation) {
    TestWindow window;
    window.expectSize(TestWindow::initialWidth, TestWindow::initialHeight);
    {
        VulkanRendererParameters parameters;
        parameters.width = TestWindow::initialWidth;
        parameters.height = TestWindow::initialHeight;
        parameters.validation = validation;
        parameters.win32Window = window.handle();
        VulkanRenderer renderer(parameters);
        require(!validation || renderer.getInfo().validationEnabled, "Khronos validation layer was not enabled");
        require(!renderer.present(), "Undrawn default framebuffer was presented");

        auto presentColor = [&](const Color& color) {
            // Allow another frame if WSI asks for a swapchain rebuild during a window transition.
            for (int attempt = 0; attempt < 4; ++attempt) {
                window.pump();
                clear(renderer, color);
                if (renderer.present()) return;
            }
            throw std::runtime_error("No frame was queued for presentation");
        };
        const Color red(1, 0, 0), green(0, 1, 0), blue(0, 0, 1);
        for (int frame = 0; frame < 12; ++frame) {
            presentColor(frame % 2 == 0 ? red : blue);
        }
        expectReadback(renderer, TestWindow::initialWidth, TestWindow::initialHeight, {0, 0, 255, 255});

        constexpr int resizedWidth = 81;
        constexpr int resizedHeight = 57;
        window.resize(resizedWidth, resizedHeight);
        window.expectSize(resizedWidth, resizedHeight);
        renderer.setSize(resizedWidth, resizedHeight);
        presentColor(green);
        expectReadback(renderer, resizedWidth, resizedHeight, {0, 255, 0, 255});

        const auto target = std::make_shared<RenderTarget>(17, 13);
        clear(renderer, red);
        renderer.setRenderTarget(target);
        clear(renderer, blue);
        require(renderer.present(), "Present lost the last default framebuffer while an offscreen target was bound");
        require(renderer.getRenderTarget() == target, "Present changed the active render target");
        expectReadback(renderer, 17, 13, {0, 0, 255, 255});
        renderer.setRenderTarget(nullptr);
        expectReadback(renderer, resizedWidth, resizedHeight, {255, 0, 0, 255});

        window.show(SW_SHOWMINNOACTIVE);
        require(IsIconic(window.handle()) != 0, "Test window did not minimize");
        clear(renderer, blue);
        require(!renderer.present(), "A frame was queued while the window was minimized");

        window.show(SW_RESTORE);
        require(IsIconic(window.handle()) == 0, "Test window did not restore");
        window.expectSize(resizedWidth, resizedHeight);
        presentColor(blue);
        expectReadback(renderer, resizedWidth, resizedHeight, {0, 0, 255, 255});
        for (const auto& message : renderer.getValidationMessages()) throw std::runtime_error(message);
    }
    require(IsWindow(window.handle()) != 0, "Renderer destroyed the caller-owned window");
}
} // namespace

int main(int argc, char** argv) {
    try {
        const bool validation = argc > 1 && std::string_view(argv[1]) == "--validation";
        run(validation);
        std::cout << "Vulkan Win32 presentation scenarios passed\n";
    } catch (const std::exception& error) {
        std::cerr << "Vulkan Win32 presentation failed: " << error.what() << '\n';
        return 1;
    }
}
