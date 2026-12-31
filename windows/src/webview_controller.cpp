#include "webview_controller.h"
#include "utils.h"

#include <wchar.h>
#include <winver.h>

#include <objbase.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#pragma comment( lib, "ole32.lib" )
#pragma comment( lib, "version.lib" )

namespace windows_plus {

namespace {

constexpr char kMethodChannelName[] = "widget_webview";
constexpr char kEventChannelName[] = "widget_webview/events";

/// 内置 Runtime 的注册表路径。
/// EBWebView 目录值保存在 ClientState 下，Clients 下只有 pv 版本号，
/// 两者不可混用（与 temp/webview/WebView.h 中的 kRegSubKey 保持一致）。
constexpr wchar_t kRegSubKey[] =
    L"SOFTWARE\\Microsoft\\EdgeUpdate\\ClientState\\"
    L"{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}";

/// 把 Dart 传入的 JSON 文本解析为 nlohmann::json，失败时返回 false
bool ParseJsonText( const std::string &text, nlohmann::json &out ) {
    if ( text.empty() ) {
        out = nlohmann::json::object();
        return true;
    }
    try {
        out = nlohmann::json::parse( text );
        return true;
    } catch ( const nlohmann::json::exception & ) {
        return false;
    }
}

/// 读取 JSON 对象里的字符串字段，字段缺失或类型不符时返回空串
///
/// 页面消息完全不可信，直接用 json::value() 遇到类型不符会抛异常。
std::string JsonString( const nlohmann::json &object, const char *key ) {
    if ( !object.is_object() ) {
        return std::string();
    }
    auto it = object.find( key );
    if ( it == object.end() || !it->is_string() ) {
        return std::string();
    }
    return it->get<std::string>();
}

/// 读取 JSON 对象里的整数字段，字段缺失或类型不符时返回 fallback
int JsonInt( const nlohmann::json &object, const char *key, int fallback ) {
    if ( !object.is_object() ) {
        return fallback;
    }
    auto it = object.find( key );
    if ( it == object.end() ) {
        return fallback;
    }
    if ( it->is_number_integer() ) {
        return it->get<int>();
    }
    if ( it->is_number_float() ) {
        return static_cast<int>( it->get<double>() );
    }
    return fallback;
}

// ── IStream 与 HTTP 头辅助 ──────────────────────────────────

/// 单次读取请求体 / 响应体的上限（30 MB）
///
/// 超限部分会被截断，避免视频等超大二进制资源经平台通道传输时占用过多内存。
constexpr std::size_t kMaxCapturedBodyBytes = 30u * 1024u * 1024u;

/// 读取 IStream 的全部内容，失败或为空时返回空串
std::string ReadStreamAll( IStream *stream ) {
    if ( !stream ) {
        return {};
    }
    STATSTG stat = {};
    if ( FAILED( stream->Stat( &stat, STATFLAG_NONAME ) ) ||
         stat.cbSize.QuadPart <= 0 ) {
        return {};
    }
    std::size_t size = static_cast<std::size_t>( stat.cbSize.QuadPart );
    if ( size > kMaxCapturedBodyBytes ) {
        size = kMaxCapturedBodyBytes;
    }
    std::string content( size, '\0' );
    ULONG read = 0;
    if ( FAILED( stream->Read( content.data(),
                               static_cast<ULONG>( content.size() ), &read ) ) ) {
        return {};
    }
    content.resize( read );
    return content;
}

/// 把请求头集合转成 EncodableMap（键值均为 UTF-8）
flutter::EncodableMap RequestHeadersToMap(
    ICoreWebView2HttpRequestHeaders *headers ) {
    flutter::EncodableMap result;
    if ( !headers ) {
        return result;
    }
    ICoreWebView2HttpHeadersCollectionIterator *iterator = nullptr;
    if ( FAILED( headers->GetHeaders( L"", &iterator ) ) || !iterator ) {
        return result;
    }
    BOOL has_current = FALSE;
    iterator->get_HasCurrentHeader( &has_current );
    while ( has_current ) {
        LPWSTR name = nullptr;
        LPWSTR value = nullptr;
        iterator->GetCurrentHeader( &name, &value );
        if ( name && value ) {
            result[flutter::EncodableValue( Utf8FromWideString( name ) )] =
                flutter::EncodableValue( Utf8FromWideString( value ) );
        }
        if ( name ) {
            CoTaskMemFree( name );
        }
        if ( value ) {
            CoTaskMemFree( value );
        }
        BOOL has_next = FALSE;
        iterator->MoveNext( &has_next );
        has_current = has_next;
    }
    iterator->Release();
    return result;
}

/// 把响应头集合转成 EncodableMap（键值均为 UTF-8）
flutter::EncodableMap ResponseHeadersToMap(
    ICoreWebView2HttpResponseHeaders *headers ) {
    flutter::EncodableMap result;
    if ( !headers ) {
        return result;
    }
    ICoreWebView2HttpHeadersCollectionIterator *iterator = nullptr;
    if ( FAILED( headers->GetIterator( &iterator ) ) || !iterator ) {
        return result;
    }
    BOOL has_current = FALSE;
    iterator->get_HasCurrentHeader( &has_current );
    while ( has_current ) {
        LPWSTR name = nullptr;
        LPWSTR value = nullptr;
        iterator->GetCurrentHeader( &name, &value );
        if ( name && value ) {
            result[flutter::EncodableValue( Utf8FromWideString( name ) )] =
                flutter::EncodableValue( Utf8FromWideString( value ) );
        }
        if ( name ) {
            CoTaskMemFree( name );
        }
        if ( value ) {
            CoTaskMemFree( value );
        }
        BOOL has_next = FALSE;
        iterator->MoveNext( &has_next );
        has_current = has_next;
    }
    iterator->Release();
    return result;
}

/// 把 Dart 传入的响应头 Map 解析成键值对列表
std::vector<std::pair<std::string, std::string>> ParseHeaders(
    const flutter::EncodableMap &map, const char *key ) {
    std::vector<std::pair<std::string, std::string>> result;
    const flutter::EncodableValue *value = FindArg( map, key );
    if ( !value ) {
        return result;
    }
    const auto *headers = std::get_if<flutter::EncodableMap>( value );
    if ( !headers ) {
        return result;
    }
    for ( const auto &entry : *headers ) {
        const auto *name = std::get_if<std::string>( &entry.first );
        const auto *header_value = std::get_if<std::string>( &entry.second );
        if ( name && header_value ) {
            result.emplace_back( *name, *header_value );
        }
    }
    return result;
}

/// 把 Dart 传入的字节数组（Uint8List）解析成字节容器
std::vector<uint8_t> ParseBytes( const flutter::EncodableMap &map,
                                 const char *key ) {
    const flutter::EncodableValue *value = FindArg( map, key );
    if ( !value ) {
        return {};
    }
    if ( const auto *bytes = std::get_if<std::vector<uint8_t>>( value ) ) {
        return *bytes;
    }
    return {};
}

// ── 共享 Runtime 状态（进程内所有实例共用） ─────────────────

std::mutex g_state_mutex;
int g_ole_count = 0;
int g_dll_count = 0;
HMODULE g_shared_dll = nullptr;
CreateEnvFn g_shared_create_env_fn = nullptr;
CreateEnvInternalFn g_shared_create_env_internal_fn = nullptr;
WebViewRuntimeType g_shared_runtime_type = WebViewRuntimeType::Installed;
std::wstring g_runtime_version;

// ── COM 回调处理器 ──────────────────────────────────────────

template <typename IHandler, REFIID iid>
class ComHandlerBase : public IHandler {
public:
    ComHandlerBase() : ref_( 1 ) {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface( REFIID riid, void **ppv ) override {
        if ( !ppv ) {
            return E_POINTER;
        }
        if ( IsEqualIID( riid, iid ) || IsEqualIID( riid, IID_IUnknown ) ) {
            *ppv = static_cast<IHandler *>( this );
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return ++ref_;
    }

    ULONG STDMETHODCALLTYPE Release() override {
        ULONG count = --ref_;
        if ( count == 0 ) {
            delete this;
        }
        return count;
    }

protected:
    // 通过基类指针 delete 时必须为虚析构，否则 MSVC 会以 C5205 告警拒绝编译
    virtual ~ComHandlerBase() = default;

    std::atomic<ULONG> ref_;
};

class EnvCompletedHandler
    : public ComHandlerBase<
          ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
          IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler> {
public:
    using Callback = std::function<void( HRESULT, ICoreWebView2Environment * )>;

    explicit EnvCompletedHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke( HRESULT hr,
                                      ICoreWebView2Environment *env ) override {
        Callback callback = std::move( callback_ );
        callback_ = nullptr;
        if ( callback ) {
            callback( hr, env );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class CtrlCompletedHandler
    : public ComHandlerBase<
          ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
          IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler> {
public:
    using Callback = std::function<void( HRESULT, ICoreWebView2Controller * )>;

    explicit CtrlCompletedHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke( HRESULT hr,
                                      ICoreWebView2Controller *ctrl ) override {
        Callback callback = std::move( callback_ );
        callback_ = nullptr;
        if ( callback ) {
            callback( hr, ctrl );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class NavCompletedHandler
    : public ComHandlerBase<ICoreWebView2NavigationCompletedEventHandler,
                            IID_ICoreWebView2NavigationCompletedEventHandler> {
public:
    using Callback = std::function<void( ICoreWebView2 *,
                                         ICoreWebView2NavigationCompletedEventArgs * )>;

    explicit NavCompletedHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke(
        ICoreWebView2 *sender,
        ICoreWebView2NavigationCompletedEventArgs *args ) override {
        if ( callback_ ) {
            callback_( sender, args );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class NavStartingHandler
    : public ComHandlerBase<ICoreWebView2NavigationStartingEventHandler,
                            IID_ICoreWebView2NavigationStartingEventHandler> {
public:
    using Callback = std::function<void( ICoreWebView2 *,
                                         ICoreWebView2NavigationStartingEventArgs * )>;

    explicit NavStartingHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke(
        ICoreWebView2 *sender,
        ICoreWebView2NavigationStartingEventArgs *args ) override {
        if ( callback_ ) {
            callback_( sender, args );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class MsgReceivedHandler
    : public ComHandlerBase<ICoreWebView2WebMessageReceivedEventHandler,
                            IID_ICoreWebView2WebMessageReceivedEventHandler> {
public:
    using Callback = std::function<void( ICoreWebView2 *,
                                         ICoreWebView2WebMessageReceivedEventArgs * )>;

    explicit MsgReceivedHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke(
        ICoreWebView2 *sender,
        ICoreWebView2WebMessageReceivedEventArgs *args ) override {
        if ( callback_ ) {
            callback_( sender, args );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class DocTitleChangedHandler
    : public ComHandlerBase<ICoreWebView2DocumentTitleChangedEventHandler,
                            IID_ICoreWebView2DocumentTitleChangedEventHandler> {
public:
    using Callback = std::function<void( ICoreWebView2 *, IUnknown * )>;

    explicit DocTitleChangedHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke( ICoreWebView2 *sender,
                                      IUnknown *args ) override {
        if ( callback_ ) {
            callback_( sender, args );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class WinCloseRequestedHandler
    : public ComHandlerBase<ICoreWebView2WindowCloseRequestedEventHandler,
                            IID_ICoreWebView2WindowCloseRequestedEventHandler> {
public:
    using Callback = std::function<void( ICoreWebView2 *, IUnknown * )>;

    explicit WinCloseRequestedHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke( ICoreWebView2 *sender,
                                      IUnknown *args ) override {
        if ( callback_ ) {
            callback_( sender, args );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class NewWindowRequestedHandler
    : public ComHandlerBase<ICoreWebView2NewWindowRequestedEventHandler,
                            IID_ICoreWebView2NewWindowRequestedEventHandler> {
public:
    using Callback = std::function<void( ICoreWebView2 *,
                                         ICoreWebView2NewWindowRequestedEventArgs * )>;

    explicit NewWindowRequestedHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke(
        ICoreWebView2 *sender,
        ICoreWebView2NewWindowRequestedEventArgs *args ) override {
        if ( callback_ ) {
            callback_( sender, args );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class WebResourceRequestedHandler
    : public ComHandlerBase<
          ICoreWebView2WebResourceRequestedEventHandler,
          IID_ICoreWebView2WebResourceRequestedEventHandler> {
public:
    using Callback =
        std::function<void( ICoreWebView2WebResourceRequestedEventArgs * )>;

    explicit WebResourceRequestedHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke(
        ICoreWebView2 *,
        ICoreWebView2WebResourceRequestedEventArgs *args ) override {
        if ( callback_ ) {
            callback_( args );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class WebResourceResponseReceivedHandler
    : public ComHandlerBase<
          ICoreWebView2WebResourceResponseReceivedEventHandler,
          IID_ICoreWebView2WebResourceResponseReceivedEventHandler> {
public:
    using Callback = std::function<void(
        ICoreWebView2WebResourceResponseReceivedEventArgs * )>;

    explicit WebResourceResponseReceivedHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke(
        ICoreWebView2 *,
        ICoreWebView2WebResourceResponseReceivedEventArgs *args ) override {
        if ( callback_ ) {
            callback_( args );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class ResponseContentHandler
    : public ComHandlerBase<
          ICoreWebView2WebResourceResponseViewGetContentCompletedHandler,
          IID_ICoreWebView2WebResourceResponseViewGetContentCompletedHandler> {
public:
    using Callback = std::function<void( HRESULT, IStream * )>;

    explicit ResponseContentHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke( HRESULT hr, IStream *stream ) override {
        Callback callback = std::move( callback_ );
        callback_ = nullptr;
        if ( callback ) {
            callback( hr, stream );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class ExecScriptHandler
    : public ComHandlerBase<ICoreWebView2ExecuteScriptCompletedHandler,
                            IID_ICoreWebView2ExecuteScriptCompletedHandler> {
public:
    using Callback = std::function<void( HRESULT, LPCWSTR )>;

    explicit ExecScriptHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke( HRESULT hr, LPCWSTR result ) override {
        Callback callback = std::move( callback_ );
        callback_ = nullptr;
        if ( callback ) {
            callback( hr, result );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class AddScriptHandler
    : public ComHandlerBase<
          ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler,
          IID_ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler> {
public:
    using Callback = std::function<void( HRESULT, LPCWSTR )>;

    explicit AddScriptHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke( HRESULT hr, LPCWSTR result ) override {
        Callback callback = std::move( callback_ );
        callback_ = nullptr;
        if ( callback ) {
            callback( hr, result );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class FrameCreatedHandler
    : public ComHandlerBase<ICoreWebView2FrameCreatedEventHandler,
                            IID_ICoreWebView2FrameCreatedEventHandler> {
public:
    using Callback = std::function<void( ICoreWebView2 *,
                                         ICoreWebView2FrameCreatedEventArgs * )>;

    explicit FrameCreatedHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke(
        ICoreWebView2 *sender,
        ICoreWebView2FrameCreatedEventArgs *args ) override {
        if ( callback_ ) {
            callback_( sender, args );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class FrameMsgReceivedHandler
    : public ComHandlerBase<ICoreWebView2FrameWebMessageReceivedEventHandler,
                            IID_ICoreWebView2FrameWebMessageReceivedEventHandler> {
public:
    using Callback = std::function<void( ICoreWebView2Frame *,
                                         ICoreWebView2WebMessageReceivedEventArgs * )>;

    explicit FrameMsgReceivedHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke(
        ICoreWebView2Frame *sender,
        ICoreWebView2WebMessageReceivedEventArgs *args ) override {
        if ( callback_ ) {
            callback_( sender, args );
        }
        return S_OK;
    }

private:
    Callback callback_;
};

class FrameDestroyedHandler
    : public ComHandlerBase<ICoreWebView2FrameDestroyedEventHandler,
                            IID_ICoreWebView2FrameDestroyedEventHandler> {
public:
    using Callback = std::function<void( ICoreWebView2Frame *, IUnknown * )>;

    explicit FrameDestroyedHandler( Callback callback )
        : callback_( std::move( callback ) ) {
    }

    HRESULT STDMETHODCALLTYPE Invoke( ICoreWebView2Frame *sender,
                                      IUnknown *args ) override {
        // 回调中可能释放对 handler 的最后一个引用，先自持一份避免执行期间被销毁
        AddRef();
        if ( callback_ ) {
            callback_( sender, args );
        }
        Release();
        return S_OK;
    }

private:
    Callback callback_;
};

class EnvOptionsHandler : public ICoreWebView2EnvironmentOptions {
public:
    EnvOptionsHandler( const std::wstring &arguments,
                       const std::wstring &target_version )
        : arguments_( arguments ),
          target_version_( target_version.empty() ? L"1.0.0.0"
                                                  : target_version ) {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface( REFIID riid, void **ppv ) override {
        if ( !ppv ) {
            return E_POINTER;
        }
        if ( IsEqualIID( riid, IID_ICoreWebView2EnvironmentOptions ) ||
             IsEqualIID( riid, IID_IUnknown ) ) {
            *ppv = static_cast<ICoreWebView2EnvironmentOptions *>( this );
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return ++ref_;
    }

    ULONG STDMETHODCALLTYPE Release() override {
        ULONG count = --ref_;
        if ( count == 0 ) {
            delete this;
        }
        return count;
    }

    HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(
        LPWSTR *value ) override {
        if ( !value ) {
            return E_POINTER;
        }
        *value = static_cast<LPWSTR>(
            CoTaskMemAlloc( ( arguments_.size() + 1 ) * sizeof( wchar_t ) ) );
        if ( !*value ) {
            return E_OUTOFMEMORY;
        }
        wcscpy_s( *value, arguments_.size() + 1, arguments_.c_str() );
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(
        LPCWSTR value ) override {
        arguments_ = value ? value : L"";
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_Language( LPWSTR *value ) override {
        if ( !value ) {
            return E_POINTER;
        }
        *value = nullptr;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE put_Language( LPCWSTR ) override {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(
        LPWSTR *value ) override {
        if ( !value ) {
            return E_POINTER;
        }
        *value = static_cast<LPWSTR>(
            CoTaskMemAlloc( ( target_version_.size() + 1 ) * sizeof( wchar_t ) ) );
        if ( !*value ) {
            return E_OUTOFMEMORY;
        }
        wcscpy_s( *value, target_version_.size() + 1, target_version_.c_str() );
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(
        LPCWSTR value ) override {
        target_version_ = value ? value : L"";
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(
        BOOL *value ) override {
        if ( !value ) {
            return E_POINTER;
        }
        *value = FALSE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(
        BOOL ) override {
        return S_OK;
    }

private:
    // 同上：Release 中通过接口指针 delete 自身，析构必须为虚函数
    virtual ~EnvOptionsHandler() = default;

    std::atomic<ULONG> ref_{ 1 };
    std::wstring arguments_;
    std::wstring target_version_;
};

// ── 注册表与文件版本辅助 ────────────────────────────────────

std::wstring QueryRegString( HKEY root, const wchar_t *sub_key,
                             const wchar_t *value_name ) {
    HKEY key = nullptr;
    LONG status =
        RegOpenKeyExW( root, sub_key, 0, KEY_READ | KEY_WOW64_32KEY, &key );
    if ( status != ERROR_SUCCESS ) {
        return {};
    }

    DWORD data_size = 0;
    status = RegQueryValueExW( key, value_name, nullptr, nullptr, nullptr,
                               &data_size );
    if ( status != ERROR_SUCCESS && status != ERROR_MORE_DATA ) {
        RegCloseKey( key );
        return {};
    }

    std::wstring result( data_size / sizeof( wchar_t ), L'\0' );
    status = RegQueryValueExW( key, value_name, nullptr, nullptr,
                               reinterpret_cast<LPBYTE>( &result[0] ),
                               &data_size );
    RegCloseKey( key );

    if ( status != ERROR_SUCCESS ) {
        return {};
    }

    while ( !result.empty() && result.back() == L'\0' ) {
        result.pop_back();
    }
    return result;
}

std::wstring FileVersionString( const std::wstring &path ) {
    DWORD size = GetFileVersionInfoSizeW( path.c_str(), nullptr );
    if ( size == 0 ) {
        return {};
    }

    std::vector<BYTE> buffer( size );
    if ( !GetFileVersionInfoW( path.c_str(), 0, size, buffer.data() ) ) {
        return {};
    }

    VS_FIXEDFILEINFO *info = nullptr;
    UINT info_length = 0;
    if ( !VerQueryValueW( buffer.data(), L"\\",
                          reinterpret_cast<LPVOID *>( &info ), &info_length ) ||
         !info ) {
        return {};
    }

    wchar_t version[64];
    swprintf_s( version, L"%d.%d.%d.%d",
                static_cast<int>( ( info->dwFileVersionMS >> 16 ) & 0xFFFFu ),
                static_cast<int>( info->dwFileVersionMS & 0xFFFFu ),
                static_cast<int>( ( info->dwFileVersionLS >> 16 ) & 0xFFFFu ),
                static_cast<int>( info->dwFileVersionLS & 0xFFFFu ) );
    return version;
}

} // namespace

// ══════════════════════════════════════════════════════════════
//  WebViewConfig
// ══════════════════════════════════════════════════════════════

WebViewConfig WebViewConfig::FromEncodableMap(
    const flutter::EncodableMap &map ) {
    WebViewConfig config;
    config.browser_path = GetStringArg( map, "browserPath" );
    config.user_data_dir = GetStringArg( map, "userDataDir" );
    config.initial_url = GetStringArg( map, "initialUrl" );
    config.additional_browser_arguments =
        GetStringArg( map, "additionalBrowserArguments" );
    config.disable_web_security =
        GetBoolArg( map, "disableWebSecurity", config.disable_web_security );
    config.dev_tools_enabled =
        GetBoolArg( map, "devToolsEnabled", config.dev_tools_enabled );
    config.console_enabled =
        GetBoolArg( map, "consoleEnabled", config.console_enabled );
    config.status_bar_enabled =
        GetBoolArg( map, "statusBarEnabled", config.status_bar_enabled );
    config.default_context_menus_enabled =
        GetBoolArg( map, "defaultContextMenusEnabled",
                    config.default_context_menus_enabled );
    config.zoom_control_enabled =
        GetBoolArg( map, "zoomControlEnabled", config.zoom_control_enabled );
    config.script_enabled =
        GetBoolArg( map, "scriptEnabled", config.script_enabled );
    config.web_message_enabled =
        GetBoolArg( map, "webMessageEnabled", config.web_message_enabled );
    config.transparent_background =
        GetBoolArg( map, "transparentBackground", config.transparent_background );
    return config;
}

// ══════════════════════════════════════════════════════════════
//  WebViewInstance 生命周期
// ══════════════════════════════════════════════════════════════

WebViewInstance::WebViewInstance( int64_t id, HWND view_hwnd,
                                  EventEmitter emitter )
    : id_( id ), view_hwnd_( view_hwnd ), emitter_( std::move( emitter ) ) {
}

WebViewInstance::~WebViewInstance() {
    Dispose();
}

// ── 宿主容器窗口 ────────────────────────────────────────────

namespace {

constexpr wchar_t kHostClassName[] = L"windows_plus_webview_host";

/// 容器窗口的底色，仅在 WebView2 首帧到达前可见
HBRUSH HostBackgroundBrush( bool transparent ) {
    static HBRUSH white = CreateSolidBrush( RGB( 255, 255, 255 ) );
    static HBRUSH black = CreateSolidBrush( RGB( 0, 0, 0 ) );
    return transparent ? black : white;
}

} // namespace

LRESULT CALLBACK WebViewInstance::HostWndProc( HWND hwnd, UINT message,
                                               WPARAM wparam, LPARAM lparam ) {
    auto *self = reinterpret_cast<WebViewInstance *>(
        GetWindowLongPtrW( hwnd, GWLP_USERDATA ) );

    switch ( message ) {
    case WM_NCCREATE: {
        auto *create = reinterpret_cast<CREATESTRUCTW *>( lparam );
        SetWindowLongPtrW( hwnd, GWLP_USERDATA,
                           reinterpret_cast<LONG_PTR>( create->lpCreateParams ) );
        return TRUE;
    }
    case WM_ERASEBKGND:
        // 容器本身不绘制内容，只铺底色，避免与 WebView 首帧之间出现杂色
        if ( self ) {
            HDC dc = reinterpret_cast<HDC>( wparam );
            RECT client = {};
            GetClientRect( hwnd, &client );
            FillRect( dc, &client,
                      HostBackgroundBrush( self->config_.transparent_background ) );
        }
        return 1;
    case WM_NCHITTEST:
        // 命中测试返回 HTTRANSPARENT 时消息继续传给同线程的下层窗口，
        // 与 WS_EX_TRANSPARENT 组合可确保容器自身不吞掉鼠标事件
        if ( self && self->click_through_ ) {
            return HTTRANSPARENT;
        }
        break;
    case WM_SIZE:
        // 只更新 WebView 的边界，不再移动容器自身，避免 SetWindowPos 递归
        if ( self && self->controller_ && self->created_ ) {
            self->ApplyControllerBounds();
        }
        return 0;
    case WM_DESTROY:
        SetWindowLongPtrW( hwnd, GWLP_USERDATA, 0 );
        return 0;
    default:
        break;
    }
    return DefWindowProcW( hwnd, message, wparam, lparam );
}

bool WebViewInstance::CreateHostWindow() {
    if ( host_hwnd_ ) {
        return true;
    }
    if ( !view_hwnd_ || !IsWindow( view_hwnd_ ) ) {
        return false;
    }

    static std::mutex class_mutex;
    static bool class_registered = false;
    {
        std::lock_guard<std::mutex> lock( class_mutex );
        if ( !class_registered ) {
            WNDCLASSEXW wc = {};
            wc.cbSize = sizeof( wc );
            wc.style = CS_HREDRAW | CS_VREDRAW;
            wc.lpfnWndProc = &WebViewInstance::HostWndProc;
            wc.hInstance = GetModuleHandleW( nullptr );
            wc.hCursor = LoadCursorW( nullptr, IDC_ARROW );
            wc.lpszClassName = kHostClassName;
            // 背景留空：容器本身不绘制，避免与 WebView 首帧之间出现白块
            wc.hbrBackground = nullptr;
            if ( !RegisterClassExW( &wc ) &&
                 GetLastError() != ERROR_CLASS_ALREADY_EXISTS ) {
                return false;
            }
            class_registered = true;
        }
    }

    RECT bounds = { Scale( logical_bounds_.left ), Scale( logical_bounds_.top ),
                    Scale( logical_bounds_.right ),
                    Scale( logical_bounds_.bottom ) };
    if ( !has_bounds_ ) {
        bounds = { 0, 0, 0, 0 };
    }

    // 容器挂在 Flutter 视图下：作为其子窗口，天然位于 Flutter 内容之上，
    // 且随视图一起移动，不会出现被 FlutterView 压到下方的问题。
    HWND host = CreateWindowExW(
        0, kHostClassName, L"", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
        bounds.left, bounds.top, bounds.right - bounds.left,
        bounds.bottom - bounds.top, view_hwnd_, nullptr,
        GetModuleHandleW( nullptr ), this );
    if ( !host ) {
        return false;
    }

    host_hwnd_ = host;
    parent_hwnd_ = host;

    if ( visible_ ) {
        ShowWindow( host, SW_SHOWNOACTIVATE );
    }
    // 裁剪与穿透可能在容器创建之前就已下发，这里补应用一次
    ApplyClip();
    ApplyClickThrough();
    return true;
}

void WebViewInstance::DestroyHostWindow() {
    if ( !host_hwnd_ ) {
        return;
    }
    HWND host = host_hwnd_;
    host_hwnd_ = nullptr;
    parent_hwnd_ = nullptr;
    // 区域随窗口一起销毁，重建容器后需要重新应用
    clip_applied_ = false;
    applied_clip_ = {};
    if ( IsWindow( host ) ) {
        DestroyWindow( host );
    }
}

void WebViewInstance::ApplyHostBounds() {
    if ( !host_hwnd_ || !has_bounds_ ) {
        return;
    }
    RECT bounds = { Scale( logical_bounds_.left ), Scale( logical_bounds_.top ),
                    Scale( logical_bounds_.right ),
                    Scale( logical_bounds_.bottom ) };
    int width = bounds.right - bounds.left;
    int height = bounds.bottom - bounds.top;
    if ( width < 0 ) {
        width = 0;
    }
    if ( height < 0 ) {
        height = 0;
    }

    // 尺寸为 0 时直接隐藏，避免 WebView2 收到非法边界
    if ( width == 0 || height == 0 ) {
        ShowWindow( host_hwnd_, SW_HIDE );
    } else if ( visible_ ) {
        ShowWindow( host_hwnd_, SW_SHOWNOACTIVATE );
    }

    SetWindowPos( host_hwnd_, nullptr, bounds.left, bounds.top, width, height,
                  SWP_NOACTIVATE | SWP_NOZORDER );

    // 区域坐标相对窗口自身，窗口移动后无需重设；尺寸变化时重新同步一次
    ApplyClip();
}

void WebViewInstance::SetClipRect( bool has_clip, int x, int y, int width,
                                   int height ) {
    if ( width < 0 ) {
        width = 0;
    }
    if ( height < 0 ) {
        height = 0;
    }
    has_clip_ = has_clip;
    clip_rect_.left = x;
    clip_rect_.top = y;
    clip_rect_.right = x + width;
    clip_rect_.bottom = y + height;
    ApplyClip();
}

void WebViewInstance::ApplyClip() {
    if ( !host_hwnd_ ) {
        return;
    }

    // 未设置裁剪：撤销区域，恢复完整窗口
    if ( !has_clip_ ) {
        if ( clip_applied_ ) {
            SetWindowRgn( host_hwnd_, nullptr, TRUE );
            clip_applied_ = false;
            applied_clip_ = {};
        }
        return;
    }

    RECT physical = { Scale( clip_rect_.left ), Scale( clip_rect_.top ),
                      Scale( clip_rect_.right ),
                      Scale( clip_rect_.bottom ) };
    if ( clip_applied_ && EqualRect( &applied_clip_, &physical ) ) {
        return;
    }

    // 空区域同样交给窗口区域处理：窗口不绘制、不参与鼠标命中，
    // 但不会改变 visible_ 状态，裁剪恢复后无需重新显示
    HRGN region = CreateRectRgn( physical.left, physical.top, physical.right,
                                 physical.bottom );
    if ( !region ) {
        return;
    }
    // 设置成功后区域句柄归系统所有，不能再 DeleteObject
    if ( SetWindowRgn( host_hwnd_, region, TRUE ) == 0 ) {
        DeleteObject( region );
        return;
    }
    clip_applied_ = true;
    applied_clip_ = physical;
}

bool WebViewInstance::Create( const WebViewConfig &config,
                              CreateCallback on_created ) {
    create_error_.clear();

    if ( creating_ || created_ || !view_hwnd_ ) {
        SetCreateError( "invalid_argument", E_INVALIDARG );
        return false;
    }

    {
        std::lock_guard<std::mutex> lock( g_state_mutex );
        if ( g_ole_count == 0 ) {
            OleInitialize( nullptr );
        }
        g_ole_count++;
        ole_initialized_ = true;
    }

    config_ = config;

    if ( !CreateHostWindow() ) {
        SetCreateError( "create_host_window", HRESULT_FROM_WIN32( GetLastError() ) );
        Dispose();
        return false;
    }

    if ( !LoadWebView2() ) {
        SetCreateError( "load_runtime",
                        HRESULT_FROM_WIN32( ERROR_MOD_NOT_FOUND ) );
        Dispose();
        return false;
    }

    std::wstring browser_path = WideFromUtf8String( config_.browser_path );
    std::wstring user_data_dir = WideFromUtf8String( config_.user_data_dir );
    if ( user_data_dir.empty() ) {
        wchar_t exe_path[MAX_PATH] = {};
        GetModuleFileNameW( nullptr, exe_path, MAX_PATH );
        std::wstring exe_dir( exe_path );
        size_t pos = exe_dir.find_last_of( L"\\/" );
        if ( pos != std::wstring::npos ) {
            exe_dir.resize( pos );
        }
        user_data_dir = exe_dir + L"\\windows_plus_webview";
    }

    std::wstring arguments;
    if ( config_.disable_web_security ) {
        arguments = L"--disable-web-security";
    }
    if ( !config_.additional_browser_arguments.empty() ) {
        if ( !arguments.empty() ) {
            arguments += L" ";
        }
        arguments += WideFromUtf8String( config_.additional_browser_arguments );
    }

    ICoreWebView2EnvironmentOptions *options = nullptr;
    if ( !arguments.empty() ) {
        options = new EnvOptionsHandler( arguments, RuntimeVersion() );
    }

    creating_ = true;
    create_callback_ = std::move( on_created );

    std::shared_ptr<std::atomic<bool>> alive = alive_;
    auto *env_handler = new EnvCompletedHandler(
        [this, alive]( HRESULT hr, ICoreWebView2Environment *env ) {
            if ( !alive->load() ) {
                return;
            }
            OnEnvCompleted( hr, env );
        } );

    PCWSTR browser_path_ptr =
        browser_path.empty() ? nullptr : browser_path.c_str();
    PCWSTR user_data_dir_ptr = user_data_dir.c_str();

    HRESULT hr = E_FAIL;
    if ( create_env_fn_ ) {
        hr = create_env_fn_( browser_path_ptr, user_data_dir_ptr, options,
                             env_handler );
    } else if ( create_env_internal_fn_ ) {
        const int runtime_type =
            runtime_type_ == WebViewRuntimeType::Embedded ? 1 : 0;
        hr = create_env_internal_fn_( true, runtime_type, user_data_dir_ptr,
                                      options, env_handler );
    }

    if ( options ) {
        options->Release();
    }

    if ( FAILED( hr ) ) {
        delete env_handler;
        SetCreateError( "create_environment", hr );
        creating_ = false;
        create_callback_ = nullptr;
        DestroyHostWindow();
        return false;
    }

    return true;
}

void WebViewInstance::Dispose() {
    alive_->store( false );

    UnregisterEventHandlers();

    // 销毁前必须放行所有挂起的请求，否则 WebView2 会一直等待
    ReleasePendingRequests();

    // 等待 Dart 回应的 JS 调用已无意义，释放持有的 frame 引用
    {
        std::map<std::string, PendingNativeCall> pending;
        {
            std::lock_guard<std::mutex> lock( native_calls_mutex_ );
            pending.swap( pending_native_calls_ );
        }
        for ( auto &entry : pending ) {
            if ( entry.second.frame ) {
                entry.second.frame->Release();
            }
        }
    }

    {
        std::vector<ICoreWebView2Frame2 *> frames = SnapshotFrames();
        for ( auto *frame : frames ) {
            UnregisterFrame( frame );
        }
    }

    if ( webview_ ) {
        webview_->Release();
        webview_ = nullptr;
    }
    if ( settings_ ) {
        settings_->Release();
        settings_ = nullptr;
    }
    if ( controller_ ) {
        controller_->Close();
        controller_->Release();
        controller_ = nullptr;
    }
    if ( environment_ ) {
        environment_->Release();
        environment_ = nullptr;
    }

    creating_ = false;
    created_ = false;
    create_callback_ = nullptr;
    DestroyHostWindow();
    view_hwnd_ = nullptr;

    std::lock_guard<std::mutex> lock( g_state_mutex );
    if ( ole_initialized_ ) {
        ole_initialized_ = false;
        g_ole_count--;
        if ( g_ole_count <= 0 ) {
            OleUninitialize();
            g_ole_count = 0;
        }
    }
    if ( client_dll_ ) {
        client_dll_ = nullptr;
        create_env_fn_ = nullptr;
        create_env_internal_fn_ = nullptr;
        g_dll_count--;
        if ( g_dll_count <= 0 && g_shared_dll ) {
            FreeLibrary( g_shared_dll );
            g_shared_dll = nullptr;
            g_shared_create_env_fn = nullptr;
            g_shared_create_env_internal_fn = nullptr;
            g_dll_count = 0;
        }
    }
}

// ══════════════════════════════════════════════════════════════
//  Runtime 加载
// ══════════════════════════════════════════════════════════════

std::wstring WebViewInstance::MakeClientDllPath(
    const std::wstring &dir ) const {
    std::wstring path = dir;
    if ( !path.empty() && path.back() != L'\\' && path.back() != L'/' ) {
        path += L'\\';
    }
    path += L"EBWebView\\";
#if defined( _M_X64 ) || defined( __x86_64__ )
    path += L"x64";
#elif defined( _M_IX86 ) || defined( __i386__ )
    path += L"x86";
#elif defined( _M_ARM64 ) || defined( __aarch64__ )
    path += L"arm64";
#else
    path += L"x64";
#endif
    path += L"\\EmbeddedBrowserWebView.dll";
    return path;
}

WebViewInstance::ClientInfo WebViewInstance::FindInstalledClient(
    bool system ) const {
    const std::wstring ebwebview =
        QueryRegString( system ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER,
                        kRegSubKey, L"EBWebView" );
    if ( ebwebview.empty() ) {
        return {};
    }

    std::wstring dll_path = MakeClientDllPath( ebwebview );
    if ( GetFileAttributesW( dll_path.c_str() ) == INVALID_FILE_ATTRIBUTES ) {
        return {};
    }

    ClientInfo info;
    info.found = true;
    info.dll_path = std::move( dll_path );
    info.runtime_type = WebViewRuntimeType::Installed;
    return info;
}

WebViewInstance::ClientInfo WebViewInstance::FindEmbeddedClient(
    const std::wstring &dir ) const {
    std::wstring dll_path = MakeClientDllPath( dir );
    if ( GetFileAttributesW( dll_path.c_str() ) == INVALID_FILE_ATTRIBUTES ) {
        return {};
    }

    ClientInfo info;
    info.found = true;
    info.dll_path = std::move( dll_path );
    info.runtime_type = WebViewRuntimeType::Embedded;
    return info;
}

bool WebViewInstance::TryLoadViaWebView2Loader() {
    std::lock_guard<std::mutex> lock( g_state_mutex );
    if ( g_shared_dll && g_shared_create_env_fn ) {
        client_dll_ = g_shared_dll;
        create_env_fn_ = g_shared_create_env_fn;
        create_env_internal_fn_ = nullptr;
        g_dll_count++;
        return true;
    }

    HMODULE dll = LoadLibraryW( L"WebView2Loader.dll" );
    if ( !dll ) {
        return false;
    }

    CreateEnvFn fn = reinterpret_cast<CreateEnvFn>(
        GetProcAddress( dll, "CreateCoreWebView2EnvironmentWithOptions" ) );
    if ( !fn ) {
        FreeLibrary( dll );
        return false;
    }

    g_shared_dll = dll;
    g_shared_create_env_fn = fn;
    g_shared_create_env_internal_fn = nullptr;
    client_dll_ = dll;
    create_env_fn_ = fn;
    create_env_internal_fn_ = nullptr;
    g_dll_count++;
    return true;
}

bool WebViewInstance::TryLoadBuiltin() {
    std::lock_guard<std::mutex> lock( g_state_mutex );
    if ( g_shared_dll && g_shared_create_env_internal_fn ) {
        client_dll_ = g_shared_dll;
        create_env_fn_ = nullptr;
        create_env_internal_fn_ = g_shared_create_env_internal_fn;
        runtime_type_ = g_shared_runtime_type;
        g_dll_count++;
        return true;
    }

    ClientInfo client;
    if ( !config_.browser_path.empty() ) {
        client = FindEmbeddedClient( WideFromUtf8String( config_.browser_path ) );
    }
    if ( !client.found ) {
        client = FindInstalledClient( false );
    }
    if ( !client.found ) {
        client = FindInstalledClient( true );
    }
    if ( !client.found ) {
        return false;
    }

    HMODULE dll = LoadLibraryW( client.dll_path.c_str() );
    if ( !dll ) {
        return false;
    }

    CreateEnvInternalFn fn = reinterpret_cast<CreateEnvInternalFn>(
        GetProcAddress( dll, "CreateWebViewEnvironmentWithOptionsInternal" ) );
    if ( !fn ) {
        FreeLibrary( dll );
        return false;
    }

    g_shared_dll = dll;
    g_shared_create_env_fn = nullptr;
    g_shared_create_env_internal_fn = fn;
    g_shared_runtime_type = client.runtime_type;
    g_runtime_version = FileVersionString( client.dll_path );

    client_dll_ = dll;
    create_env_fn_ = nullptr;
    create_env_internal_fn_ = fn;
    runtime_type_ = client.runtime_type;
    g_dll_count++;
    return true;
}

bool WebViewInstance::LoadWebView2() {
    if ( create_env_fn_ || create_env_internal_fn_ ) {
        return true;
    }
    if ( TryLoadViaWebView2Loader() ) {
        return true;
    }
    return TryLoadBuiltin();
}

std::wstring WebViewInstance::RuntimeVersion() const {
    std::lock_guard<std::mutex> lock( g_state_mutex );
    return g_runtime_version;
}

// ══════════════════════════════════════════════════════════════
//  创建流程
// ══════════════════════════════════════════════════════════════

void WebViewInstance::OnEnvCompleted( HRESULT hr,
                                      ICoreWebView2Environment *env ) {
    if ( FAILED( hr ) || !env ) {
        SetCreateError( "environment_completed", hr );
        FinishCreate( false );
        return;
    }

    environment_ = env;
    environment_->AddRef();

    std::shared_ptr<std::atomic<bool>> alive = alive_;
    auto *ctrl_handler = new CtrlCompletedHandler(
        [this, alive]( HRESULT result, ICoreWebView2Controller *ctrl ) {
            if ( !alive->load() ) {
                return;
            }
            OnControllerCompleted( result, ctrl );
        } );
    environment_->CreateCoreWebView2Controller( parent_hwnd_, ctrl_handler );
    ctrl_handler->Release();
}

void WebViewInstance::OnControllerCompleted(
    HRESULT hr, ICoreWebView2Controller *controller ) {
    if ( FAILED( hr ) || !controller ) {
        SetCreateError( "controller_completed", hr );
        FinishCreate( false );
        return;
    }

    controller_ = controller;
    controller_->AddRef();

    ICoreWebView2 *webview = nullptr;
    controller_->get_CoreWebView2( &webview );
    if ( !webview ) {
        FinishCreate( false );
        return;
    }
    webview_ = webview;

    ICoreWebView2Settings *settings = nullptr;
    webview_->get_Settings( &settings );
    settings_ = settings;

    ApplySettings();

    created_ = true;
    RegisterEventHandlers();
    // 过滤器必须在首次导航之前生效，否则初始页面请求无法被拦截
    ApplyPendingFilters();
    InjectConsoleInterceptor();
    // 创建前登记过的绑定同样要在首次导航前注入
    {
        const std::vector<std::string> names = GetBoundNames();
        if ( !names.empty() ) {
            InjectBindings( names );
        }
    }

    controller_->put_IsVisible( visible_ ? TRUE : FALSE );
    ApplyBounds();
    // WebView2 的子窗口在控制器就绪后才创建，穿透状态需要在此补应用一次
    ApplyClickThrough();

    if ( !config_.initial_url.empty() ) {
        Navigate( config_.initial_url );
    }

    FinishCreate( true );
}

void WebViewInstance::FinishCreate( bool success ) {
    creating_ = false;
    CreateCallback callback = std::move( create_callback_ );
    create_callback_ = nullptr;
    if ( callback ) {
        callback( success );
    }
}

void WebViewInstance::SetCreateError( const char *stage, HRESULT hr ) {
    char buffer[128];
    sprintf_s( buffer, "%s hr=0x%08X", stage,
               static_cast<unsigned int>( hr ) );
    create_error_ = buffer;
}

void WebViewInstance::ApplySettings() {
    if ( !settings_ ) {
        return;
    }

    const WebViewConfig &config = config_;
    settings_->put_IsScriptEnabled( config.script_enabled ? TRUE : FALSE );
    settings_->put_IsWebMessageEnabled( config.web_message_enabled ? TRUE
                                                                   : FALSE );
    settings_->put_AreDevToolsEnabled( config.dev_tools_enabled ? TRUE : FALSE );
    settings_->put_IsStatusBarEnabled( config.status_bar_enabled ? TRUE : FALSE );
    settings_->put_AreDefaultContextMenusEnabled(
        config.default_context_menus_enabled ? TRUE : FALSE );
    settings_->put_IsZoomControlEnabled( config.zoom_control_enabled ? TRUE
                                                                     : FALSE );

    if ( config.transparent_background && controller_ ) {
        ICoreWebView2Controller2 *controller2 = nullptr;
        if ( SUCCEEDED( controller_->QueryInterface(
                 IID_ICoreWebView2Controller2,
                 reinterpret_cast<void **>( &controller2 ) ) ) ) {
            COREWEBVIEW2_COLOR background = { 0, 0, 0, 0 };
            controller2->put_DefaultBackgroundColor( background );
            controller2->Release();
        }
    }
}

// ══════════════════════════════════════════════════════════════
//  事件注册
// ══════════════════════════════════════════════════════════════

void WebViewInstance::RegisterEventHandlers() {
    if ( !webview_ ) {
        return;
    }

    auto *nav_completed = new NavCompletedHandler(
        [this]( ICoreWebView2 *,
                ICoreWebView2NavigationCompletedEventArgs *args ) {
            BOOL success = FALSE;
            if ( args ) {
                args->get_IsSuccess( &success );
            }
            EmitEvent( "navigationCompleted",
                       { { flutter::EncodableValue( "success" ),
                           flutter::EncodableValue( success != FALSE ) } } );
        } );
    webview_->add_NavigationCompleted( nav_completed,
                                       &navigation_completed_token_ );
    nav_completed->Release();

    auto *nav_starting = new NavStartingHandler(
        [this]( ICoreWebView2 *,
                ICoreWebView2NavigationStartingEventArgs *args ) {
            if ( !args ) {
                return;
            }
            LPWSTR uri = nullptr;
            args->get_Uri( &uri );
            EmitEvent( "navigationStarting",
                       { { flutter::EncodableValue( "url" ),
                           flutter::EncodableValue( CoMemToUtf8( uri ) ) } } );
        } );
    webview_->add_NavigationStarting( nav_starting, &navigation_starting_token_ );
    nav_starting->Release();

    auto *message = new MsgReceivedHandler(
        [this]( ICoreWebView2 *,
                ICoreWebView2WebMessageReceivedEventArgs *args ) {
            if ( !args ) {
                return;
            }
            LPWSTR raw = nullptr;
            args->get_WebMessageAsJson( &raw );
            HandleRawMessage( CoMemToUtf8( raw ), nullptr );
        } );
    webview_->add_WebMessageReceived( message, &web_message_received_token_ );
    message->Release();

    auto *title = new DocTitleChangedHandler(
        [this]( ICoreWebView2 *, IUnknown * ) {
            if ( !alive_->load() ) {
                return;
            }
            EmitEvent( "titleChanged",
                       { { flutter::EncodableValue( "title" ),
                           flutter::EncodableValue( GetDocumentTitle() ) } } );
        } );
    webview_->add_DocumentTitleChanged( title, &document_title_changed_token_ );
    title->Release();

    auto *close_requested = new WinCloseRequestedHandler(
        [this]( ICoreWebView2 *, IUnknown * ) {
            EmitEvent( "windowCloseRequested", {} );
        } );
    webview_->add_WindowCloseRequested( close_requested,
                                        &window_close_requested_token_ );
    close_requested->Release();

    auto *new_window = new NewWindowRequestedHandler(
        [this]( ICoreWebView2 *,
                ICoreWebView2NewWindowRequestedEventArgs *args ) {
            if ( !args ) {
                return;
            }
            LPWSTR uri = nullptr;
            args->get_Uri( &uri );
            BOOL user_initiated = FALSE;
            args->get_IsUserInitiated( &user_initiated );
            // 插件内不弹出系统窗口，统一交给 Dart 侧决定是否复用当前实例
            args->put_Handled( TRUE );
            EmitEvent( "newWindowRequested",
                       { { flutter::EncodableValue( "url" ),
                           flutter::EncodableValue( CoMemToUtf8( uri ) ) },
                         { flutter::EncodableValue( "userInitiated" ),
                           flutter::EncodableValue( user_initiated != FALSE ) } } );
        } );
    webview_->add_NewWindowRequested( new_window, &new_window_requested_token_ );
    new_window->Release();

    // 请求拦截与响应监听：处理器常驻，是否生效由开关决定
    auto *resource_requested = new WebResourceRequestedHandler(
        [this]( ICoreWebView2WebResourceRequestedEventArgs *args ) {
            OnWebResourceRequested( args );
        } );
    webview_->add_WebResourceRequested( resource_requested,
                                        &web_resource_requested_token_ );
    resource_requested->Release();

    auto *response_received = new WebResourceResponseReceivedHandler(
        [this]( ICoreWebView2WebResourceResponseReceivedEventArgs *args ) {
            OnWebResourceResponseReceived( args );
        } );
    ICoreWebView2_2 *webview2_2 = nullptr;
    if ( SUCCEEDED( webview_->QueryInterface(
             IID_ICoreWebView2_2, reinterpret_cast<void **>( &webview2_2 ) ) ) ) {
        webview2_2->add_WebResourceResponseReceived(
            response_received, &web_resource_response_received_token_ );
        webview2_2->Release();
    }
    response_received->Release();

    ICoreWebView2_4 *webview4 = nullptr;
    if ( SUCCEEDED( webview_->QueryInterface(
             IID_ICoreWebView2_4,
             reinterpret_cast<void **>( &webview4 ) ) ) ) {
        auto *frame_created = new FrameCreatedHandler(
            [this]( ICoreWebView2 *,
                    ICoreWebView2FrameCreatedEventArgs *args ) {
                if ( !args ) {
                    return;
                }
                ICoreWebView2Frame *frame = nullptr;
                args->get_Frame( &frame );
                if ( !frame ) {
                    return;
                }
                ICoreWebView2Frame2 *frame2 = nullptr;
                if ( SUCCEEDED( frame->QueryInterface(
                         IID_ICoreWebView2Frame2,
                         reinterpret_cast<void **>( &frame2 ) ) ) ) {
                    RegisterFrame( frame2 );
                    frame2->Release();
                }
                frame->Release();
            } );
        webview4->add_FrameCreated( frame_created, &frame_created_token_ );
        frame_created->Release();
        webview4->Release();
    }
}

void WebViewInstance::UnregisterEventHandlers() {
    if ( !webview_ ) {
        return;
    }

    if ( navigation_completed_token_.value != 0 ) {
        webview_->remove_NavigationCompleted( navigation_completed_token_ );
        navigation_completed_token_ = {};
    }
    if ( navigation_starting_token_.value != 0 ) {
        webview_->remove_NavigationStarting( navigation_starting_token_ );
        navigation_starting_token_ = {};
    }
    if ( web_message_received_token_.value != 0 ) {
        webview_->remove_WebMessageReceived( web_message_received_token_ );
        web_message_received_token_ = {};
    }
    if ( document_title_changed_token_.value != 0 ) {
        webview_->remove_DocumentTitleChanged( document_title_changed_token_ );
        document_title_changed_token_ = {};
    }
    if ( window_close_requested_token_.value != 0 ) {
        webview_->remove_WindowCloseRequested( window_close_requested_token_ );
        window_close_requested_token_ = {};
    }
    if ( new_window_requested_token_.value != 0 ) {
        webview_->remove_NewWindowRequested( new_window_requested_token_ );
        new_window_requested_token_ = {};
    }
    if ( web_resource_requested_token_.value != 0 ) {
        webview_->remove_WebResourceRequested( web_resource_requested_token_ );
        web_resource_requested_token_ = {};
    }
    if ( web_resource_response_received_token_.value != 0 ) {
        ICoreWebView2_2 *webview2_2 = nullptr;
        if ( SUCCEEDED( webview_->QueryInterface(
                 IID_ICoreWebView2_2,
                 reinterpret_cast<void **>( &webview2_2 ) ) ) ) {
            webview2_2->remove_WebResourceResponseReceived(
                web_resource_response_received_token_ );
            webview2_2->Release();
        }
        web_resource_response_received_token_ = {};
    }
    if ( frame_created_token_.value != 0 ) {
        ICoreWebView2_4 *webview4 = nullptr;
        if ( SUCCEEDED( webview_->QueryInterface(
                 IID_ICoreWebView2_4,
                 reinterpret_cast<void **>( &webview4 ) ) ) ) {
            webview4->remove_FrameCreated( frame_created_token_ );
            webview4->Release();
        }
        frame_created_token_ = {};
    }
}

// ══════════════════════════════════════════════════════════════
//  请求拦截
// ══════════════════════════════════════════════════════════════

bool WebViewInstance::AddWebResourceRequestedFilter(
    const std::string &uri_pattern, int context ) {
    if ( uri_pattern.empty() ) {
        return false;
    }
    // WebView2 尚未就绪时先缓存，创建完成后补注册
    if ( !webview_ ) {
        std::lock_guard<std::mutex> lock( filters_mutex_ );
        pending_filters_.emplace_back( uri_pattern, context );
        return true;
    }
    const std::wstring pattern = WideFromUtf8String( uri_pattern );
    HRESULT hr = webview_->AddWebResourceRequestedFilter(
        pattern.c_str(),
        static_cast<COREWEBVIEW2_WEB_RESOURCE_CONTEXT>( context ) );
    return SUCCEEDED( hr );
}

bool WebViewInstance::RemoveWebResourceRequestedFilter(
    const std::string &uri_pattern, int context ) {
    if ( uri_pattern.empty() ) {
        return false;
    }
    if ( !webview_ ) {
        std::lock_guard<std::mutex> lock( filters_mutex_ );
        for ( auto it = pending_filters_.begin();
              it != pending_filters_.end(); ++it ) {
            if ( it->first == uri_pattern && it->second == context ) {
                pending_filters_.erase( it );
                return true;
            }
        }
        return false;
    }
    const std::wstring pattern = WideFromUtf8String( uri_pattern );
    HRESULT hr = webview_->RemoveWebResourceRequestedFilter(
        pattern.c_str(),
        static_cast<COREWEBVIEW2_WEB_RESOURCE_CONTEXT>( context ) );
    return SUCCEEDED( hr );
}

void WebViewInstance::ApplyPendingFilters() {
    if ( !webview_ ) {
        return;
    }
    std::vector<std::pair<std::string, int>> filters;
    {
        std::lock_guard<std::mutex> lock( filters_mutex_ );
        filters = pending_filters_;
    }
    for ( const auto &filter : filters ) {
        webview_->AddWebResourceRequestedFilter(
            WideFromUtf8String( filter.first ).c_str(),
            static_cast<COREWEBVIEW2_WEB_RESOURCE_CONTEXT>( filter.second ) );
    }
}

void WebViewInstance::SetRequestInterceptionEnabled( bool enabled ) {
    request_interception_enabled_ = enabled;
    // 关闭拦截时把仍挂起的请求全部放行，避免页面一直卡在加载中
    if ( !enabled ) {
        ReleasePendingRequests();
    }
}

void WebViewInstance::SetResponseObservingEnabled( bool enabled ) {
    response_observing_enabled_ = enabled;
}

void WebViewInstance::ReleasePendingRequests() {
    std::map<int64_t, PendingRequest> pending;
    {
        std::lock_guard<std::mutex> lock( pending_mutex_ );
        pending.swap( pending_requests_ );
    }
    for ( auto &entry : pending ) {
        // 不设置 Response 即表示放行，请求按默认流程继续
        if ( entry.second.deferral ) {
            entry.second.deferral->Complete();
            entry.second.deferral->Release();
        }
        if ( entry.second.args ) {
            entry.second.args->Release();
        }
    }
}

void WebViewInstance::OnWebResourceRequested(
    ICoreWebView2WebResourceRequestedEventArgs *args ) {
    if ( !args || !alive_->load() ) {
        return;
    }
    // 未开启拦截时不挂起请求，直接交给 WebView2 默认流程
    if ( !request_interception_enabled_ ) {
        return;
    }

    ICoreWebView2WebResourceRequest *request = nullptr;
    if ( FAILED( args->get_Request( &request ) ) || !request ) {
        return;
    }

    std::string url;
    std::string method;
    flutter::EncodableMap headers;
    std::vector<uint8_t> body;

    LPWSTR raw_url = nullptr;
    if ( SUCCEEDED( request->get_Uri( &raw_url ) ) ) {
        url = CoMemToUtf8( raw_url );
    }
    LPWSTR raw_method = nullptr;
    if ( SUCCEEDED( request->get_Method( &raw_method ) ) ) {
        method = CoMemToUtf8( raw_method );
    }
    ICoreWebView2HttpRequestHeaders *request_headers = nullptr;
    if ( SUCCEEDED( request->get_Headers( &request_headers ) ) &&
         request_headers ) {
        headers = RequestHeadersToMap( request_headers );
        request_headers->Release();
    }
    IStream *request_content = nullptr;
    if ( SUCCEEDED( request->get_Content( &request_content ) ) &&
         request_content ) {
        // 上传文件等请求体可能是二进制数据，统一按原始字节投递
        const std::string raw = ReadStreamAll( request_content );
        body.assign( raw.begin(), raw.end() );
        request_content->Release();
    }
    request->Release();

    COREWEBVIEW2_WEB_RESOURCE_CONTEXT context =
        COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL;
    args->get_ResourceContext( &context );

    // 通过 deferral 把请求挂起，等 Dart 侧回应后再继续
    ICoreWebView2Deferral *deferral = nullptr;
    if ( FAILED( args->GetDeferral( &deferral ) ) || !deferral ) {
        return;
    }
    args->AddRef();

    const int64_t request_id = next_request_id_++;
    {
        std::lock_guard<std::mutex> lock( pending_mutex_ );
        pending_requests_[request_id] =
            PendingRequest{ deferral, args };
    }

    EmitEvent( "webResourceRequested",
               { { flutter::EncodableValue( "requestId" ),
                   flutter::EncodableValue( request_id ) },
                 { flutter::EncodableValue( "url" ),
                   flutter::EncodableValue( url ) },
                 { flutter::EncodableValue( "method" ),
                   flutter::EncodableValue( method ) },
                 { flutter::EncodableValue( "headers" ),
                   flutter::EncodableValue( headers ) },
                 { flutter::EncodableValue( "body" ),
                   flutter::EncodableValue( body ) },
                 { flutter::EncodableValue( "context" ),
                   flutter::EncodableValue( static_cast<int>( context ) ) } } );
}

bool WebViewInstance::ResolveRequest(
    int64_t request_id, bool allow, int status_code,
    const std::string &reason_phrase,
    const std::vector<std::pair<std::string, std::string>> &headers,
    const std::vector<uint8_t> &body ) {
    PendingRequest pending;
    {
        std::lock_guard<std::mutex> lock( pending_mutex_ );
        auto it = pending_requests_.find( request_id );
        if ( it == pending_requests_.end() ) {
            return false;
        }
        pending = it->second;
        pending_requests_.erase( it );
    }

    if ( !allow && pending.args && environment_ ) {
        IStream *body_stream = nullptr;
        if ( !body.empty() ) {
            HGLOBAL memory = GlobalAlloc( GMEM_FIXED, body.size() );
            if ( memory ) {
                memcpy( memory, body.data(), body.size() );
                if ( FAILED( CreateStreamOnHGlobal( memory, TRUE,
                                                    &body_stream ) ) ) {
                    GlobalFree( memory );
                    body_stream = nullptr;
                }
            }
        }

        std::string header_text;
        if ( headers.empty() ) {
            header_text = "Content-Type: text/plain; charset=utf-8\r\n";
        } else {
            for ( const auto &header : headers ) {
                header_text += header.first + ": " + header.second + "\r\n";
            }
        }

        ICoreWebView2WebResourceResponse *response = nullptr;
        HRESULT hr = environment_->CreateWebResourceResponse(
            body_stream, status_code, WideFromUtf8String( reason_phrase ).c_str(),
            WideFromUtf8String( header_text ).c_str(), &response );
        if ( SUCCEEDED( hr ) && response ) {
            pending.args->put_Response( response );
            response->Release();
        }
        if ( body_stream ) {
            body_stream->Release();
        }
    }

    // 不设置 Response 即表示放行；两种情况都必须结束 deferral
    if ( pending.deferral ) {
        pending.deferral->Complete();
        pending.deferral->Release();
    }
    if ( pending.args ) {
        pending.args->Release();
    }
    return true;
}

void WebViewInstance::OnWebResourceResponseReceived(
    ICoreWebView2WebResourceResponseReceivedEventArgs *args ) {
    if ( !args || !alive_->load() || !response_observing_enabled_ ) {
        return;
    }

    std::string url;
    std::string method;
    ICoreWebView2WebResourceRequest *request = nullptr;
    if ( SUCCEEDED( args->get_Request( &request ) ) && request ) {
        LPWSTR raw_url = nullptr;
        if ( SUCCEEDED( request->get_Uri( &raw_url ) ) ) {
            url = CoMemToUtf8( raw_url );
        }
        LPWSTR raw_method = nullptr;
        if ( SUCCEEDED( request->get_Method( &raw_method ) ) ) {
            method = CoMemToUtf8( raw_method );
        }
        request->Release();
    }

    ICoreWebView2WebResourceResponseView *response_view = nullptr;
    if ( FAILED( args->get_Response( &response_view ) ) || !response_view ) {
        return;
    }

    int status_code = 0;
    response_view->get_StatusCode( &status_code );

    std::string reason_phrase;
    LPWSTR raw_reason = nullptr;
    if ( SUCCEEDED( response_view->get_ReasonPhrase( &raw_reason ) ) ) {
        reason_phrase = CoMemToUtf8( raw_reason );
    }

    flutter::EncodableMap headers;
    ICoreWebView2HttpResponseHeaders *response_headers = nullptr;
    if ( SUCCEEDED( response_view->get_Headers( &response_headers ) ) &&
         response_headers ) {
        headers = ResponseHeadersToMap( response_headers );
        response_headers->Release();
    }

    // 响应体需要异步读取，读完后连同元信息一起转发。
    // 异步回调可能晚于实例销毁，因此只捕获存活标记与事件发送器副本，
    // 不捕获 this，避免悬空指针。
    // 响应体以原始字节（Uint8List）投递：字符串字段会对内容做严格 UTF-8
    // 解码，图片等二进制响应体与 GBK 等非 UTF-8 文本都会让 Dart 端
    // StandardMessageCodec 抛 FormatException。
    std::shared_ptr<std::atomic<bool>> alive = alive_;
    auto *content_handler = new ResponseContentHandler(
        [alive, emitter = emitter_, event_id = id_, url, method, status_code,
         reason_phrase, headers]( HRESULT hr, IStream *stream ) {
            if ( !alive->load() || !emitter ) {
                return;
            }
            const std::string raw =
                SUCCEEDED( hr ) ? ReadStreamAll( stream ) : std::string();
            const std::vector<uint8_t> body( raw.begin(), raw.end() );

            flutter::EncodableMap event;
            event[flutter::EncodableValue( "id" )] =
                flutter::EncodableValue( event_id );
            event[flutter::EncodableValue( "type" )] =
                flutter::EncodableValue( "webResourceResponseReceived" );
            event[flutter::EncodableValue( "url" )] =
                flutter::EncodableValue( url );
            event[flutter::EncodableValue( "method" )] =
                flutter::EncodableValue( method );
            event[flutter::EncodableValue( "statusCode" )] =
                flutter::EncodableValue( status_code );
            event[flutter::EncodableValue( "reasonPhrase" )] =
                flutter::EncodableValue( reason_phrase );
            event[flutter::EncodableValue( "headers" )] =
                flutter::EncodableValue( headers );
            event[flutter::EncodableValue( "body" )] =
                flutter::EncodableValue( body );
            emitter( flutter::EncodableValue( event ) );
        } );
    response_view->GetContent( content_handler );
    content_handler->Release();

    response_view->Release();
}

void WebViewInstance::InjectConsoleInterceptor() {
    if ( !webview_ || !config_.console_enabled ) {
        return;
    }

    const std::wstring script = WideFromUtf8String(
        "(function() {"
        "  if (window.__windowsPlusConsole) return;"
        "  window.__windowsPlusConsole = true;"
        "  var origDebug = console.debug;"
        "  var origLog = console.log;"
        "  var origInfo = console.info;"
        "  var origWarn = console.warn;"
        "  var origError = console.error;"
        "  function send(level, args) {"
        "    try {"
        "      var msg = Array.prototype.slice.call(args).map(function(a) {"
        "        if (typeof a === 'object') try { return JSON.stringify(a); } "
        "catch(e) { return String(a); }"
        "        return String(a);"
        "      }).join(' ');"
        "      window.chrome.webview.postMessage("
        "        {type:'__console',message:{level:level,message:msg}});"
        "    } catch(e) {}"
        "  }"
        "  console.debug = function() { send(0, arguments); "
        "origDebug.apply(console, arguments); };"
        "  console.log = function() { send(1, arguments); "
        "origLog.apply(console, arguments); };"
        "  console.info = function() { send(2, arguments); "
        "origInfo.apply(console, arguments); };"
        "  console.warn = function() { send(3, arguments); "
        "origWarn.apply(console, arguments); };"
        "  console.error = function() { send(4, arguments); "
        "origError.apply(console, arguments); };"
        "})();" );

    auto *noop = new AddScriptHandler( []( HRESULT, LPCWSTR ) {} );
    webview_->AddScriptToExecuteOnDocumentCreated( script.c_str(), noop );
    noop->Release();
}

// ══════════════════════════════════════════════════════════════
//  消息处理
// ══════════════════════════════════════════════════════════════

void WebViewInstance::HandleRawMessage( const std::string &raw_json,
                                        ICoreWebView2Frame2 *frame ) {
    if ( raw_json.empty() ) {
        return;
    }

    // 页面消息统一按 JSON 解析，非 JSON 内容直接丢弃
    nlohmann::json message;
    try {
        message = nlohmann::json::parse( raw_json );
    } catch ( const nlohmann::json::exception & ) {
        return;
    }

    // 内部协议消息优先处理：JS 调用原生、console 拦截
    try {
        if ( HandleBindCall( message, frame ) ) {
            return;
        }
        if ( HandleConsoleMessage( message ) ) {
            return;
        }
    } catch ( const std::exception & ) {
        // 页面消息内容不可信，解析异常时按普通消息处理
    }

    EmitEvent( "webMessage",
               { { flutter::EncodableValue( "json" ),
                   flutter::EncodableValue( raw_json ) },
                 { flutter::EncodableValue( "fromFrame" ),
                   flutter::EncodableValue( frame != nullptr ) } } );
}

bool WebViewInstance::HandleConsoleMessage( const nlohmann::json &message ) {
    if ( JsonString( message, "type" ) != "__console" ) {
        return false;
    }

    const nlohmann::json *payload = nullptr;
    auto it = message.find( "message" );
    if ( it != message.end() && it->is_object() ) {
        payload = &( *it );
    }

    int level = 1;
    std::string text;
    if ( payload ) {
        level = JsonInt( *payload, "level", 1 );
        text = JsonString( *payload, "message" );
    }

    EmitEvent( "consoleMessage",
               { { flutter::EncodableValue( "level" ),
                   flutter::EncodableValue( level ) },
                 { flutter::EncodableValue( "message" ),
                   flutter::EncodableValue( text ) } } );
    return true;
}

// ══════════════════════════════════════════════════════════════
//  JS 绑定
// ══════════════════════════════════════════════════════════════

void WebViewInstance::Bind( const std::string &name,
                            NativeCallback callback ) {
    if ( name.empty() ) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock( bindings_mutex_ );
        bindings_[name] = std::move( callback );
    }
    // WebView2 就绪后立即注入；创建完成前只登记，创建时统一注入
    if ( webview_ ) {
        InjectBindings( GetBoundNames() );
    }
}

void WebViewInstance::Unbind( const std::string &name ) {
    if ( name.empty() ) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock( bindings_mutex_ );
        bindings_.erase( name );
    }
    if ( !webview_ ) {
        return;
    }

    // 先从当前文档移除该方法，再用剩余方法重建桥架，
    // 这样刷新后的新文档也不会再生成它
    const std::string script = "if (window.native) { delete window.native[" +
                               nlohmann::json( name ).dump() + "]; }";
    const std::wstring wide_script = WideFromUtf8String( script );
    auto *noop = new ExecScriptHandler( []( HRESULT, LPCWSTR ) {} );
    webview_->ExecuteScript( wide_script.c_str(), noop );
    noop->Release();

    InjectBindings( GetBoundNames() );
}

std::vector<std::string> WebViewInstance::GetBoundNames() const {
    std::vector<std::string> names;
    std::lock_guard<std::mutex> lock( bindings_mutex_ );
    for ( const auto &entry : bindings_ ) {
        names.push_back( entry.first );
    }
    return names;
}

std::string WebViewInstance::GenerateInjectBindings(
    const std::vector<std::string> &names ) {
    // 桥架只初始化一次，方法注册部分不设守卫，
    // 这样后续单独绑定新方法时重复注入也能生效
    std::string script = R"JavaScript(
(function () {
    if (window.native && window.native._defined)
        return;
    window.native = { _defined: true, _pending: {}, _seq: 0 };
    window.chrome.webview.addEventListener('message', function (e) {
        var msg = (typeof e.data === 'string') ? JSON.parse(e.data) : e.data;
        if (!msg || msg.type !== '__native-rpc-response' || !msg.message)
            return;
        var pending = window.native._pending[msg.message.id];
        if (!pending)
            return;
        delete window.native._pending[msg.message.id];
        if (msg.message.error)
            pending.reject(new Error(msg.message.error));
        else
            pending.resolve(msg.message.result);
    });
})();
)JavaScript";

    if ( names.empty() ) {
        return script;
    }

    script += R"JavaScript(
(function (methods) {
    window.native = window.native || { _defined: true, _pending: {}, _seq: 0 };
    function imp(method, data) {
        var args = Array.prototype.slice.call(data);
        var id = 'rpc_' + (window.native._seq = (window.native._seq || 0) + 1);
        return new Promise(function (resolve, reject) {
            window.native._pending[id] = { resolve: resolve, reject: reject };
            window.chrome.webview.postMessage({
                type: '__native-rpc',
                message: { id: id, name: method, args: args }
            });
        });
    }
    methods.forEach(function (method) {
        window.native[method] = function () {
            return imp(method, arguments);
        };
    });
})( )JavaScript";
    script += nlohmann::json( names ).dump();
    script += ");";
    return script;
}

void WebViewInstance::InjectBindings( const std::vector<std::string> &names ) {
    if ( !webview_ ) {
        return;
    }

    const std::wstring script = WideFromUtf8String( GenerateInjectBindings( names ) );

    // 当前文档立即生效（桥架初始化带守卫，重复执行无副作用）
    auto *exec = new ExecScriptHandler( []( HRESULT, LPCWSTR ) {} );
    webview_->ExecuteScript( script.c_str(), exec );
    exec->Release();

    // 方法集合已变化，先摘掉旧的文档创建脚本再注册新的，
    // 否则解绑的方法会在下次刷新后重新出现
    std::wstring previous;
    {
        std::lock_guard<std::mutex> lock( binding_scripts_->mutex );
        previous.swap( binding_scripts_->script_id );
    }
    if ( !previous.empty() ) {
        webview_->RemoveScriptToExecuteOnDocumentCreated( previous.c_str() );
    }

    std::shared_ptr<BindingScriptRegistry> registry = binding_scripts_;
    auto *add = new AddScriptHandler(
        [registry]( HRESULT hr, LPCWSTR id ) {
            if ( FAILED( hr ) || !id ) {
                return;
            }
            std::lock_guard<std::mutex> lock( registry->mutex );
            registry->script_id = id;
        } );
    webview_->AddScriptToExecuteOnDocumentCreated( script.c_str(), add );
    add->Release();
}

bool WebViewInstance::HandleBindCall( const nlohmann::json &message,
                                      ICoreWebView2Frame2 *frame ) {
    if ( JsonString( message, "type" ) != "__native-rpc" ) {
        return false;
    }

    auto it = message.find( "message" );
    if ( it == message.end() || !it->is_object() ) {
        return false;
    }
    const nlohmann::json &rpc = *it;

    const std::string call_id = JsonString( rpc, "id" );
    const std::string name = JsonString( rpc, "name" );
    nlohmann::json args = nlohmann::json::array();
    auto args_it = rpc.find( "args" );
    if ( args_it != rpc.end() && args_it->is_array() ) {
        args = *args_it;
    }

    NativeCallback callback;
    bool bound = false;
    {
        std::lock_guard<std::mutex> lock( bindings_mutex_ );
        auto binding = bindings_.find( name );
        if ( binding != bindings_.end() ) {
            bound = true;
            callback = binding->second;
        }
    }

    if ( !bound ) {
        PostNativeCallResponse( frame, call_id, false, nlohmann::json(),
                                "Function not found: " + name );
        return true;
    }

    // 没有原生实现时转发给 Dart，等 Dart 回应后再回填结果
    if ( !callback ) {
        // JS 侧 ID 只在单个文档内唯一，这里改用原生自增 ID 作为键，
        // 否则多个 frame 同时发起调用会互相覆盖
        std::string native_id;
        {
            std::lock_guard<std::mutex> lock( native_calls_mutex_ );
            native_id = "call_" + std::to_string( next_native_call_id_++ );
            PendingNativeCall &pending = pending_native_calls_[native_id];
            if ( pending.frame ) {
                pending.frame->Release();
            }
            pending.frame = frame;
            pending.js_id = call_id;
            if ( frame ) {
                frame->AddRef();
            }
        }
        EmitEvent( "nativeCall",
                   { { flutter::EncodableValue( "callId" ),
                       flutter::EncodableValue( native_id ) },
                     { flutter::EncodableValue( "name" ),
                       flutter::EncodableValue( name ) },
                     { flutter::EncodableValue( "args" ),
                       flutter::EncodableValue( args.dump() ) },
                     { flutter::EncodableValue( "fromFrame" ),
                       flutter::EncodableValue( frame != nullptr ) } } );
        return true;
    }

    nlohmann::json result;
    std::string error;
    try {
        result = callback( args );
    } catch ( const std::exception &e ) {
        error = e.what();
    } catch ( ... ) {
        error = "Unknown error";
    }

    PostNativeCallResponse( frame, call_id, error.empty(), result, error );
    return true;
}

void WebViewInstance::PostNativeCallResponse( ICoreWebView2Frame2 *frame,
                                              const std::string &call_id,
                                              bool ok,
                                              const nlohmann::json &result,
                                              const std::string &error ) {
    nlohmann::json message;
    message["type"] = "__native-rpc-response";
    message["message"]["id"] = call_id;
    if ( ok ) {
        message["message"]["result"] = result;
    } else {
        message["message"]["error"] = error;
    }

    // 来自 iframe 的调用必须回给该 iframe，顶层文档收不到
    if ( frame ) {
        PostWebMessageToFrame( frame, message );
    } else {
        PostWebMessage( message );
    }
}

bool WebViewInstance::ResolveNativeCall( const std::string &call_id, bool ok,
                                         const nlohmann::json &result,
                                         const std::string &error ) {
    PendingNativeCall pending;
    {
        std::lock_guard<std::mutex> lock( native_calls_mutex_ );
        auto it = pending_native_calls_.find( call_id );
        if ( it == pending_native_calls_.end() ) {
            return false;
        }
        pending = it->second;
        pending_native_calls_.erase( it );
    }

    // 回给页面时要用 JS 自己生成的 ID，否则 Promise 匹配不上
    PostNativeCallResponse( pending.frame, pending.js_id, ok, result, error );
    if ( pending.frame ) {
        pending.frame->Release();
    }
    return true;
}

void WebViewInstance::PostWebMessageToFrame( ICoreWebView2Frame2 *frame,
                                             const nlohmann::json &message ) {
    if ( !frame ) {
        return;
    }
    const std::wstring wide = WideFromUtf8String( message.dump() );
    frame->PostWebMessageAsJson( wide.c_str() );
}

void WebViewInstance::RegisterFrame( ICoreWebView2Frame2 *frame ) {
    if ( !frame ) {
        return;
    }

    FrameTokens tokens;

    auto *message = new FrameMsgReceivedHandler(
        [this, frame]( ICoreWebView2Frame *,
                       ICoreWebView2WebMessageReceivedEventArgs *args ) {
            if ( !alive_->load() || !args ) {
                return;
            }
            LPWSTR raw = nullptr;
            args->get_WebMessageAsJson( &raw );
            HandleRawMessage( CoMemToUtf8( raw ), frame );
        } );
    auto *destroyed = new FrameDestroyedHandler(
        [this, frame]( ICoreWebView2Frame *, IUnknown * ) {
            if ( !alive_->load() ) {
                return;
            }
            bool found = false;
            {
                std::lock_guard<std::mutex> lock( frames_mutex_ );
                auto it = frames_.find( frame );
                if ( it != frames_.end() ) {
                    frames_.erase( it );
                    found = true;
                }
            }
            if ( found ) {
                frame->Release();
            }
        } );

    // 先 AddRef 再注册，保证销毁事件到达前对象仍然有效
    frame->AddRef();

    HRESULT message_hr =
        frame->add_WebMessageReceived( message, &tokens.message );
    message->Release();
    HRESULT destroyed_hr = frame->add_Destroyed( destroyed, &tokens.destroyed );
    destroyed->Release();

    if ( FAILED( message_hr ) || FAILED( destroyed_hr ) ) {
        frame->Release();
        return;
    }

    std::lock_guard<std::mutex> lock( frames_mutex_ );
    frames_[frame] = tokens;
}

void WebViewInstance::UnregisterFrame( ICoreWebView2Frame2 *frame ) {
    FrameTokens tokens;
    {
        std::lock_guard<std::mutex> lock( frames_mutex_ );
        auto it = frames_.find( frame );
        if ( it == frames_.end() ) {
            return;
        }
        tokens = it->second;
        frames_.erase( it );
    }
    if ( tokens.message.value != 0 ) {
        frame->remove_WebMessageReceived( tokens.message );
    }
    if ( tokens.destroyed.value != 0 ) {
        frame->remove_Destroyed( tokens.destroyed );
    }
    frame->Release();
}

std::vector<ICoreWebView2Frame2 *> WebViewInstance::SnapshotFrames() {
    std::vector<ICoreWebView2Frame2 *> frames;
    std::lock_guard<std::mutex> lock( frames_mutex_ );
    for ( auto &entry : frames_ ) {
        frames.push_back( entry.first );
    }
    return frames;
}

// ══════════════════════════════════════════════════════════════
//  布局与显示
// ══════════════════════════════════════════════════════════════

UINT WebViewInstance::Dpi() const {
    HWND reference = host_hwnd_ ? host_hwnd_ : view_hwnd_;
    if ( !reference || !IsWindow( reference ) ) {
        return 96;
    }
    HMONITOR monitor =
        MonitorFromWindow( reference, MONITOR_DEFAULTTONEAREST );
    UINT dpi = FlutterDesktopGetDpiForMonitor( monitor );
    return dpi == 0 ? 96 : dpi;
}

int WebViewInstance::Scale( int logical ) const {
    return static_cast<int>( std::lround( logical * Dpi() / 96.0 ) );
}

void WebViewInstance::SetInitialBounds( int x, int y, int width, int height ) {
    SetBounds( x, y, width, height );
}

void WebViewInstance::SetBounds( int x, int y, int width, int height ) {
    if ( width < 0 ) {
        width = 0;
    }
    if ( height < 0 ) {
        height = 0;
    }
    logical_bounds_.left = x;
    logical_bounds_.top = y;
    logical_bounds_.right = x + width;
    logical_bounds_.bottom = y + height;
    has_bounds_ = true;
    ApplyBounds();
}

void WebViewInstance::ApplyControllerBounds() {
    if ( !controller_ || !host_hwnd_ ) {
        return;
    }
    RECT client = { 0, 0, 0, 0 };
    GetClientRect( host_hwnd_, &client );
    controller_->put_Bounds( client );
}

void WebViewInstance::ApplyBounds() {
    if ( !controller_ || !has_bounds_ ) {
        return;
    }

    // 容器窗口承担定位，WebView 始终填满容器客户区
    ApplyHostBounds();
    ApplyControllerBounds();
}

void WebViewInstance::SetVisible( bool visible ) {
    visible_ = visible;
    if ( host_hwnd_ ) {
        ShowWindow( host_hwnd_, visible ? SW_SHOWNOACTIVATE : SW_HIDE );
    }
    if ( controller_ ) {
        controller_->put_IsVisible( visible ? TRUE : FALSE );
    }
}

bool WebViewInstance::IsVisible() const {
    if ( !controller_ ) {
        return visible_;
    }
    BOOL visible = FALSE;
    controller_->get_IsVisible( &visible );
    return visible != FALSE;
}

void WebViewInstance::SetClickThrough( bool enable ) {
    if ( click_through_ == enable ) {
        return;
    }
    click_through_ = enable;
    ApplyClickThrough();
}

void WebViewInstance::ApplyClickThrough() {
    if ( !host_hwnd_ || !IsWindow( host_hwnd_ ) ) {
        return;
    }

    // 分层 + 透明样式组合，
    // 系统在命中测试时会跳过该窗口，鼠标事件直接落到下层的 Flutter 视图。
    LONG ex_style = GetWindowLongW( host_hwnd_, GWL_EXSTYLE );
    if ( click_through_ ) {
        ex_style |= WS_EX_LAYERED | WS_EX_TRANSPARENT;
        SetWindowLongW( host_hwnd_, GWL_EXSTYLE, ex_style );
    } else {
        ex_style &= ~( WS_EX_LAYERED | WS_EX_TRANSPARENT );
        SetWindowLongW( host_hwnd_, GWL_EXSTYLE, ex_style );
    }
    SetWindowPos( host_hwnd_, nullptr, 0, 0, 0, 0,
                  SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                      SWP_FRAMECHANGED );
}

void WebViewInstance::SetFocus() {
    if ( controller_ ) {
        controller_->MoveFocus( COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC );
    }
}

void WebViewInstance::SetZoomFactor( double factor ) {
    if ( controller_ ) {
        controller_->put_ZoomFactor( factor );
    }
}

double WebViewInstance::GetZoomFactor() const {
    if ( !controller_ ) {
        return 1.0;
    }
    double factor = 1.0;
    controller_->get_ZoomFactor( &factor );
    return factor;
}

// ══════════════════════════════════════════════════════════════
//  页面操作
// ══════════════════════════════════════════════════════════════

bool WebViewInstance::Navigate( const std::string &url ) {
    if ( !webview_ || url.empty() ) {
        return false;
    }
    const std::wstring wide_url = WideFromUtf8String( url );
    webview_->Navigate( wide_url.c_str() );
    return true;
}

bool WebViewInstance::NavigateToString( const std::string &html ) {
    if ( !webview_ ) {
        return false;
    }
    const std::wstring wide_html = WideFromUtf8String( html );
    webview_->NavigateToString( wide_html.c_str() );
    return true;
}

bool WebViewInstance::PostWebMessage( const nlohmann::json &message ) {
    if ( !webview_ ) {
        return false;
    }
    const std::wstring wide_json = WideFromUtf8String( message.dump() );
    return SUCCEEDED( webview_->PostWebMessageAsJson( wide_json.c_str() ) );
}

bool WebViewInstance::PostWebMessageToAllFrames(
    const nlohmann::json &message ) {
    if ( !webview_ ) {
        return false;
    }
    const std::wstring wide_json = WideFromUtf8String( message.dump() );
    webview_->PostWebMessageAsJson( wide_json.c_str() );

    std::vector<ICoreWebView2Frame2 *> frames = SnapshotFrames();
    for ( auto *frame : frames ) {
        frame->PostWebMessageAsJson( wide_json.c_str() );
    }
    return true;
}

bool WebViewInstance::ExecuteScript( const std::string &script,
                                     ScriptCallback on_result ) {
    if ( !webview_ ) {
        return false;
    }

    const std::wstring wide_script = WideFromUtf8String( script );
    if ( !on_result ) {
        auto *noop = new ExecScriptHandler( []( HRESULT, LPCWSTR ) {} );
        webview_->ExecuteScript( wide_script.c_str(), noop );
        noop->Release();
        return true;
    }

    std::shared_ptr<std::atomic<bool>> alive = alive_;
    auto *handler = new ExecScriptHandler(
        [alive, callback = std::move( on_result )]( HRESULT hr,
                                                    LPCWSTR result ) {
            if ( !alive->load() ) {
                return;
            }
            const std::wstring wide_result =
                ( SUCCEEDED( hr ) && result ) ? result : L"";
            callback( Utf8FromWideString( wide_result ) );
        } );
    webview_->ExecuteScript( wide_script.c_str(), handler );
    handler->Release();
    return true;
}

bool WebViewInstance::AddScriptOnDocumentCreated( const std::string &script,
                                                  ScriptCallback on_result ) {
    if ( !webview_ ) {
        return false;
    }

    const std::wstring wide_script = WideFromUtf8String( script );
    if ( !on_result ) {
        auto *noop = new AddScriptHandler( []( HRESULT, LPCWSTR ) {} );
        webview_->AddScriptToExecuteOnDocumentCreated( wide_script.c_str(),
                                                       noop );
        noop->Release();
        return true;
    }

    std::shared_ptr<std::atomic<bool>> alive = alive_;
    auto *handler = new AddScriptHandler(
        [alive, callback = std::move( on_result )]( HRESULT hr,
                                                    LPCWSTR result ) {
            if ( !alive->load() ) {
                return;
            }
            const std::wstring wide_result =
                ( SUCCEEDED( hr ) && result ) ? result : L"";
            callback( Utf8FromWideString( wide_result ) );
        } );
    webview_->AddScriptToExecuteOnDocumentCreated( wide_script.c_str(),
                                                   handler );
    handler->Release();
    return true;
}

void WebViewInstance::GoBack() {
    if ( webview_ ) {
        webview_->GoBack();
    }
}

void WebViewInstance::GoForward() {
    if ( webview_ ) {
        webview_->GoForward();
    }
}

bool WebViewInstance::CanGoBack() const {
    if ( !webview_ ) {
        return false;
    }
    BOOL can = FALSE;
    webview_->get_CanGoBack( &can );
    return can != FALSE;
}

bool WebViewInstance::CanGoForward() const {
    if ( !webview_ ) {
        return false;
    }
    BOOL can = FALSE;
    webview_->get_CanGoForward( &can );
    return can != FALSE;
}

void WebViewInstance::Reload() {
    if ( webview_ ) {
        webview_->Reload();
    }
}

void WebViewInstance::Stop() {
    if ( webview_ ) {
        webview_->Stop();
    }
}

void WebViewInstance::OpenDevTools() {
    if ( webview_ ) {
        webview_->OpenDevToolsWindow();
    }
}

// ══════════════════════════════════════════════════════════════
//  状态查询
// ══════════════════════════════════════════════════════════════

std::string WebViewInstance::CoMemToUtf8( LPWSTR text ) const {
    if ( !text ) {
        return {};
    }
    std::string result = Utf8FromWideString( text );
    CoTaskMemFree( text );
    return result;
}

std::string WebViewInstance::GetSource() const {
    if ( !webview_ ) {
        return {};
    }
    LPWSTR source = nullptr;
    webview_->get_Source( &source );
    return CoMemToUtf8( source );
}

std::string WebViewInstance::GetDocumentTitle() const {
    if ( !webview_ ) {
        return {};
    }
    LPWSTR title = nullptr;
    webview_->get_DocumentTitle( &title );
    return CoMemToUtf8( title );
}

std::string WebViewInstance::GetBrowserVersion() const {
    if ( !environment_ ) {
        return {};
    }
    LPWSTR version = nullptr;
    environment_->get_BrowserVersionString( &version );
    return CoMemToUtf8( version );
}

bool WebViewInstance::SetUserAgent( const std::string &user_agent ) {
    if ( !settings_ ) {
        return false;
    }
    ICoreWebView2Settings2 *settings2 = nullptr;
    if ( FAILED( settings_->QueryInterface(
             IID_ICoreWebView2Settings2,
             reinterpret_cast<void **>( &settings2 ) ) ) ) {
        return false;
    }
    const std::wstring wide_agent = WideFromUtf8String( user_agent );
    HRESULT hr = settings2->put_UserAgent( wide_agent.c_str() );
    settings2->Release();
    return SUCCEEDED( hr );
}

std::string WebViewInstance::GetUserAgent() const {
    if ( !settings_ ) {
        return {};
    }
    ICoreWebView2Settings2 *settings2 = nullptr;
    if ( FAILED( settings_->QueryInterface(
             IID_ICoreWebView2Settings2,
             reinterpret_cast<void **>( &settings2 ) ) ) ) {
        return {};
    }
    LPWSTR agent = nullptr;
    settings2->get_UserAgent( &agent );
    settings2->Release();
    return CoMemToUtf8( agent );
}

void WebViewInstance::EmitEvent( const char *type,
                                 flutter::EncodableMap payload ) {
    // 实例可能已被销毁，此时不再向插件层投递事件
    if ( !emitter_ || !alive_->load() ) {
        return;
    }

    flutter::EncodableMap event;
    event[flutter::EncodableValue( "id" )] = flutter::EncodableValue( id_ );
    event[flutter::EncodableValue( "type" )] = flutter::EncodableValue( type );
    for ( auto &entry : payload ) {
        event[entry.first] = entry.second;
    }
    emitter_( flutter::EncodableValue( event ) );
}

// ══════════════════════════════════════════════════════════════
//  WebViewController
// ══════════════════════════════════════════════════════════════

void WebViewController::RegisterWithRegistrar(
    flutter::PluginRegistrarWindows *registrar ) {
    auto controller = std::make_unique<WebViewController>( registrar );
    registrar->AddPlugin( std::move( controller ) );
}

WebViewController::WebViewController( flutter::PluginRegistrarWindows *registrar )
    : registrar_( registrar ) {
    auto *messenger = registrar->messenger();

    channel_ = std::make_unique<flutter::MethodChannel<flutter::EncodableValue>>(
        messenger, kMethodChannelName,
        &flutter::StandardMethodCodec::GetInstance() );
    channel_->SetMethodCallHandler(
        [this]( const flutter::MethodCall<flutter::EncodableValue> &call,
                std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>>
                    result ) { HandleMethodCall( call, std::move( result ) ); } );

    event_channel_ =
        std::make_unique<flutter::EventChannel<flutter::EncodableValue>>(
            messenger, kEventChannelName,
            &flutter::StandardMethodCodec::GetInstance() );
    event_channel_->SetStreamHandler(
        std::make_unique<
            flutter::StreamHandlerFunctions<flutter::EncodableValue>>(
            [this]( const flutter::EncodableValue *,
                    std::unique_ptr<flutter::EventSink<flutter::EncodableValue>> &&
                        events )
                -> std::unique_ptr<
                    flutter::StreamHandlerError<flutter::EncodableValue>> {
                sink_ = std::move( events );
                return nullptr;
            },
            [this]( const flutter::EncodableValue * )
                -> std::unique_ptr<
                    flutter::StreamHandlerError<flutter::EncodableValue>> {
                sink_.reset();
                return nullptr;
            } ) );
}

WebViewController::~WebViewController() {
    if ( channel_ ) {
        channel_->SetMethodCallHandler( nullptr );
    }
    if ( event_channel_ ) {
        event_channel_->SetStreamHandler( nullptr );
    }
    instances_.clear();
    sink_.reset();
}

HWND WebViewController::ResolveParentHwnd() {
    if ( !registrar_ ) {
        return nullptr;
    }
    auto *view = registrar_->GetView();
    if ( !view ) {
        return nullptr;
    }
    // 返回 Flutter 视图窗口本身：WebView 容器作为它的子窗口，
    // 既能随视图一起移动，也不会被视图压到下方导致不可见。
    return view->GetNativeWindow();
}

WebViewInstance *WebViewController::FindInstance(
    const flutter::EncodableMap &args ) const {
    auto it = args.find( flutter::EncodableValue( "id" ) );
    if ( it == args.end() ) {
        return nullptr;
    }
    int64_t id = 0;
    if ( const auto *value = std::get_if<int32_t>( &it->second ) ) {
        id = *value;
    } else if ( const auto *value64 = std::get_if<int64_t>( &it->second ) ) {
        id = *value64;
    } else {
        return nullptr;
    }
    auto found = instances_.find( id );
    return found == instances_.end() ? nullptr : found->second.get();
}

void WebViewController::EmitEvent( flutter::EncodableValue event ) {
    if ( sink_ ) {
        sink_->Success( event );
    }
}

void WebViewController::HandleMethodCall(
    const flutter::MethodCall<flutter::EncodableValue> &call,
    std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>> result ) {
    const std::string &method = call.method_name();

    static const flutter::EncodableMap kEmptyArgs;
    const flutter::EncodableMap *args = nullptr;
    if ( call.arguments() ) {
        args = std::get_if<flutter::EncodableMap>( call.arguments() );
    }
    const flutter::EncodableMap &map = args ? *args : kEmptyArgs;

    if ( method == "create" ) {
        HWND view_hwnd = ResolveParentHwnd();
        if ( !view_hwnd ) {
            result->Error( "no_window", "无法获取 Flutter 视图窗口句柄" );
            return;
        }

        WebViewConfig config;
        if ( const auto *config_value = FindArg( map, "config" ) ) {
            if ( const auto *config_map =
                     std::get_if<flutter::EncodableMap>( config_value ) ) {
                config = WebViewConfig::FromEncodableMap( *config_map );
            }
        }

        const int64_t id = next_id_++;
        auto emitter = [this]( flutter::EncodableValue event ) {
            EmitEvent( std::move( event ) );
        };
        auto instance = std::make_unique<WebViewInstance>( id, view_hwnd, emitter );
        instance->SetInitialBounds( GetIntArg( map, "x", 0 ), GetIntArg( map, "y", 0 ),
                                    GetIntArg( map, "width", 0 ),
                                    GetIntArg( map, "height", 0 ) );

        auto shared_result =
            std::make_shared<
                std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>>>(
                std::move( result ) );

        WebViewInstance *raw_instance = instance.get();
        instances_[id] = std::move( instance );

        bool started = raw_instance->Create(
            config, [this, id, shared_result]( bool success ) {
                if ( success ) {
                    ( *shared_result )->Success( flutter::EncodableValue( id ) );
                    return;
                }
                std::string detail;
                auto it = instances_.find( id );
                if ( it != instances_.end() ) {
                    detail = it->second->create_error();
                }
                instances_.erase( id );
                ( *shared_result )->Error( "create_failed", detail );
            } );
        if ( !started ) {
            std::string detail = raw_instance->create_error();
            instances_.erase( id );
            ( *shared_result )->Error( "create_failed", detail );
        }
        return;
    }

    WebViewInstance *instance = FindInstance( map );
    if ( !instance ) {
        if ( method == "dispose" ) {
            result->Success();
            return;
        }
        result->Error( "not_found", "未找到对应的 WebView 实例" );
        return;
    }

    if ( method == "dispose" ) {
        instances_.erase( instance->id() );
        result->Success();
    } else if ( method == "setBounds" ) {
        instance->SetBounds( GetIntArg( map, "x", 0 ), GetIntArg( map, "y", 0 ),
                             GetIntArg( map, "width", 0 ),
                             GetIntArg( map, "height", 0 ) );
        result->Success();
    } else if ( method == "setVisible" ) {
        instance->SetVisible( GetBoolArg( map, "visible", true ) );
        result->Success();
    } else if ( method == "setClipRect" ) {
        const flutter::EncodableValue *rect_value = FindArg( map, "rect" );
        if ( const auto *rect_map =
                 rect_value ? std::get_if<flutter::EncodableMap>( rect_value )
                            : nullptr ) {
            instance->SetClipRect(
                true, GetIntArg( *rect_map, "x", 0 ),
                GetIntArg( *rect_map, "y", 0 ),
                GetIntArg( *rect_map, "width", 0 ),
                GetIntArg( *rect_map, "height", 0 ) );
        } else {
            instance->SetClipRect( false, 0, 0, 0, 0 );
        }
        result->Success();
    } else if ( method == "isVisible" ) {
        result->Success( flutter::EncodableValue( instance->IsVisible() ) );
    } else if ( method == "setClickThrough" ) {
        instance->SetClickThrough( GetBoolArg( map, "enable", false ) );
        result->Success();
    } else if ( method == "isClickThrough" ) {
        result->Success(
            flutter::EncodableValue( instance->IsClickThrough() ) );
    } else if ( method == "setFocus" ) {
        instance->SetFocus();
        result->Success();
    } else if ( method == "setZoomFactor" ) {
        instance->SetZoomFactor( GetDoubleArg( map, "factor", 1.0 ) );
        result->Success();
    } else if ( method == "getZoomFactor" ) {
        result->Success( flutter::EncodableValue( instance->GetZoomFactor() ) );
    } else if ( method == "navigate" ) {
        result->Success( flutter::EncodableValue(
            instance->Navigate( GetStringArg( map, "url" ) ) ) );
    } else if ( method == "navigateToString" ) {
        result->Success( flutter::EncodableValue(
            instance->NavigateToString( GetStringArg( map, "html" ) ) ) );
    } else if ( method == "postWebMessage" ||
                method == "postWebMessageToAllFrames" ) {
        nlohmann::json message;
        if ( !ParseJsonText( GetStringArg( map, "json" ), message ) ) {
            result->Error( "invalid_json", "消息内容不是合法 JSON" );
            return;
        }
        const bool ok = method == "postWebMessage"
                            ? instance->PostWebMessage( message )
                            : instance->PostWebMessageToAllFrames( message );
        result->Success( flutter::EncodableValue( ok ) );
    } else if ( method == "executeScript" ) {
        auto shared_result =
            std::make_shared<
                std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>>>(
                std::move( result ) );
        bool started = instance->ExecuteScript(
            GetStringArg( map, "script" ),
            [shared_result]( const std::string &value ) {
                ( *shared_result )->Success( flutter::EncodableValue( value ) );
            } );
        if ( !started ) {
            ( *shared_result )->Error( "not_ready", "WebView 尚未创建完成" );
        }
    } else if ( method == "addScriptOnDocumentCreated" ) {
        auto shared_result =
            std::make_shared<
                std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>>>(
                std::move( result ) );
        bool started = instance->AddScriptOnDocumentCreated(
            GetStringArg( map, "script" ),
            [shared_result]( const std::string &value ) {
                ( *shared_result )->Success( flutter::EncodableValue( value ) );
            } );
        if ( !started ) {
            ( *shared_result )->Error( "not_ready", "WebView 尚未创建完成" );
        }
    } else if ( method == "addWebResourceRequestedFilter" ) {
        result->Success( flutter::EncodableValue(
            instance->AddWebResourceRequestedFilter( GetStringArg( map, "uri" ),
                                                     GetIntArg( map, "context", 0 ) ) ) );
    } else if ( method == "removeWebResourceRequestedFilter" ) {
        result->Success( flutter::EncodableValue(
            instance->RemoveWebResourceRequestedFilter(
                GetStringArg( map, "uri" ), GetIntArg( map, "context", 0 ) ) ) );
    } else if ( method == "setRequestInterception" ) {
        instance->SetRequestInterceptionEnabled(
            GetBoolArg( map, "enabled", false ) );
        result->Success();
    } else if ( method == "setResponseObserving" ) {
        instance->SetResponseObservingEnabled(
            GetBoolArg( map, "enabled", false ) );
        result->Success();
    } else if ( method == "resolveRequest" ) {
        const bool resolved = instance->ResolveRequest(
            static_cast<int64_t>( GetDoubleArg( map, "requestId", 0 ) ),
            GetBoolArg( map, "allow", true ), GetIntArg( map, "statusCode", 200 ),
            GetStringArg( map, "reasonPhrase", "OK" ),
            ParseHeaders( map, "headers" ), ParseBytes( map, "body" ) );
        result->Success( flutter::EncodableValue( resolved ) );
    } else if ( method == "bind" ) {
        // 绑定登记在原生侧，实际处理交给 Dart 的 nativeCall 事件
        instance->Bind( GetStringArg( map, "name" ) );
        result->Success();
    } else if ( method == "unbind" ) {
        instance->Unbind( GetStringArg( map, "name" ) );
        result->Success();
    } else if ( method == "getBoundNames" ) {
        flutter::EncodableList names;
        for ( const auto &name : instance->GetBoundNames() ) {
            names.push_back( flutter::EncodableValue( name ) );
        }
        result->Success( flutter::EncodableValue( names ) );
    } else if ( method == "resolveNativeCall" ) {
        nlohmann::json payload;
        if ( !ParseJsonText( GetStringArg( map, "result" ), payload ) ) {
            result->Error( "invalid_json", "返回内容不是合法 JSON" );
            return;
        }
        const bool ok = GetBoolArg( map, "ok", true );
        const bool resolved = instance->ResolveNativeCall(
            GetStringArg( map, "callId" ), ok, payload,
            GetStringArg( map, "error" ) );
        result->Success( flutter::EncodableValue( resolved ) );
    } else if ( method == "goBack" ) {
        instance->GoBack();
        result->Success();
    } else if ( method == "goForward" ) {
        instance->GoForward();
        result->Success();
    } else if ( method == "canGoBack" ) {
        result->Success( flutter::EncodableValue( instance->CanGoBack() ) );
    } else if ( method == "canGoForward" ) {
        result->Success( flutter::EncodableValue( instance->CanGoForward() ) );
    } else if ( method == "reload" ) {
        instance->Reload();
        result->Success();
    } else if ( method == "stop" ) {
        instance->Stop();
        result->Success();
    } else if ( method == "openDevTools" ) {
        instance->OpenDevTools();
        result->Success();
    } else if ( method == "getSource" ) {
        result->Success( flutter::EncodableValue( instance->GetSource() ) );
    } else if ( method == "getDocumentTitle" ) {
        result->Success(
            flutter::EncodableValue( instance->GetDocumentTitle() ) );
    } else if ( method == "getBrowserVersion" ) {
        result->Success(
            flutter::EncodableValue( instance->GetBrowserVersion() ) );
    } else if ( method == "setUserAgent" ) {
        result->Success( flutter::EncodableValue(
            instance->SetUserAgent( GetStringArg( map, "userAgent" ) ) ) );
    } else if ( method == "getUserAgent" ) {
        result->Success( flutter::EncodableValue( instance->GetUserAgent() ) );
    } else {
        result->NotImplemented();
    }
}

} // namespace windows_plus