// Startup timing for different Direct2D / Direct3D adapters, test build only. See GpuTest.h

#include <cstddef>
#include <cstdlib>
#include <cstdint>
#include <cassert>
#include <cstring>
#include <cwchar>
#include <cstdio>
#include <cstdarg>
#include <ctime>
#include <cmath>
#include <climits>

#include <stdexcept>
#include <utility>
#include <compare>
#include <string>
#include <string_view>
#include <vector>
#include <array>
#include <map>
#include <optional>
#include <algorithm>
#include <iterator>
#include <memory>
//#include <mutex>

#include <windows.h>
#include <psapi.h>
#include <windowsx.h>
#include <shlwapi.h>

#include "ScintillaTypes.h"
#include "ILexer.h"

#include "Debugging.h"
#include "Geometry.h"
#include "Platform.h"
#include "VectorISA.h"
#include "GraphicUtils.h"
#include "UniqueString.h"
#include "XPM.h"
#include "CharClassify.h"
#include "UniConversion.h"

#include "WinTypes.h"
#include "PlatWin.h"
#include "SurfaceD2D.h"
#include "GpuTest.h"
#if __has_include(<d2d1_3.h>)
#include <d2d1_3.h>
#define HAVE_D2D_DEVICE2	1
#else
#define HAVE_D2D_DEVICE2	0
#endif

