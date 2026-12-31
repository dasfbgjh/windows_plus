#ifndef FLUTTER_PLUGIN_WINDOWS_PLUS_WEBVIEW_CONTROLLER_H_
#define FLUTTER_PLUGIN_WINDOWS_PLUS_WEBVIEW_CONTROLLER_H_

#include <flutter/encodable_value.h>
#include <flutter/event_channel.h>
#include <flutter/event_sink.h>
#include <flutter/method_call.h>
#include <flutter/method_channel.h>
#include <flutter/method_result.h>
#include <flutter/plugin_registrar_windows.h>
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"
#include "webview2/WebView2.h"

namespace windows_plus {

/// WebView2Loader.dll 导出的公共 API 函数类型
using CreateEnvFn = HRESULT( STDAPICALLTYPE * )( PCWSTR, PCWSTR,
                                              ICoreWebView2EnvironmentOptions *,
                                              ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler * );

/// EmbeddedBrowserWebView.dll 导出的内部 API 函数类型
using CreateEnvInternalFn = HRESULT( STDAPICALLTYPE * )(
    bool, int, PCWSTR, IUnknown *,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler * );

/// WebView2 运行时的来源
enum class WebViewRuntimeType { Installed, Embedded };

/**
 * @brief WebView2 初始化配置
 *
 * 与 temp/WebView.h 中的 Config 保持一致，通过 MethodChannel 以 Map 形式传入。
 */
struct WebViewConfig {
    std::string browser_path;                  ///< 内置 Runtime 所在目录（为空则查找系统安装的 Runtime）
    std::string user_data_dir;                 ///< 用户数据目录（为空则使用 exe 目录下的 windows_plus_webview）
    std::string initial_url;                   ///< 创建完成后自动导航的地址
    std::string additional_browser_arguments;  ///< 额外的浏览器启动参数
    bool disable_web_security = false;         ///< 是否关闭同源策略（--disable-web-security）
    bool dev_tools_enabled = true;             ///< 是否允许打开开发者工具
    bool console_enabled = true;               ///< 是否拦截并转发 console 输出
    bool status_bar_enabled = false;           ///< 是否显示状态栏
    bool default_context_menus_enabled = true; ///< 是否允许默认右键菜单
    bool zoom_control_enabled = false;         ///< 是否允许 Ctrl+滚轮缩放
    bool script_enabled = true;                ///< 是否允许执行脚本
    bool web_message_enabled = true;           ///< 是否允许 postMessage 通信
    bool transparent_background = false;       ///< 是否使用透明背景

    /// 从 MethodChannel 传入的 Map 解析配置，缺失字段使用默认值
    static WebViewConfig FromEncodableMap( const flutter::EncodableMap &map );
};

/**
 * @brief 单个 WebView2 实例
 *
 * 负责加载 WebView2 Runtime、创建环境与控制器、注册事件回调，
 * 并把事件通过 EventChannel 转发给 Dart 侧。
 */
class WebViewInstance {
public:
    /// 创建结果回调，success 为 true 表示环境与控制器均已就绪
    using CreateCallback = std::function<void( bool success )>;
    /// 脚本执行结果回调，参数为 JSON 字符串
    using ScriptCallback = std::function<void( const std::string &result )>;
    /// 事件发送器，把事件交给插件统一转发
    using EventEmitter = std::function<void( flutter::EncodableValue event )>;
    /// JS 端可调用的原生函数回调，参数为 JS 传入的参数数组
    ///
    /// 返回值会被 JSON 序列化后回传给 JS 的 Promise。
    using NativeCallback =
        std::function<nlohmann::json( const nlohmann::json &args )>;

    WebViewInstance( int64_t id, HWND view_hwnd, EventEmitter emitter );
    ~WebViewInstance();

    WebViewInstance( const WebViewInstance & ) = delete;
    WebViewInstance &operator=( const WebViewInstance & ) = delete;

    int64_t id() const {
        return id_;
    }
    bool created() const {
        return created_;
    }
    /// 创建失败时返回失败阶段与 HRESULT 描述（UTF-8），成功时为空
    const std::string &create_error() const {
        return create_error_;
    }

    // ── 生命周期 ────────────────────────────────────────────

    /// 启动 WebView2 创建流程，失败时返回 false 且不会触发回调
    bool Create( const WebViewConfig &config, CreateCallback on_created );
    /// 释放全部 COM 资源，可重复调用
    void Dispose();

    // ── 布局与显示 ──────────────────────────────────────────

