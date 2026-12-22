// Startup timing for different Direct2D / Direct3D adapters, test build only.
// Set environment variable NP4_GPU_TEST to one of the mode names below, the result is appended to gpu-test.log
// in current directory of the process (folder of Notepad4.exe). Nothing changes when the variable is not set.
// NP4_GPU_TEST_EXIT=1 closes the window after first paint.
#pragma once

#include <dxgi1_6.h>

namespace Scintilla::Internal::GpuTest {

enum class Mode {
	None,
	HwndDefault,	// SC_TECHNOLOGY_DIRECTWRITE, D2D1_RENDER_TARGET_TYPE_DEFAULT
	HwndSoftware,	// SC_TECHNOLOGY_DIRECTWRITE, D2D1_RENDER_TARGET_TYPE_SOFTWARE
	D3DDefault,		// SC_TECHNOLOGY_DIRECT_WRITE_1, default adapter
	D3DMinPower,	// SC_TECHNOLOGY_DIRECT_WRITE_1, DXGI_GPU_PREFERENCE_MINIMUM_POWER
	D3DHighPerf,	// SC_TECHNOLOGY_DIRECT_WRITE_1, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE
	D3DWarp,		// SC_TECHNOLOGY_DIRECT_WRITE_1, D3D_DRIVER_TYPE_WARP
};

Mode CurrentMode() noexcept;
// rendering technology for current mode, or the given value when not testing
int Technology(int technology) noexcept;

// milliseconds
extern double msEnumAdapter;		// CreateDXGIFactory1() + EnumAdapterByGpuPreference()
extern double msCreateDevice;		// D3D11CreateDevice()
extern double msCreateTarget;		// whole CreateRenderTarget()
extern HRESULT hrAdapter;			// result for picking an adapter by preference
extern HRESULT hrDevice;			// result for first D3D11CreateDevice()

double Now() noexcept;

// adapter for current mode, null for default adapter
ComPtr<IDXGIAdapter1> PreferredAdapter() noexcept;
// write the result, called once after first paint. device is null for ID2D1HwndRenderTarget.
void Report(HWND hwnd, ID2D1RenderTarget *target, IDXGIDevice *device, double paintStart, double paintEnd) noexcept;

}
