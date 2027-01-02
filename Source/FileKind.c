#include "FileKind.h"

#include "Theme.h"

#include <string.h>

typedef struct { const char *ext; file_kind_t kind; const char *label; } ext_info_t;

static const ext_info_t k_ext[] = {
    { ".txt",  FILE_KIND_TEXT, "テキスト ドキュメント" },
    { ".md",   FILE_KIND_TEXT, "Markdown ドキュメント" },
    { ".log",  FILE_KIND_TEXT, "テキスト ドキュメント (ログ)" },
    { ".c",    FILE_KIND_TEXT, "C ソース ファイル" },
    { ".h",    FILE_KIND_TEXT, "C ヘッダー ファイル" },
    { ".cpp",  FILE_KIND_TEXT, "C++ ソース ファイル" },
    { ".cc",   FILE_KIND_TEXT, "C++ ソース ファイル" },
    { ".hpp",  FILE_KIND_TEXT, "C++ ヘッダー ファイル" },
    { ".py",   FILE_KIND_TEXT, "Python ファイル" },
    { ".sh",   FILE_KIND_TEXT, "シェル スクリプト" },
    { ".js",   FILE_KIND_TEXT, "JavaScript ファイル" },
    { ".json", FILE_KIND_TEXT, "JSON ファイル" },
    { ".xml",  FILE_KIND_TEXT, "XML ドキュメント" },
    { ".html", FILE_KIND_TEXT, "HTML ドキュメント" },
    { ".htm",  FILE_KIND_TEXT, "HTML ドキュメント" },
    { ".css",  FILE_KIND_TEXT, "CSS ファイル" },
    { ".csv",  FILE_KIND_TEXT, "CSV ファイル" },
    { ".ini",  FILE_KIND_TEXT, "構成設定" },
    { ".cfg",  FILE_KIND_TEXT, "構成設定" },
    { ".conf", FILE_KIND_TEXT, "構成設定" },
    { ".yml",  FILE_KIND_TEXT, "YAML ファイル" },
    { ".yaml", FILE_KIND_TEXT, "YAML ファイル" },
    { ".list", FILE_KIND_TEXT, "テキスト ドキュメント" },
    { ".theme",FILE_KIND_TEXT, "テーマ ファイル" },
    { ".patch",FILE_KIND_TEXT, "パッチ ファイル" },
    { ".reg",  FILE_KIND_TEXT, "レジストリ エントリ" },
    { ".env",  FILE_KIND_TEXT, "環境設定ファイル" },
    { ".desktop", FILE_KIND_DESKTOP, "デスクトップ エントリ" },
    { ".png",  FILE_KIND_IMAGE, "PNG ファイル" },
    { ".jpg",  FILE_KIND_IMAGE, "JPEG ファイル" },
    { ".jpeg", FILE_KIND_IMAGE, "JPEG ファイル" },
    { ".bmp",  FILE_KIND_IMAGE, "ビットマップ イメージ" },
    { ".gif",  FILE_KIND_IMAGE, "GIF ファイル" },
    { ".tga",  FILE_KIND_IMAGE, "TGA ファイル" },
    { ".ico",  FILE_KIND_IMAGE, "アイコン" },
    { ".svg",  FILE_KIND_IMAGE, "SVG ドキュメント" },
    { ".webp", FILE_KIND_IMAGE, "WebP ファイル" },
    { ".exe",  FILE_KIND_WIN_EXE, "アプリケーション" },
    { ".com",  FILE_KIND_WIN_EXE, "MS-DOS アプリケーション" },
    { ".scr",  FILE_KIND_WIN_EXE, "スクリーン セーバー" },
    { ".msi",  FILE_KIND_WIN_MSI, "Windows インストーラー パッケージ" },
    { ".bat",  FILE_KIND_WIN_BATCH, "Windows バッチ ファイル" },
    { ".cmd",  FILE_KIND_WIN_BATCH, "Windows コマンド スクリプト" },
    { ".dll",  FILE_KIND_FILE, "アプリケーション拡張" },
    { ".sys",  FILE_KIND_FILE, "システム ファイル" },
    { ".lnk",  FILE_KIND_FILE, "ショートカット" },
    { ".elf",  FILE_KIND_NATIVE_APP, "ImplusOS アプリケーション" },
    { ".so",   FILE_KIND_FILE, "共有ライブラリ" },
    { ".zip",  FILE_KIND_ARCHIVE, "圧縮 (zip 形式) フォルダー" },
    { ".7z",   FILE_KIND_ARCHIVE, "7Z ファイル" },
    { ".rar",  FILE_KIND_ARCHIVE, "RAR ファイル" },
    { ".tar",  FILE_KIND_ARCHIVE, "TAR アーカイブ" },
    { ".gz",   FILE_KIND_ARCHIVE, "GZ 圧縮ファイル" },
    { ".xz",   FILE_KIND_ARCHIVE, "XZ 圧縮ファイル" },
    { ".bz2",  FILE_KIND_ARCHIVE, "BZ2 圧縮ファイル" },
    { ".zst",  FILE_KIND_ARCHIVE, "Zstandard 圧縮ファイル" },
    { ".deb",  FILE_KIND_ARCHIVE, "Debian パッケージ" },
    { ".iso",  FILE_KIND_ARCHIVE, "ディスク イメージ ファイル" },
    { ".img",  FILE_KIND_ARCHIVE, "ディスク イメージ ファイル" },
    { ".cab",  FILE_KIND_ARCHIVE, "キャビネット ファイル" },
    { ".mp3",  FILE_KIND_AUDIO, "MP3 形式サウンド" },
    { ".wav",  FILE_KIND_AUDIO, "WAV 形式サウンド" },
    { ".ogg",  FILE_KIND_AUDIO, "OGG 形式サウンド" },
    { ".flac", FILE_KIND_AUDIO, "FLAC 形式サウンド" },
    { ".mp4",  FILE_KIND_VIDEO, "MP4 ビデオ" },
    { ".webm", FILE_KIND_VIDEO, "WebM ビデオ" },
    { ".mkv",  FILE_KIND_VIDEO, "MKV ビデオ" },
    { ".pdf",  FILE_KIND_DOCUMENT, "PDF ドキュメント" },
    { ".doc",  FILE_KIND_DOCUMENT, "Word 97-2003 文書" },
    { ".docx", FILE_KIND_DOCUMENT, "Word 文書" },
    { ".xls",  FILE_KIND_DOCUMENT, "Excel 97-2003 ワークシート" },
    { ".xlsx", FILE_KIND_DOCUMENT, "Excel ワークシート" },
    { ".ppt",  FILE_KIND_DOCUMENT, "PowerPoint 97-2003 プレゼンテーション" },
    { ".pptx", FILE_KIND_DOCUMENT, "PowerPoint プレゼンテーション" },
    { ".ttf",  FILE_KIND_FILE, "TrueType フォント ファイル" },
    { ".otf",  FILE_KIND_FILE, "OpenType フォント ファイル" },
    { ".crdownload", FILE_KIND_FILE, "Chromium系ブラウザ ダウンロード中のファイル" },
    { ".part", FILE_KIND_FILE, "ダウンロード中のファイル" },
};