    /// 设置初始逻辑坐标（在控制器就绪前调用会被暂存）
    void SetInitialBounds( int x, int y, int width, int height );
    /// 设置逻辑坐标（相对 Flutter 视图客户区，内部按 DPI 换算为物理像素）
    void SetBounds( int x, int y, int width, int height );
    /// 设置容器窗口的可见区域（逻辑坐标，相对控件左上角）
    ///
    /// 通过窗口区域裁剪原生子窗口，被父级滚动、折叠等裁掉的部分不会绘制，
    /// 也不会响应鼠标。传 has_clip 为 false 表示取消裁剪、恢复完整窗口。
    void SetClipRect( bool has_clip, int x, int y, int width, int height );
    void SetVisible( bool visible );
    bool IsVisible() const;
    /// 开启后鼠标事件穿透到下层 Flutter 内容，WebView 自身不再响应鼠标
    void SetClickThrough( bool enable );
    bool IsClickThrough() const {
        return click_through_;
    }
    void SetFocus();
    void SetZoomFactor( double factor );
    double GetZoomFactor() const;

    // ── 页面操作 ────────────────────────────────────────────

    bool Navigate( const std::string &url );
    bool NavigateToString( const std::string &html );
    bool PostWebMessage( const nlohmann::json &message );
    bool PostWebMessageToAllFrames( const nlohmann::json &message );
    bool ExecuteScript( const std::string &script, ScriptCallback on_result );
    bool AddScriptOnDocumentCreated( const std::string &script, ScriptCallback on_result );

    // ── JS 绑定 ────────────────────────────────────────────

    /// 绑定一个 JS 可调用的函数，JS 端通过 `window.native[name](...)` 调用
    ///
    /// callback 为空时表示由 Dart 侧处理：原生只把调用转发给 Dart，
    /// 等 Dart 调用 [ResolveNativeCall] 后再把结果回传给页面的 Promise。
    void Bind( const std::string &name, NativeCallback callback = nullptr );
    /// 解绑一个 JS 函数
    void Unbind( const std::string &name );
    /// 已绑定的函数名列表
    std::vector<std::string> GetBoundNames() const;
    /// 回应一次被转发到 Dart 的 JS 调用
    ///
    /// call_id 来自 `nativeCall` 事件的 callId 字段；ok 为 true 时把 result
    /// 作为 Promise 的成功值，否则把 error 作为失败原因。
    bool ResolveNativeCall( const std::string &call_id, bool ok,
                            const nlohmann::json &result,
                            const std::string &error );

    // ── 请求拦截 ────────────────────────────────────────────

    /// 添加 Web 资源过滤器，只有匹配 uri_pattern 的请求才会进入拦截流程
    bool AddWebResourceRequestedFilter( const std::string &uri_pattern,
                                       int context );
    /// 移除 Web 资源过滤器
    bool RemoveWebResourceRequestedFilter( const std::string &uri_pattern,
                                          int context );
    /// 开启后，匹配过滤器的请求会被挂起并转发给 Dart，直到 Dart 回应
    void SetRequestInterceptionEnabled( bool enabled );
    bool IsRequestInterceptionEnabled() const {
        return request_interception_enabled_;
    }
    /// 开启后，匹配过滤器的响应会以只读事件形式转发给 Dart
    void SetResponseObservingEnabled( bool enabled );
    bool IsResponseObservingEnabled() const {
        return response_observing_enabled_;
    }
    /// 回应一个挂起的请求：allow 为 true 时放行，否则用给定内容作为响应
    bool ResolveRequest( int64_t request_id, bool allow, int status_code,
                         const std::string &reason_phrase,
                         const std::vector<std::pair<std::string, std::string>>
                             &headers,
                         const std::vector<uint8_t> &body );

    void GoBack();
    void GoForward();
    bool CanGoBack() const;
    bool CanGoForward() const;
    void Reload();
    void Stop();
    void OpenDevTools();

    // ── 状态查询 ────────────────────────────────────────────

    std::string GetSource() const;
    std::string GetDocumentTitle() const;
    std::string GetBrowserVersion() const;
    bool SetUserAgent( const std::string &user_agent );
    std::string GetUserAgent() const;

private:
    // ── Runtime 加载 ────────────────────────────────────────

    bool LoadWebView2();
    bool TryLoadViaWebView2Loader();
    bool TryLoadBuiltin();
    struct ClientInfo {
        bool found = false;
        std::wstring dll_path;
        WebViewRuntimeType runtime_type = WebViewRuntimeType::Installed;
    };
    ClientInfo FindInstalledClient( bool system ) const;
    ClientInfo FindEmbeddedClient( const std::wstring &dir ) const;
    std::wstring MakeClientDllPath( const std::wstring &dir ) const;
    std::wstring RuntimeVersion() const;

    // ── 创建流程 ────────────────────────────────────────────

