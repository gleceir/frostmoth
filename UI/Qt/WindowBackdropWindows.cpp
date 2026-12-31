/*
 * Adapted from Rime's window_backdrop_win.cc and winui_backdrop_win.cc.
 *
 * You can use, redistribute, and/or modify this source code under the terms of the GPL-3.0 license, as Rime's.
 */

#include <AK/Format.h>
#include <AK/HashMap.h>
#include <AK/Vector.h>
#include <UI/Qt/WindowBackdropWindows.h>

#include <QString>

#include <AK/Windows.h>
#include <appmodel.h>
#include <dispatcherqueue.h>
#include <dwmapi.h>
#include <inspectable.h>
#include <roapi.h>
#include <windows.foundation.h>
#include <windows.ui.composition.desktop.h>
#include <windows.ui.composition.h>
#include <windows.ui.composition.interop.h>
#include <winstring.h>
#include <wrl/client.h>
#include <wrl/implements.h>
#include <wrl/wrappers/corewrappers.h>

#include <memory>
#include <string>

namespace Ladybird::WindowBackdrop {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;
namespace WUC = ABI::Windows::UI::Composition;

// Microsoft.UI.Composition.SystemBackdrops and friends, from the Windows App SDK metadata (Microsoft.UI.winmd). Only the
// methods called here are named; the order matches the metadata so the vtables line up.

MIDL_INTERFACE("397DAFE4-B6C2-5BB9-951D-F5707DE8B7BC")
ICompositionSupportsSystemBackdrop : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_SystemBackdrop(WUC::ICompositionBrush** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_SystemBackdrop(WUC::ICompositionBrush* value) = 0;
};

MIDL_INTERFACE("7C20A6AF-8EB3-5F08-BDFC-6D35E35DFE45")
IDesktopAcrylicController : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_FallbackColor(ABI::Windows::UI::Color* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_FallbackColor(ABI::Windows::UI::Color value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_LuminosityOpacity(float* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_LuminosityOpacity(float value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_TintColor(ABI::Windows::UI::Color* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_TintColor(ABI::Windows::UI::Color value) = 0;
};

MIDL_INTERFACE("EBCCE1B9-0E0C-5431-AB0E-00F3F0669962")
ISystemBackdropConfiguration : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_HighContrastBackgroundColor(IInspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_HighContrastBackgroundColor(IInspectable* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsHighContrast(boolean* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsHighContrast(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_IsInputActive(boolean* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsInputActive(boolean value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Theme(int* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Theme(int value) = 0;
};

MIDL_INTERFACE("9C56FE7C-98EB-5F89-AD97-DAD57FC30C8C")
ISystemBackdropControllerWithTargets : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_State(int* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE AddSystemBackdropTarget(ICompositionSupportsSystemBackdrop* target, boolean* result) = 0;
    virtual HRESULT STDMETHODCALLTYPE RemoveAllSystemBackdropTargets() = 0;
    virtual HRESULT STDMETHODCALLTYPE RemoveSystemBackdropTarget(ICompositionSupportsSystemBackdrop* target, boolean* result) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetSystemBackdropConfiguration(ISystemBackdropConfiguration* configuration) = 0;
};

MIDL_INTERFACE("F18D6145-722B-593D-BCF2-A61E713F0037")
IDispatcherQueueControllerStatics : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CreateOnDedicatedThread(IInspectable** result) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateOnCurrentThread(IInspectable** result) = 0;
};

// SystemBackdropTheme.
static constexpr int SYSTEM_BACKDROP_THEME_LIGHT = 1;
static constexpr int SYSTEM_BACKDROP_THEME_DARK = 2;

// Aside's acrylic tint and fallback (--color-aside-windows10-acrylic-tint and -fallback).
static constexpr ABI::Windows::UI::Color WINUI_DARK_TINT = { 0xFF, 0x17, 0x17, 0x17 };
static constexpr ABI::Windows::UI::Color WINUI_LIGHT_TINT = { 0xFF, 0xFF, 0xFF, 0xFF };

// What Aside paints over its acrylic, measured over plain backgrounds: a light grey veil over the dark material, and a
// nearly opaque one over the light material.
static QColor const WINUI_DARK_VEIL = QColor(0x5B, 0x5B, 0x5B, 0x36);
static QColor const WINUI_LIGHT_VEIL = QColor(0xEF, 0xEF, 0xEF, 0xD7);

// Windows App SDK framework packages with DesktopAcrylicController, newest first.
static constexpr wchar_t const* RUNTIME_FAMILIES[] = {
    L"Microsoft.WindowsAppRuntime.2_8wekyb3d8bbwe",
    L"Microsoft.WindowsAppRuntime.1.8_8wekyb3d8bbwe",
    L"Microsoft.WindowsAppRuntime.1.7_8wekyb3d8bbwe",
    L"Microsoft.WindowsAppRuntime.1.6_8wekyb3d8bbwe",
};

// The runtime's DLLs that the backdrop controller uses, in load order so each one's imports are already loaded.
static constexpr wchar_t const* RUNTIME_DLLS[] = {
    L"Microsoft.UI.Composition.OSSupport.dll",
    L"marshal.dll",
    L"Microsoft.Internal.FrameworkUdk.dll",
    L"CoreMessagingXP.dll",
    L"Microsoft.UI.Input.dll",
    L"Microsoft.InputStateManager.dll",
    L"dwmcorei.dll",
    L"dcompi.dll",
    L"wuceffectsi.dll",
};

struct Runtime {
    std::wstring directory;
    ComPtr<IInspectable> lifted_dispatcher_queue_controller;
    ComPtr<ABI::Windows::System::IDispatcherQueueController> dispatcher_queue_controller;
};

static Runtime* s_runtime = nullptr;

// The DLL of the runtime that holds a Windows App SDK class.
static wchar_t const* dll_for_class(std::wstring_view name)
{
    struct Prefix {
        std::wstring_view prefix;
        wchar_t const* dll;
    };
    static constexpr Prefix prefixes[] = {
        { L"Microsoft.UI.Composition.SystemBackdrops.", L"wuceffectsi.dll" },
        { L"Microsoft.UI.Composition.", L"dcompi.dll" },
        { L"Microsoft.UI.Dispatching.", L"CoreMessagingXP.dll" },
        { L"Microsoft.UI.Content.", L"Microsoft.UI.Input.dll" },
        { L"Microsoft.UI.Input.", L"Microsoft.UI.Input.dll" },
        { L"Microsoft.UI.Windowing.", L"Microsoft.UI.Windowing.dll" },
    };
    for (auto const& prefix : prefixes) {
        if (name.starts_with(prefix.prefix))
            return prefix.dll;
    }
    return nullptr;
}

using DllGetActivationFactoryFunction = HRESULT(WINAPI*)(HSTRING, IActivationFactory**);

static HRESULT runtime_factory(HSTRING class_id, IActivationFactory** factory)
{
    auto const* dll = dll_for_class(WindowsGetStringRawBuffer(class_id, nullptr));
    if (!dll || !s_runtime)
        return REGDB_E_CLASSNOTREG;
    auto path = s_runtime->directory + L"\\" + dll;
    auto module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!module)
        return HRESULT_FROM_WIN32(GetLastError());
    auto get_factory = reinterpret_cast<DllGetActivationFactoryFunction>(reinterpret_cast<void*>(GetProcAddress(module, "DllGetActivationFactory")));
    return get_factory ? get_factory(class_id, factory) : E_NOINTERFACE;
}

static HRESULT activate_runtime_class(wchar_t const* name, IInspectable** instance)
{
    ComPtr<IActivationFactory> factory;
    auto hr = runtime_factory(HStringReference(name).Get(), &factory);
    return SUCCEEDED(hr) ? factory->ActivateInstance(instance) : hr;
}

// Unpackaged apps have no registration for the runtime's classes, so the runtime's own lookups of them go through here,
// the way Windows App SDK's registration-free activation does for apps that ship it.
static HRESULT WINAPI ro_get_activation_factory_hook(HSTRING class_id, REFIID iid, void** factory)
{
    ComPtr<IActivationFactory> found;
    if (SUCCEEDED(runtime_factory(class_id, &found)))
        return found.CopyTo(iid, factory);
    return RoGetActivationFactory(class_id, iid, factory);
}

// Points a module's import of a function at a replacement.
static bool patch_import(HMODULE module, char const* imported_dll, char const* function, void* replacement)
{
    auto* base = reinterpret_cast<BYTE*>(module);
    auto const* dos_header = reinterpret_cast<IMAGE_DOS_HEADER const*>(base);
    if (dos_header->e_magic != IMAGE_DOS_SIGNATURE)
        return false;
    auto const* nt_headers = reinterpret_cast<IMAGE_NT_HEADERS const*>(base + dos_header->e_lfanew);
    auto const& imports = nt_headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (imports.VirtualAddress == 0)
        return false;
    for (auto const* descriptor = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR const*>(base + imports.VirtualAddress); descriptor->Name != 0; ++descriptor) {
        if (_stricmp(reinterpret_cast<char const*>(base + descriptor->Name), imported_dll) != 0)
            continue;
        auto const* names = reinterpret_cast<IMAGE_THUNK_DATA const*>(base + (descriptor->OriginalFirstThunk ? descriptor->OriginalFirstThunk : descriptor->FirstThunk));
        auto* addresses = reinterpret_cast<IMAGE_THUNK_DATA*>(base + descriptor->FirstThunk);
        for (; names->u1.AddressOfData != 0; ++names, ++addresses) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
                continue;
            auto const* by_name = reinterpret_cast<IMAGE_IMPORT_BY_NAME const*>(base + names->u1.AddressOfData);
            if (strcmp(reinterpret_cast<char const*>(by_name->Name), function) != 0)
                continue;
            DWORD old_protection = 0;
            if (!VirtualProtect(&addresses->u1.Function, sizeof(addresses->u1.Function), PAGE_READWRITE, &old_protection))
                return false;
            addresses->u1.Function = reinterpret_cast<ULONG_PTR>(replacement);
            VirtualProtect(&addresses->u1.Function, sizeof(addresses->u1.Function), old_protection, &old_protection);
            return true;
        }
    }
    return false;
}

static Optional<std::wstring> find_runtime()
{
    for (auto const* family : RUNTIME_FAMILIES) {
        UINT32 count = 0;
        UINT32 buffer_length = 0;
        if (GetPackagesByPackageFamily(family, &count, nullptr, &buffer_length, nullptr) != ERROR_INSUFFICIENT_BUFFER || count == 0)
            continue;
        Vector<PWSTR> names;
        names.resize(count);
        Vector<WCHAR> buffer;
        buffer.resize(buffer_length);
        if (GetPackagesByPackageFamily(family, &count, names.data(), &buffer_length, buffer.data()) != ERROR_SUCCESS)
            continue;

        // Takes the newest x64 version.
        wchar_t const* best = nullptr;
        UINT64 best_version = 0;
        for (UINT32 index = 0; index < count; ++index) {
            alignas(PACKAGE_ID) BYTE id_buffer[1024];
            UINT32 id_length = sizeof(id_buffer);
            if (PackageIdFromFullName(names[index], PACKAGE_INFORMATION_BASIC, &id_length, id_buffer) != ERROR_SUCCESS)
                continue;
            auto const* id = reinterpret_cast<PACKAGE_ID const*>(id_buffer);
            if (id->processorArchitecture != PROCESSOR_ARCHITECTURE_AMD64)
                continue;
            if (!best || id->version.Version > best_version) {
                best = names[index];
                best_version = id->version.Version;
            }
        }
        if (!best)
            continue;

        UINT32 path_length = 0;
        GetPackagePathByFullName(best, &path_length, nullptr);
        if (path_length == 0)
            continue;
        std::wstring path(path_length, L'\0');
        if (GetPackagePathByFullName(best, &path_length, path.data()) != ERROR_SUCCESS)
            continue;
        path.resize(wcslen(path.c_str()));
        return path;
    }
    return {};
}

// Loads the runtime once per process, on the UI thread.
static bool ensure_runtime()
{
    static bool tried = false;
    if (tried)
        return s_runtime != nullptr;
    tried = true;

    auto directory = find_runtime();
    if (!directory.has_value()) {
        warnln("WindowBackdrop: The Windows App SDK runtime is not installed, so windows use DWM's acrylic");
        return false;
    }

    auto* runtime = new Runtime;
    runtime->directory = directory.release_value();
    for (auto const* dll : RUNTIME_DLLS) {
        auto path = runtime->directory + L"\\" + dll;
        auto module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module) {
            warnln("WindowBackdrop: Unable to load a DLL of the Windows App SDK runtime: error {}", GetLastError());
            delete runtime;
            return false;
        }
        patch_import(module, "api-ms-win-core-winrt-l1-1-0.dll", "RoGetActivationFactory", reinterpret_cast<void*>(&ro_get_activation_factory_hook));
    }
    s_runtime = runtime;

    // The controller needs a Windows App SDK dispatcher queue and a system one on the thread, as WinUI apps have.
    ComPtr<IActivationFactory> factory;
    ComPtr<IDispatcherQueueControllerStatics> statics;
    auto hr = runtime_factory(HStringReference(L"Microsoft.UI.Dispatching.DispatcherQueueController").Get(), &factory);
    if (SUCCEEDED(hr))
        hr = factory.As(&statics);
    if (SUCCEEDED(hr))
        hr = statics->CreateOnCurrentThread(&s_runtime->lifted_dispatcher_queue_controller);
    if (FAILED(hr)) {
        warnln("WindowBackdrop: Unable to create the WinUI dispatcher queue: {:x}", static_cast<u32>(hr));
        return false;
    }

    if (auto core_messaging = LoadLibraryExW(L"CoreMessaging.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        using CreateDispatcherQueueControllerFunction = HRESULT(WINAPI*)(DispatcherQueueOptions, ABI::Windows::System::IDispatcherQueueController**);
        if (auto create_queue = reinterpret_cast<CreateDispatcherQueueControllerFunction>(reinterpret_cast<void*>(GetProcAddress(core_messaging, "CreateDispatcherQueueController")))) {
            DispatcherQueueOptions options { sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA };
            // Fails harmlessly when the thread already has one.
            create_queue(options, &s_runtime->dispatcher_queue_controller);
        }
    }
    return true;
}

// Places the controller's acrylic brush in a visual behind the window's own content.
class BackdropTarget : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::WinRt>, ICompositionSupportsSystemBackdrop> {
    InspectableClass(L"Frostmoth.WindowBackdropTarget", BaseTrust)

public:
    BackdropTarget(HWND window, ABI::Windows::UI::Color veil)
        : m_window(window)
        , m_veil(veil)
    {
    }

    void detach()
    {
        if (m_sprite)
            m_sprite->put_Brush(nullptr);
        m_veil_sprite.Reset();
        if (m_target) {
            ComPtr<WUC::ICompositionTarget> target;
            if (SUCCEEDED(m_target.As(&target)))
                target->put_Root(nullptr);
        }
        m_sprite.Reset();
        m_target.Reset();
        m_brush.Reset();
        m_window = nullptr;
    }

    IFACEMETHODIMP get_SystemBackdrop(WUC::ICompositionBrush** value) override { return m_brush.CopyTo(value); }

    IFACEMETHODIMP put_SystemBackdrop(WUC::ICompositionBrush* value) override
    {
        m_brush = value;
        if (!m_window)
            return S_OK;
        if (!value)
            return m_sprite ? m_sprite->put_Brush(nullptr) : S_OK;
        if (!m_sprite) {
            if (auto hr = create_visual(value); FAILED(hr)) {
                warnln("WindowBackdrop: Unable to place the window backdrop: {:x}", static_cast<u32>(hr));
                return hr;
            }
        }
        auto hr = m_sprite->put_Brush(value);
        // Placing the material gives the window a new surface, without what was drawn into the old one, so all of the
        // window is drawn again.
        RedrawWindow(m_window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
        return hr;
    }

private:
    HRESULT create_visual(WUC::ICompositionBrush* brush)
    {
        ComPtr<WUC::ICompositionObject> object;
        auto hr = brush->QueryInterface(IID_PPV_ARGS(&object));
        ComPtr<WUC::ICompositor> compositor;
        if (SUCCEEDED(hr))
            hr = object->get_Compositor(&compositor);
        ComPtr<WUC::Desktop::ICompositorDesktopInterop> interop;
        if (SUCCEEDED(hr))
            hr = compositor.As(&interop);
        // Not topmost, so the material is behind the window's content.
        if (SUCCEEDED(hr))
            hr = interop->CreateDesktopWindowTarget(m_window, FALSE, &m_target);
        // The acrylic, and over it the veil that Aside paints, both as large as the window.
        auto fill_window = [&](auto& object) -> HRESULT {
            ComPtr<WUC::IVisual2> visual;
            auto hr = object.As(&visual);
            return SUCCEEDED(hr) ? visual->put_RelativeSizeAdjustment({ 1.0f, 1.0f }) : hr;
        };
        ComPtr<WUC::IContainerVisual> container;
        if (SUCCEEDED(hr))
            hr = compositor->CreateContainerVisual(&container);
        if (SUCCEEDED(hr))
            hr = fill_window(container);
        ComPtr<WUC::ISpriteVisual> sprite;
        if (SUCCEEDED(hr))
            hr = compositor->CreateSpriteVisual(&sprite);
        if (SUCCEEDED(hr))
            hr = fill_window(sprite);
        ComPtr<WUC::ICompositionColorBrush> veil_brush;
        if (SUCCEEDED(hr))
            hr = compositor->CreateColorBrushWithColor(m_veil, &veil_brush);
        ComPtr<WUC::ICompositionBrush> veil_brush_base;
        if (SUCCEEDED(hr))
            hr = veil_brush.As(&veil_brush_base);
        ComPtr<WUC::ISpriteVisual> veil_sprite;
        if (SUCCEEDED(hr))
            hr = compositor->CreateSpriteVisual(&veil_sprite);
        if (SUCCEEDED(hr))
            hr = fill_window(veil_sprite);
        if (SUCCEEDED(hr))
            hr = veil_sprite->put_Brush(veil_brush_base.Get());
        ComPtr<WUC::IVisualCollection> children;
        if (SUCCEEDED(hr))
            hr = container->get_Children(&children);
        ComPtr<WUC::IVisual> visual;
        if (SUCCEEDED(hr))
            hr = sprite.As(&visual);
        if (SUCCEEDED(hr))
            hr = children->InsertAtTop(visual.Get());
        ComPtr<WUC::IVisual> veil_visual;
        if (SUCCEEDED(hr))
            hr = veil_sprite.As(&veil_visual);
        if (SUCCEEDED(hr))
            hr = children->InsertAtTop(veil_visual.Get());
        ComPtr<WUC::IVisual> root;
        if (SUCCEEDED(hr))
            hr = container.As(&root);
        ComPtr<WUC::ICompositionTarget> target;
        if (SUCCEEDED(hr))
            hr = m_target.As(&target);
        if (SUCCEEDED(hr))
            hr = target->put_Root(root.Get());
        if (SUCCEEDED(hr)) {
            m_sprite = move(sprite);
            m_veil_sprite = move(veil_sprite);
        } else {
            m_target.Reset();
        }
        return hr;
    }

    HWND m_window;
    ABI::Windows::UI::Color m_veil;
    ComPtr<WUC::ICompositionBrush> m_brush;
    ComPtr<WUC::Desktop::IDesktopWindowTarget> m_target;
    ComPtr<WUC::ISpriteVisual> m_sprite;
    ComPtr<WUC::ISpriteVisual> m_veil_sprite;
};

class WinUIBackdrop {
public:
    static std::unique_ptr<WinUIBackdrop> create(HWND window, bool dark)
    {
        if (!ensure_runtime())
            return {};
        auto backdrop = std::unique_ptr<WinUIBackdrop>(new WinUIBackdrop(window));
        if (auto hr = backdrop->initialize(dark); FAILED(hr)) {
            warnln("WindowBackdrop: Unable to create the WinUI window backdrop: {:x}", static_cast<u32>(hr));
            return {};
        }
        return backdrop;
    }

    ~WinUIBackdrop()
    {
        if (m_controller_targets)
            m_controller_targets->RemoveAllSystemBackdropTargets();
        if (m_target)
            m_target->detach();
        if (m_controller) {
            ComPtr<ABI::Windows::Foundation::IClosable> closable;
            if (SUCCEEDED(m_controller.As(&closable)))
                closable->Close();
        }
        if (IsWindow(m_window)) {
            BOOL use_host_backdrop = FALSE;
            DwmSetWindowAttribute(m_window, DWMWA_USE_HOSTBACKDROPBRUSH, &use_host_backdrop, sizeof(use_host_backdrop));
        }
    }

    bool is_dark() const { return m_dark; }

private:
    explicit WinUIBackdrop(HWND window)
        : m_window(window)
    {
    }

    HRESULT initialize(bool dark)
    {
        // The acrylic samples what is behind the window.
        BOOL use_host_backdrop = TRUE;
        auto hr = DwmSetWindowAttribute(m_window, DWMWA_USE_HOSTBACKDROPBRUSH, &use_host_backdrop, sizeof(use_host_backdrop));
        if (FAILED(hr))
            return hr;

        ComPtr<IInspectable> controller;
        hr = activate_runtime_class(L"Microsoft.UI.Composition.SystemBackdrops.DesktopAcrylicController", &controller);
        ComPtr<IInspectable> configuration;
        if (SUCCEEDED(hr))
            hr = activate_runtime_class(L"Microsoft.UI.Composition.SystemBackdrops.SystemBackdropConfiguration", &configuration);
        if (SUCCEEDED(hr))
            hr = controller.As(&m_controller);
        if (SUCCEEDED(hr))
            hr = controller.As(&m_controller_targets);
        if (SUCCEEDED(hr))
            hr = configuration.As(&m_configuration);
        if (FAILED(hr))
            return hr;

        // Set up in the order Aside does: the configuration, then the colors, then the target. As a menu or an inactive
        // window still shows the material in Aside, the input always counts as active.
        m_configuration->put_IsInputActive(true);
        apply_theme(dark);
        auto veil = dark ? WINUI_DARK_VEIL : WINUI_LIGHT_VEIL;
        m_target = Microsoft::WRL::Make<BackdropTarget>(m_window, ABI::Windows::UI::Color { static_cast<BYTE>(veil.alpha()), static_cast<BYTE>(veil.red()), static_cast<BYTE>(veil.green()), static_cast<BYTE>(veil.blue()) });
        boolean added = false;
        hr = m_controller_targets->AddSystemBackdropTarget(m_target.Get(), &added);
        if (SUCCEEDED(hr) && !added)
            hr = E_FAIL;
        return hr;
    }

    void apply_theme(bool dark)
    {
        m_dark = dark;
        // Aside's configuration theme is the opposite of its UI theme, which gives the dark UI the lighter, more
        // see-through acrylic. Rime matches it as measured, and so does Frostmoth.
        m_configuration->put_Theme(dark ? SYSTEM_BACKDROP_THEME_LIGHT : SYSTEM_BACKDROP_THEME_DARK);
        m_controller_targets->SetSystemBackdropConfiguration(m_configuration.Get());
        auto tint = dark ? WINUI_DARK_TINT : WINUI_LIGHT_TINT;
        m_controller->put_TintColor(tint);
        m_controller->put_FallbackColor(tint);
    }

    HWND const m_window;
    bool m_dark { true };
    ComPtr<IDesktopAcrylicController> m_controller;
    ComPtr<ISystemBackdropControllerWithTargets> m_controller_targets;
    ComPtr<ISystemBackdropConfiguration> m_configuration;
    ComPtr<BackdropTarget> m_target;
};

struct WindowState {
    Material material { Material::None };
    bool dark { true };
    std::unique_ptr<WinUIBackdrop> winui;
};

static HashMap<HWND, std::unique_ptr<WindowState>>& windows()
{
    static HashMap<HWND, std::unique_ptr<WindowState>> windows;
    return windows;
}

static void set_dwm_backdrop(HWND window, DWM_SYSTEMBACKDROP_TYPE backdrop)
{
    if (auto hr = DwmSetWindowAttribute(window, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop)); FAILED(hr))
        warnln("WindowBackdrop: Unable to set the window backdrop: {:x}", static_cast<u32>(hr));
}

bool is_supported()
{
    // DWMWA_SYSTEMBACKDROP_TYPE arrived in build 22621, Windows 11 22H2.
    static bool const supported = [] {
        using RtlGetVersionFunction = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
        auto ntdll = GetModuleHandleW(L"ntdll.dll");
        auto get_version = ntdll ? reinterpret_cast<RtlGetVersionFunction>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion"))) : nullptr;
        RTL_OSVERSIONINFOW version {};
        version.dwOSVersionInfoSize = sizeof(version);
        return get_version && get_version(&version) == 0 && version.dwBuildNumber >= 22621;
    }();
    return supported;
}

Material attach(HWND window, bool dark, bool allow_winui)
{
    if (!window || !is_supported())
        return Material::None;

    auto& state = *windows().ensure(window, [] { return std::make_unique<WindowState>(); });
    if (state.material != Material::None && state.dark == dark && (allow_winui || state.material != Material::WinUIAcrylic))
        return state.material;

    // The controller ignores theme changes once it draws, so a change between dark and light needs a new backdrop. The
    // old material has to go before the new one takes the window.
    state.winui = nullptr;
    state.dark = dark;
    auto prefer_dwm = !allow_winui || qEnvironmentVariable("FROSTMOTH_BACKDROP") == QLatin1String("dwm");
    if (auto winui = prefer_dwm ? nullptr : WinUIBackdrop::create(window, dark)) {
        state.winui = move(winui);
        state.material = Material::WinUIAcrylic;
        // The WinUI material replaces DWM's, as in Aside.
        set_dwm_backdrop(window, DWMSBT_NONE);
        dbgln("WindowBackdrop: WinUI acrylic ({})", dark ? "dark" : "light");
    } else {
        state.material = Material::DwmAcrylic;
        set_dwm_backdrop(window, DWMSBT_TRANSIENTWINDOW);
        dbgln("WindowBackdrop: DWM acrylic ({})", dark ? "dark" : "light");
    }
    return state.material;
}

void detach(HWND window)
{
    windows().remove(window);
}

QColor tint(HWND window, bool dark, QColor const& background)
{
    auto material = Material::None;
    if (auto it = windows().find(window); it != windows().end())
        material = it->value->material;

    switch (material) {
    case Material::WinUIAcrylic:
        // The veil lies in the composition tree, with the acrylic, since what the window paints into itself lies under
        // both.
        return Qt::transparent;
    case Material::DwmAcrylic:
        if (!dark) {
            auto color = background;
            color.setAlpha(0x73);
            return color;
        }
        // Dark acrylic already greys what is behind the window. A tint close to black dims it without greying it
        // further, so the colors behind the window still show.
        return QColor::fromRgbF(background.redF() * 0.3f, background.greenF() * 0.3f, background.blueF() * 0.3f, 0x60 / 255.0f);
    case Material::None:
        break;
    }
    return background;
}

}