static const ext_info_t *ext_lookup(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (dot == NULL || dot == name) return NULL;
    for (size_t i = 0; i < sizeof(k_ext) / sizeof(k_ext[0]); ++i) {

        if (strcmp(k_ext[i].ext, ".elf") == 0) {
            if (strcmp(dot, ".elf") == 0) return &k_ext[i];
            continue;
        }
        if (strcasecmp(dot, k_ext[i].ext) == 0) return &k_ext[i];
    }
    return NULL;
}

file_kind_t file_kind_of(const char *name, bool is_dir)
{
    if (is_dir) return FILE_KIND_FOLDER;
    const ext_info_t *x = ext_lookup(name);
    return x ? x->kind : FILE_KIND_FILE;
}

const char *file_kind_name(const char *name)
{
    const ext_info_t *x = ext_lookup(name);
    return x ? x->label : NULL;
}

uint32_t file_kind_color(file_kind_t kind, uint32_t other)
{
    switch (kind) {
    case FILE_KIND_FOLDER:     return THEME_CONTENT_FOLDER;
    case FILE_KIND_IMAGE:      return THEME_CONTENT_IMAGE;
    case FILE_KIND_DESKTOP:
    case FILE_KIND_WIN_EXE:
    case FILE_KIND_WIN_MSI:    return THEME_CONTENT_PROGRAM;
    case FILE_KIND_WIN_BATCH:  return THEME_CONTENT_SCRIPT;
    case FILE_KIND_NATIVE_APP: return THEME_CONTENT_APP;
    case FILE_KIND_ARCHIVE:    return THEME_CONTENT_ARCHIVE;
    default:              return other;
    }
}