    void OnEnvCompleted( HRESULT hr, ICoreWebView2Environment *env );
    void OnControllerCompleted( HRESULT hr, ICoreWebView2Controller *controller );
    void FinishCreate( bool success );
    /// 记录创建失败的阶段与 HRESULT，便于调用方定位问题
    void SetCreateError( const char *stage, HRESULT hr );
    void ApplySettings();
    void ApplyBounds();
    void RegisterEventHandlers();
    void UnregisterEventHandlers();
    void InjectConsoleInterceptor();

    // ── 请求拦截 ────────────────────────────────────────────

    void OnWebResourceRequested( ICoreWebView2WebResourceRequestedEventArgs *args );
    void OnWebResourceResponseReceived(
        ICoreWebView2WebResourceResponseReceivedEventArgs *args );
    /// 放行并释放全部挂起的请求（关闭拦截或销毁实例时使用）
    void ReleasePendingRequests();

    // ── 消息处理 ────────────────────────────────────────────

    /// 解析页面发来的 JSON 消息，按类型分发给 JS 绑定 / console / 普通消息
    void HandleRawMessage( const std::string &raw_json, ICoreWebView2Frame2 *frame );
    /// 处理 console 拦截消息，非 console 消息返回 false
    bool HandleConsoleMessage( const nlohmann::json &message );
    /// 处理 JS 调用原生的 RPC 消息，非 RPC 消息返回 false
    bool HandleBindCall( const nlohmann::json &message, ICoreWebView2Frame2 *frame );
    /// 把 RPC 响应回给发起调用的文档（frame 为空表示顶层文档）
    void PostNativeCallResponse( ICoreWebView2Frame2 *frame,
                                 const std::string &call_id, bool ok,
                                 const nlohmann::json &result,
                                 const std::string &error );
    void PostWebMessageToFrame( ICoreWebView2Frame2 *frame,
                                const nlohmann::json &message );
    /// 生成注入页面的 JS 桥架脚本（window.native + Promise RPC）
    static std::string GenerateInjectBindings(
        const std::vector<std::string> &names );
    /// 把桥架脚本注入当前文档，并注册到之后每个新建文档
    void InjectBindings( const std::vector<std::string> &names );
    void RegisterFrame( ICoreWebView2Frame2 *frame );
    void UnregisterFrame( ICoreWebView2Frame2 *frame );
    std::vector<ICoreWebView2Frame2 *> SnapshotFrames();

    // ── 宿主容器窗口 ────────────────────────────────────────

    /// 在 Flutter 视图下创建一个子窗口作为 WebView2 的父容器
    bool CreateHostWindow();
    void DestroyHostWindow();
    /// 把容器窗口同步到当前逻辑坐标，并让 WebView 填满容器
    void ApplyHostBounds();
    /// 把 [clip_rect_] 换算为物理像素后应用到容器窗口区域
    void ApplyClip();
    /// 把 [click_through_] 应用到容器窗口及其所有子孙窗口
    void ApplyClickThrough();
    /// 仅把 WebView 填满容器客户区（容器自身尺寸变化时使用）
    void ApplyControllerBounds();
    static LRESULT CALLBACK HostWndProc( HWND hwnd, UINT message,
                                         WPARAM wparam, LPARAM lparam );

    // ── 工具方法 ────────────────────────────────────────────

    UINT Dpi() const;
    int Scale( int logical ) const;
    std::string CoMemToUtf8( LPWSTR text ) const;
    void EmitEvent( const char *type, flutter::EncodableMap payload );

    struct FrameTokens {
        EventRegistrationToken message = {};
        EventRegistrationToken destroyed = {};
    };

    int64_t id_ = 0;
    /// WebView2 控制器的父窗口，即容器窗口
    HWND parent_hwnd_ = nullptr;
    /// 容器窗口，挂在 Flutter 视图之下
    HWND host_hwnd_ = nullptr;
    /// Flutter 视图窗口
    HWND view_hwnd_ = nullptr;
    EventEmitter emitter_;
    WebViewConfig config_;

    bool creating_ = false;
    bool created_ = false;
    bool ole_initialized_ = false;
    std::string create_error_;
    CreateCallback create_callback_;
    /// 异步回调到达时用于判断实例是否已被释放
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>( true );

    bool has_bounds_ = false;
    RECT logical_bounds_ = {};
    /// 是否按 [clip_rect_] 裁剪容器窗口
    bool has_clip_ = false;
    /// 裁剪区域，逻辑坐标，相对控件左上角
    RECT clip_rect_ = {};
    /// 是否已给容器窗口设置过区域
    bool clip_applied_ = false;
    /// 上一次应用到窗口的区域，物理像素，用于跳过重复设置
    RECT applied_clip_ = {};
    bool visible_ = true;
    /// 是否让鼠标事件穿透到下层 Flutter 内容
    bool click_through_ = false;