namespace Scintilla::Internal::GpuTest {

double msEnumAdapter = 0;
double msCreateDevice = 0;
double msCreateTarget = 0;
HRESULT hrAdapter = S_OK;
HRESULT hrDevice = S_OK;

namespace {

constexpr const wchar_t *modeNames[] = {
	L"", L"hwnd-default", L"hwnd-software", L"d3d-default", L"d3d-minpower", L"d3d-highperf", L"d3d-warp",
};

using CreateFactorySig = HRESULT (WINAPI *)(REFIID riid, void **ppFactory);

ComPtr<IDXGIFactory1> CreateFactory() noexcept {
	ComPtr<IDXGIFactory1> factory;
	// never freed, the process is short lived
	if (HMODULE hDLL = ::LoadLibraryExW(L"dxgi.dll", nullptr, kSystemLibraryLoadFlags)) {
		if (const auto fnCreate = DLLFunction<CreateFactorySig>(hDLL, "CreateDXGIFactory1")) {
			fnCreate(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(factory.GetAddressOf()));
		}
	}
	return factory;
}

void PrintAdapter(FILE *fp, IDXGIAdapter *adapter) noexcept {
	DXGI_ADAPTER_DESC desc {};
	if (!adapter || FAILED(adapter->GetDesc(&desc))) {
		fprintf(fp, "unknown");
		return;
	}
	fprintf(fp, "%ls (%04X:%04X)", desc.Description, desc.VendorId, desc.DeviceId);
}

void PrintAdapterList(FILE *fp) noexcept {
	const ComPtr<IDXGIFactory1> factory = CreateFactory();
	if (!factory) {
		fprintf(fp, "  adapters: CreateDXGIFactory1 failed\n");
		return;
	}
	for (UINT index = 0; index < 8; index++) {
		ComPtr<IDXGIAdapter1> adapter;
		if (FAILED(factory->EnumAdapters1(index, adapter.GetAddressOf()))) {
			break;
		}
		UINT outputs = 0;
		while (true) {
			ComPtr<IDXGIOutput> output;
			if (outputs == 16 || FAILED(adapter->EnumOutputs(outputs, output.GetAddressOf()))) {
				break;
			}
			++outputs;
		}
		LARGE_INTEGER version {};
		adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &version);
		fprintf(fp, "  adapter %u: ", index);
		PrintAdapter(fp, adapter.Get());
		fprintf(fp, ", outputs %u, driver %u.%u.%u.%u\n", outputs,
			static_cast<unsigned>(HIWORD(version.HighPart)), static_cast<unsigned>(LOWORD(version.HighPart)),
			static_cast<unsigned>(HIWORD(version.LowPart)), static_cast<unsigned>(LOWORD(version.LowPart)));
	}
}

// file names of loaded graphics driver modules, to see which GPU was touched
void PrintDriverModules(FILE *fp) noexcept {
	HMODULE modules[512];
	DWORD needed = 0;
	fprintf(fp, "  driver modules:");
	if (::K32EnumProcessModules(::GetCurrentProcess(), modules, sizeof(modules), &needed)) {
		const size_t count = (needed < sizeof(modules) ? needed : sizeof(modules)) / sizeof(HMODULE);
		for (size_t i = 0; i < count; i++) {
			wchar_t path[MAX_PATH];
			const DWORD length = ::GetModuleFileNameW(modules[i], path, MAX_PATH);
			if (length == 0 || length >= MAX_PATH) {
				continue;
			}
			::CharLowerBuffW(path, length);
			const wchar_t *name = wcsrchr(path, L'\\');
			name = name ? name + 1 : path;
			if (wcsstr(path, L"\\driverstore\\") || wcscmp(name, L"d3d10warp.dll") == 0) {
				fprintf(fp, " %ls", name);
			}
		}
	}
	fprintf(fp, "\n");
}

double SinceProcessStart(double now, double value) noexcept {
	FILETIME creation {};
	FILETIME unused[3] {};
	FILETIME current {};
	::GetProcessTimes(::GetCurrentProcess(), &creation, &unused[0], &unused[1], &unused[2]);
	::GetSystemTimeAsFileTime(&current);
	const auto ticks = [](const FILETIME &ft) noexcept {
		return static_cast<int64_t>((static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime);
	};
	return static_cast<double>(ticks(current) - ticks(creation)) / 10000.0 - (now - value);
}

}

Mode CurrentMode() noexcept {
	static const Mode mode = []() noexcept {
		wchar_t name[32] {};
		const DWORD length = ::GetEnvironmentVariableW(L"NP4_GPU_TEST", name, 32);
		if (length != 0 && length < 32) {
			for (int index = 1; index < static_cast<int>(sizeof(modeNames) / sizeof(modeNames[0])); index++) {
				if (_wcsicmp(name, modeNames[index]) == 0) {
					return static_cast<Mode>(index);
				}
			}
		}
		return Mode::None;
	}();
	return mode;
}

int Technology(int technology) noexcept {
	switch (CurrentMode()) {
	case Mode::None:
		return technology;
	case Mode::HwndDefault:
	case Mode::HwndSoftware:
		return static_cast<int>(Scintilla::Technology::DirectWrite);
	default:
		return static_cast<int>(Scintilla::Technology::DirectWrite1);
	}
}

double Now() noexcept {
	LARGE_INTEGER freq;
	LARGE_INTEGER counter;
	::QueryPerformanceFrequency(&freq);
	::QueryPerformanceCounter(&counter);
	return static_cast<double>(counter.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
}

ComPtr<IDXGIAdapter1> PreferredAdapter() noexcept {
	ComPtr<IDXGIAdapter1> adapter;
	const Mode mode = CurrentMode();
	if (mode == Mode::D3DMinPower || mode == Mode::D3DHighPerf) {
		const double start = Now();
		hrAdapter = E_FAIL;
		if (const ComPtr<IDXGIFactory1> factory = CreateFactory()) {
			ComPtr<IDXGIFactory6> factory6;
			hrAdapter = factory.As(&factory6);
			if (SUCCEEDED(hrAdapter)) {
				hrAdapter = factory6->EnumAdapterByGpuPreference(0,
					(mode == Mode::D3DMinPower) ? DXGI_GPU_PREFERENCE_MINIMUM_POWER : DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
					__uuidof(IDXGIAdapter1), reinterpret_cast<void **>(adapter.GetAddressOf()));
			}
		}
		msEnumAdapter = Now() - start;
	}
	return adapter;
}

void Report(HWND hwnd, ID2D1RenderTarget *target, IDXGIDevice *device, double paintStart, double paintEnd) noexcept {
	const Mode mode = CurrentMode();
	const double now = Now();
	const double startMs = SinceProcessStart(now, paintStart);
	const double endMs = SinceProcessStart(now, paintEnd);

	if (FILE *fp = _wfopen(L"gpu-test.log", L"a")) {
		SYSTEMTIME st;
		::GetLocalTime(&st);
		fprintf(fp, "%04d-%02d-%02d %02d:%02d:%02d mode %ls\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
			modeNames[static_cast<int>(mode)]);
		fprintf(fp, "  first paint: start %.1f ms, end %.1f ms after process start\n", startMs, endMs);
		fprintf(fp, "  CreateRenderTarget: %.1f ms", msCreateTarget);
		if (mode >= Mode::D3DDefault) {
			fprintf(fp, " (EnumAdapterByGpuPreference %.1f ms hr 0x%08lX, D3D11CreateDevice %.1f ms hr 0x%08lX)",
				msEnumAdapter, static_cast<unsigned long>(hrAdapter), msCreateDevice, static_cast<unsigned long>(hrDevice));
		}
		fprintf(fp, "\n  paint after CreateRenderTarget: %.1f ms\n", paintEnd - paintStart - msCreateTarget);

		ComPtr<IDXGIDevice> dxgiDevice;
#if HAVE_D2D_DEVICE2
		if (!device && target) {
			ComPtr<ID2D1DeviceContext> context;
			if (SUCCEEDED(target->QueryInterface(__uuidof(ID2D1DeviceContext), reinterpret_cast<void **>(context.GetAddressOf())))) {
				ComPtr<ID2D1Device> d2dDevice;
				context->GetDevice(d2dDevice.GetAddressOf());
				ComPtr<ID2D1Device2> d2dDevice2;
				if (d2dDevice && SUCCEEDED(d2dDevice.As(&d2dDevice2))) {
					d2dDevice2->GetDxgiDevice(dxgiDevice.GetAddressOf());
					device = dxgiDevice.Get();
				}
			}
		}
#else
		static_cast<void>(target);
#endif
		fprintf(fp, "  used adapter: ");
		if (device) {
			ComPtr<IDXGIAdapter> adapter;
			device->GetAdapter(adapter.GetAddressOf());
			PrintAdapter(fp, adapter.Get());
		} else {
			fprintf(fp, "not available");
		}
		fprintf(fp, "\n");
		PrintDriverModules(fp);
		// enumerate last, it may wake up a sleeping GPU
		PrintAdapterList(fp);
		fclose(fp);
	}

	wchar_t value[4] {};
	if (::GetEnvironmentVariableW(L"NP4_GPU_TEST_EXIT", value, 4) == 1 && value[0] == L'1') {
		::PostMessage(::GetAncestor(hwnd, GA_ROOT), WM_CLOSE, 0, 0);
	}
}

}
