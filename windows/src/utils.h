#ifndef FLUTTER_PLUGIN_WINDOWS_PLUS_UTILS_H_
#define FLUTTER_PLUGIN_WINDOWS_PLUS_UTILS_H_

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <flutter/event_stream_handler_functions.h>
#include <flutter/standard_method_codec.h>
#include <flutter_windows.h>

namespace windows_plus {

// ── 参数读取工具 ──────────────────────────────────────────────

inline const flutter::EncodableValue *FindArg( const flutter::EncodableMap &args,
                                               const char *key ) {
    auto it = args.find( flutter::EncodableValue( key ) );
    return it == args.end() ? nullptr : &it->second;
}

inline double AsDouble( const flutter::EncodableValue &value, double default_value ) {
    if ( const auto *d = std::get_if<double>( &value ) ) {
        return *d;
    }
    if ( const auto *i = std::get_if<int32_t>( &value ) ) {
        return static_cast<double>( *i );
    }
    if ( const auto *i = std::get_if<int64_t>( &value ) ) {
        return static_cast<double>( *i );
    }
    return default_value;
}

inline bool AsBool( const flutter::EncodableValue &value, bool default_value ) {
    if ( const auto *b = std::get_if<bool>( &value ) ) {
        return *b;
    }
    if ( const auto *i = std::get_if<int32_t>( &value ) ) {
        return *i != 0;
    }
    if ( const auto *i = std::get_if<int64_t>( &value ) ) {
        return *i != 0;
    }
    return default_value;
}

inline std::string AsString( const flutter::EncodableValue &value,
                             const std::string &default_value ) {
    if ( const auto *s = std::get_if<std::string>( &value ) ) {
        return *s;
    }
    return default_value;
}

inline bool GetBoolArg( const flutter::EncodableMap &args,
                        const char *key,
                        bool default_value ) {
    const auto *value = FindArg( args, key );
    return value ? AsBool( *value, default_value ) : default_value;
}

inline int GetIntArg( const flutter::EncodableMap &args,
                      const char *key,
                      int default_value ) {
    const auto *value = FindArg( args, key );
    if ( !value ) {
        return default_value;
    }
    return static_cast<int>( std::lround( AsDouble( *value, default_value ) ) );
}

inline double GetDoubleArg( const flutter::EncodableMap &args,
                            const char *key,
                            double default_value ) {
    const auto *value = FindArg( args, key );
    return value ? AsDouble( *value, default_value ) : default_value;
}

inline int64_t GetInt64Arg( const flutter::EncodableMap &args,
                            const char *key,
                            int64_t default_value ) {
    const auto *value = FindArg( args, key );
    if ( !value ) {
        return default_value;
    }
    if ( const auto *i = std::get_if<int64_t>( value ) ) {
        return *i;
    }
    if ( const auto *i = std::get_if<int32_t>( value ) ) {
        return *i;
    }
    return static_cast<int64_t>( std::lround( AsDouble( *value, 0 ) ) );
}

inline std::string GetStringArg( const flutter::EncodableMap &args,
                                 const char *key,
                                 const std::string &default_value = {} ) {
    const auto *value = FindArg( args, key );
    return value ? AsString( *value, default_value ) : default_value;
}

// ── 字符串转换 ────────────────────────────────────────────────

inline std::string Utf8FromWideString( const std::wstring &text ) {
    if ( text.empty() ) {
        return {};
    }
    int length = WideCharToMultiByte( CP_UTF8, 0, text.c_str(),
                                      static_cast<int>( text.size() ), nullptr, 0,
                                      nullptr, nullptr );
    if ( length <= 0 ) {
        return {};
    }
    std::string result( static_cast<size_t>( length ), '\0' );
    WideCharToMultiByte( CP_UTF8, 0, text.c_str(), static_cast<int>( text.size() ),
                         result.data(), length, nullptr, nullptr );
    return result;
}

inline std::wstring WideFromUtf8String( const std::string &text ) {
    if ( text.empty() ) {
        return {};
    }
    int length = MultiByteToWideChar( CP_UTF8, 0, text.c_str(),
                                      static_cast<int>( text.size() ), nullptr, 0 );
    if ( length <= 0 ) {
        return {};
    }
    std::wstring result( static_cast<size_t>( length ), L'\0' );
    MultiByteToWideChar( CP_UTF8, 0, text.c_str(), static_cast<int>( text.size() ),
                         result.data(), length );
    return result;
}

// ── 图标加载 ──────────────────────────────────────────────────
// 返回的 HICON 由调用方负责 DestroyIcon（系统共享图标除外）。

// 从文件加载图标；width/height 为 0 时使用图标文件自身的默认尺寸
inline HICON IconFromFile( const std::string &path, int width = 0,
                           int height = 0 ) {
    if ( path.empty() ) {
        return nullptr;
    }
    const std::wstring wide_path = WideFromUtf8String( path );
    if ( wide_path.empty() ) {
        return nullptr;
    }
    DWORD flags = LR_LOADFROMFILE;
    if ( width == 0 && height == 0 ) {
        flags |= LR_DEFAULTSIZE;
    }
    return reinterpret_cast<HICON>(
        LoadImageW( nullptr, wide_path.c_str(), IMAGE_ICON, width, height,
                    flags ) );
}

// 从内存中的 .ico 数据创建图标；width/height 为 0 时保持数据自身尺寸
inline HICON IconFromMemory( const std::vector<uint8_t> &data, int width = 0,
                             int height = 0 ) {
    // 至少需要 6 字节文件头 + 1 个 16 字节目录项
    if ( data.size() < 22 ) {
        return nullptr;
    }

    uint16_t reserved = 0;
    uint16_t type = 0;
    uint16_t count = 0;
    std::memcpy( &reserved, data.data(), 2 );
    std::memcpy( &type, data.data() + 2, 2 );
    std::memcpy( &count, data.data() + 4, 2 );

    if ( reserved != 0 || type != 1 || count == 0 ) {
        return nullptr;
    }
    if ( data.size() < static_cast<size_t>( 6 ) + count * 16 ) {
        return nullptr;
    }

    uint32_t data_size = 0;
    uint32_t data_offset = 0;
    std::memcpy( &data_size, data.data() + 6 + 8, 4 );
    std::memcpy( &data_offset, data.data() + 6 + 12, 4 );

    if ( data_size == 0 ) {
        return nullptr;
    }
    if ( static_cast<size_t>( data_offset ) + data_size > data.size() ) {
        return nullptr;
    }

    HICON icon = CreateIconFromResource(
        const_cast<BYTE *>( data.data() + data_offset ), data_size, TRUE,
        0x00030000 );
    if ( !icon ) {
        return nullptr;
    }

    // 内存图标本身不带尺寸信息，需要缩放时复制一份再释放原图
    if ( width > 0 || height > 0 ) {
        HICON scaled = reinterpret_cast<HICON>(
            CopyImage( icon, IMAGE_ICON, width, height, 0 ) );
        DestroyIcon( icon );
        return scaled;
    }
    return icon;
}

} // namespace windows_plus

#endif // FLUTTER_PLUGIN_WINDOWS_PLUS_UTILS_H_