    HMODULE client_dll_ = nullptr;
    CreateEnvFn create_env_fn_ = nullptr;
    CreateEnvInternalFn create_env_internal_fn_ = nullptr;
    WebViewRuntimeType runtime_type_ = WebViewRuntimeType::Installed;

    ICoreWebView2Environment *environment_ = nullptr;
    ICoreWebView2Controller *controller_ = nullptr;
    ICoreWebView2 *webview_ = nullptr;
    ICoreWebView2Settings *settings_ = nullptr;

    EventRegistrationToken navigation_completed_token_ = {};
    EventRegistrationToken navigation_starting_token_ = {};
    EventRegistrationToken web_message_received_token_ = {};
    EventRegistrationToken document_title_changed_token_ = {};
    EventRegistrationToken window_close_requested_token_ = {};
    EventRegistrationToken new_window_requested_token_ = {};
    EventRegistrationToken frame_created_token_ = {};
    EventRegistrationToken web_resource_requested_token_ = {};
    EventRegistrationToken web_resource_response_received_token_ = {};

    /// 一个已挂起、等待 Dart 回应的请求
    struct PendingRequest {
        ICoreWebView2Deferral *deferral = nullptr;
        ICoreWebView2WebResourceRequestedEventArgs *args = nullptr;
    };
    bool request_interception_enabled_ = false;
    bool response_observing_enabled_ = false;
    int64_t next_request_id_ = 1;
    std::mutex pending_mutex_;
    std::map<int64_t, PendingRequest> pending_requests_;

    /// 创建完成前登记的过滤器，WebView2 就绪后补注册
    std::mutex filters_mutex_;
    std::vector<std::pair<std::string, int>> pending_filters_;
    /// 把 [pending_filters_] 中缓存的过滤器应用到 WebView2
    void ApplyPendingFilters();

    /// 一个已转发给 Dart、等待回应的 JS 调用
    struct PendingNativeCall {
        ICoreWebView2Frame2 *frame = nullptr;
        /// JS 侧生成的调用 ID，回填响应时必须原样带回
        std::string js_id;
    };
    /// 已注册到"文档创建时执行"的桥架脚本 ID
    ///
    /// 用独立对象持有，异步回调可在实例销毁后安全写入；
    /// 方法集合变化时按 ID 移除旧脚本再重新注册，避免旧定义残留。
    struct BindingScriptRegistry {
        std::mutex mutex;
        std::wstring script_id;
    };
    mutable std::mutex bindings_mutex_;
    std::map<std::string, NativeCallback> bindings_;
    std::shared_ptr<BindingScriptRegistry> binding_scripts_ =
        std::make_shared<BindingScriptRegistry>();
    std::mutex native_calls_mutex_;
    std::map<std::string, PendingNativeCall> pending_native_calls_;
    /// 原生侧分配的调用 ID 自增计数，避免不同 frame 的 JS ID 重名
    int64_t next_native_call_id_ = 1;

    std::mutex frames_mutex_;
    std::map<ICoreWebView2Frame2 *, FrameTokens> frames_;
};

/**
 * @brief WebView2 插件的 Dart 侧入口
 *
 * 管理多个 WebViewInstance，统一负责 MethodChannel 调用分发与事件转发。
 */
class WebViewController : public flutter::Plugin {
public:
    static void RegisterWithRegistrar( flutter::PluginRegistrarWindows *registrar );

    explicit WebViewController( flutter::PluginRegistrarWindows *registrar );
    ~WebViewController() override;

    WebViewController( const WebViewController & ) = delete;
    WebViewController &operator=( const WebViewController & ) = delete;

private:
    void HandleMethodCall( const flutter::MethodCall<flutter::EncodableValue> &call,
                           std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>> result );

    /// 解析插件所在的顶层窗口句柄
    HWND ResolveParentHwnd();
    WebViewInstance *FindInstance( const flutter::EncodableMap &args ) const;
    void EmitEvent( flutter::EncodableValue event );

    flutter::PluginRegistrarWindows *registrar_ = nullptr;
    std::unique_ptr<flutter::MethodChannel<flutter::EncodableValue>> channel_;
    std::unique_ptr<flutter::EventChannel<flutter::EncodableValue>> event_channel_;
    std::unique_ptr<flutter::EventSink<flutter::EncodableValue>> sink_;

    std::map<int64_t, std::unique_ptr<WebViewInstance>> instances_;
    int64_t next_id_ = 1;
};

} // namespace windows_plus

#endif // FLUTTER_PLUGIN_WINDOWS_PLUS_WEBVIEW_CONTROLLER_H_