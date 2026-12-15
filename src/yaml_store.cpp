#include "yaml_store.h"
#include "shell_utils.h"
#include "image_processor.h"

#include <windows.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <iomanip>

namespace fs = std::filesystem;

namespace mydesk {

namespace {

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::string TrimA(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Strips trailing `# comment` outside quotes, then unquotes `"..."` or `'...'`
std::string CleanYamlValue(const std::string& raw) {
    std::string s = TrimA(raw);
    if (s.empty()) return {};

    if (s.front() == '\"') {
        std::string out;
        for (size_t i = 1; i < s.size(); ++i) {
            if (s[i] == '\"') break;
            if (s[i] == '\\' && i + 1 < s.size()) {
                char n = s[++i];
                if (n == '\"') out += '\"';
                else if (n == '\\') out += '\\';
                else if (n == 'n') out += '\n';
                else out += n;
            } else {
                out += s[i];
            }
        }
        return out;
    }
    if (s.front() == '\'') {
        size_t endQ = s.find('\'', 1);
        return (endQ != std::string::npos) ? s.substr(1, endQ - 1) : s.substr(1);
    }

    // Unquoted: strip inline `# comment` (only when preceded by whitespace)
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '#' && (i == 0 || s[i - 1] == ' ' || s[i - 1] == '\t')) {
            s = TrimA(s.substr(0, i));
            break;
        }
    }
    return s;
}

std::string QuoteYaml(const std::wstring& w) {
    std::string u = WideToUtf8(w);
    std::string out = "\"";
    for (char c : u) {
        if (c == '\"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else out += c;
    }
    out += "\"";
    return out;
}

bool ParseBoolA(const std::string& v, bool defVal) {
    if (v == "true" || v == "True" || v == "yes" || v == "1") return true;
    if (v == "false" || v == "False" || v == "no" || v == "0") return false;
    return defVal;
}

float ParseFloatA(const std::string& v, float defVal) {
    if (v.empty()) return defVal;
    try { return std::stof(v); } catch (...) { return defVal; }
}

int ParseIntA(const std::string& v, int defVal) {
    if (v.empty()) return defVal;
    try { return std::stoi(v); } catch (...) { return defVal; }
}

bool SplitKeyVal(const std::string& line, std::string& outKey, std::string& outVal) {
    size_t colon = line.find(':');
    if (colon == std::string::npos) return false;
    outKey = TrimA(line.substr(0, colon));
    outVal = CleanYamlValue(line.substr(colon + 1));
    return !outKey.empty();
}

} // namespace

std::wstring YamlStore::GetConfigYamlPath() {
    return (fs::path(ShellUtils::GetDataDirectory()) / L"config.yaml").wstring();
}

std::wstring YamlStore::GetThemesRootDir() {
    std::error_code ec;
    fs::path p = fs::path(ShellUtils::GetDataDirectory()) / L"themes";
    fs::create_directories(p, ec);
    return p.wstring();
}

std::wstring YamlStore::GetPresetsRootDir() {
    std::error_code ec;
    fs::path p = fs::path(ShellUtils::GetDataDirectory()) / L"presets";
    fs::create_directories(p, ec);
    return p.wstring();
}

AppConfig YamlStore::CreateDefaultConfig() {
    AppConfig cfg;
    cfg.activeTheme = L"default";
    cfg.dockEdge = DockEdge::Top;
    cfg.themeMode = ThemeMode::System;
    cfg.autoHide = true;
    cfg.doubleClickLaunch = true;
    cfg.baseIconDip = 46.0f;
    cfg.maxHoverScale = 1.55f;
    cfg.waveRadiusDip = 115.0f;

    auto addIfExists = [&](const std::wstring& path, const std::wstring& key,
                           const std::wstring& name, bool sep = false) {
        std::error_code ec;
        if (fs::exists(path, ec)) {
            ShortcutItem it = ShellUtils::CreateItemFromPath(path, key);
            it.name = name;
            it.separatorBefore = sep;
            cfg.items.push_back(std::move(it));
        }
    };

    // 1. Recycle Bin
    {
        ShortcutItem bin;
        bin.id = ShellUtils::GenerateId();
        bin.key = L"recycle_bin";
        bin.name = L"回收站";
        bin.targetPath = L"shell:RecycleBinFolder";
        bin.nativeIconPath = bin.targetPath;
        cfg.items.push_back(std::move(bin));
    }

    // 2. Common built-in Windows apps (center anchor: Edge)
    {
        addIfExists(L"C:\\Windows\\explorer.exe", L"explorer", L"文件资源管理器", true);

        const std::wstring edgePaths[] = {
            L"C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe",
            L"C:\\Program Files\\Microsoft\\Edge\\Application\\msedge.exe"
        };
        for (const auto& ep : edgePaths) {
            std::error_code ec;
            if (fs::exists(ep, ec)) {
                ShortcutItem edge = ShellUtils::CreateItemFromPath(ep, L"edge");
                edge.name = L"Edge";
                cfg.items.push_back(std::move(edge));
                break;
            }
        }

        addIfExists(L"C:\\Windows\\notepad.exe", L"notepad", L"记事本");
        addIfExists(L"C:\\Windows\\System32\\calc.exe", L"calc", L"计算器");
    }

    // 3. PowerShell
    {
        addIfExists(L"C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe", L"powershell", L"PowerShell", true);
    }

    return cfg;
}

void YamlStore::EnsureBootstrapped(IWICImagingFactory* /*wic*/) {
    std::error_code ec;
    fs::path themesRoot(GetThemesRootDir());
    fs::create_directories(GetPresetsRootDir(), ec);

    // 1. Ensure `default` (native system icons theme)
    fs::path defaultDir = themesRoot / L"default";
    if (!fs::exists(defaultDir / L"theme.yaml", ec)) {
        fs::create_directories(defaultDir, ec);
        ThemePack defTheme;
        defTheme.id = L"default";
        defTheme.displayName = L"原版系统图标";
        defTheme.useNativeIcons = true;
        SaveTheme(defTheme);
    }

    // 2. Ensure `config.yaml`
    fs::path cfgPath(GetConfigYamlPath());
    if (!fs::exists(cfgPath, ec)) {
        AppConfig defCfg = CreateDefaultConfig();
        SaveConfig(defCfg);
    }
}

bool YamlStore::SaveTheme(const ThemePack& theme) {
    std::error_code ec;
    fs::path dir = fs::path(GetThemesRootDir()) / theme.id;
    fs::create_directories(dir / L"icons", ec);
    std::ofstream ofs(dir / L"theme.yaml", std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;

    ofs << "# =========================================================\n";
    ofs << "# Mydesk 主题描述文件（把 256x256 图标放进同级 icons 文件夹即可自动匹配）\n";
    ofs << "# =========================================================\n";
    ofs << "displayName: " << QuoteYaml(theme.displayName) << "\n";
    ofs << "useNativeIcons: " << (theme.useNativeIcons ? "true" : "false") << "\n";
    if (!theme.useNativeIcons && !theme.iconMap.empty()) {
        ofs << "icons:\n";
        std::vector<std::wstring> keys;
        for (const auto& kv : theme.iconMap) keys.push_back(kv.first);
        std::sort(keys.begin(), keys.end());
        for (const auto& k : keys) {
            fs::path p(theme.iconMap.at(k));
            std::wstring rel = L"icons/" + p.filename().wstring();
            ofs << "  " << WideToUtf8(k) << ": " << QuoteYaml(rel) << "\n";
        }
    }
    return true;
}

ThemePack YamlStore::LoadTheme(const std::wstring& themeId) {
    ThemePack t;
    t.id = themeId.empty() ? L"default" : themeId;
    t.displayName = (t.id == L"default") ? L"原版系统图标" : t.id;
    t.useNativeIcons = (t.id == L"default");

    std::error_code ec;
    fs::path dir = fs::path(GetThemesRootDir()) / t.id;
    fs::path yamlPath = dir / L"theme.yaml";
    if (fs::exists(yamlPath, ec)) {
        std::ifstream ifs(yamlPath, std::ios::binary);
        std::string line;
        bool inIcons = false;
        while (std::getline(ifs, line)) {
            std::string trimmed = TrimA(line);
            if (trimmed.empty() || trimmed[0] == '#') continue;
            bool indented = (line[0] == ' ' || line[0] == '\t');
            std::string k, v;
            if (!SplitKeyVal(trimmed, k, v)) continue;

            if (!indented) {
                inIcons = (k == "icons");
                if (k == "displayName") t.displayName = Utf8ToWide(v);
                else if (k == "useNativeIcons") t.useNativeIcons = ParseBoolA(v, false);
            } else if (inIcons && !v.empty()) {
                fs::path iconPath = fs::path(Utf8ToWide(v));
                if (iconPath.is_relative()) iconPath = dir / iconPath;
                if (fs::exists(iconPath, ec)) {
                    t.iconMap[Utf8ToWide(k)] = iconPath.wstring();
                }
            }
        }
    }

    // Also auto-discover any `<key>.png` dropped directly into `themes/<id>/icons/`!
    fs::path iconsDir = dir / L"icons";
    if (!t.useNativeIcons && fs::exists(iconsDir, ec)) {
        for (const auto& entry : fs::directory_iterator(iconsDir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            std::wstring ext = entry.path().extension().wstring();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
            if (ext == L".png" || ext == L".ico" || ext == L".webp" || ext == L".jpg") {
                std::wstring key = entry.path().stem().wstring();
                if (t.iconMap.find(key) == t.iconMap.end()) {
                    t.iconMap[key] = entry.path().wstring();
                }
            }
        }
    }
    return t;
}

std::vector<ThemePack> YamlStore::LoadAllThemes() {
    std::vector<ThemePack> list;
    std::error_code ec;
    fs::path root(GetThemesRootDir());
    if (!fs::exists(root, ec)) return list;

    for (const auto& entry : fs::directory_iterator(root, ec)) {
        if (entry.is_directory(ec)) {
            list.push_back(LoadTheme(entry.path().filename().wstring()));
        }
    }
    // Sort so "default" is first, "anime" second, then others alphabetically
    std::sort(list.begin(), list.end(), [](const ThemePack& a, const ThemePack& b) {
        auto rank = [](const std::wstring& id) {
            if (id == L"default") return 0;
            if (id == L"anime") return 1;
            return 2;
        };
        int ra = rank(a.id), rb = rank(b.id);
        if (ra != rb) return ra < rb;
        return a.id < b.id;
    });
    return list;
}

bool YamlStore::SaveConfig(const AppConfig& cfg) {
    std::ofstream ofs(fs::path(GetConfigYamlPath()), std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;

    ofs << "# =====================================================================\n";
    ofs << "# Mydesk Win11 全局配置文件 (直观 YAML 格式，可直接用记事本阅读和修改)\n";
    ofs << "# 主题文件夹位于同级 themes/ 目录；图片放入 themes/<主题名>/icons/ 即可。\n";
    ofs << "# =====================================================================\n\n";
    ofs << "activeTheme: " << QuoteYaml(cfg.activeTheme) << "       # 当前启用主题 (如 default 或 anime)\n";
    ofs << "dockEdge: " << (cfg.dockEdge == DockEdge::Bottom ? "bottom" : "top") << "             # 停靠位置: top (顶部) 或 bottom (底部)\n";
    ofs << "themeMode: " << static_cast<int>(cfg.themeMode) << "              # 气泡深浅色: 0=跟随系统, 1=深色, 2=浅色\n";
    ofs << "autoHide: " << (cfg.autoHide ? "true" : "false") << "            # 贴边自动隐藏\n";
    ofs << "doubleClickLaunch: " << (cfg.doubleClickLaunch ? "true" : "false") << "   # true=双击左键启动, false=单击启动\n";
    ofs << std::fixed << std::setprecision(2);
    ofs << "baseIconSize: " << cfg.baseIconDip << "       # 图标基础尺寸 (36 ~ 64)\n";
    ofs << "hoverZoomScale: " << cfg.maxHoverScale << "      # 悬停鱼眼放大倍率 (1.00 ~ 2.00)\n";
    ofs << "waveRadius: " << cfg.waveRadiusDip << "        # 波浪放大联动范围 (60 ~ 200)\n\n";

    ofs << "# Dock 栏软件排布（从左到右顺序，separatorBefore: true 代表在左侧画竖分隔线）\n";
    ofs << "items:\n";
    for (const auto& it : cfg.items) {
        ofs << "  - key: " << QuoteYaml(it.key) << "\n";
        ofs << "    name: " << QuoteYaml(it.name) << "\n";
        ofs << "    target: " << QuoteYaml(it.targetPath) << "\n";
        if (!it.arguments.empty())   ofs << "    arguments: " << QuoteYaml(it.arguments) << "\n";
        if (!it.workingDir.empty())  ofs << "    workingDir: " << QuoteYaml(it.workingDir) << "\n";
        if (!it.nativeIconPath.empty() && it.nativeIconPath != it.targetPath) {
            ofs << "    nativeIcon: " << QuoteYaml(it.nativeIconPath) << "\n";
        }
        if (it.iconIndex != 0)       ofs << "    iconIndex: " << it.iconIndex << "\n";
        if (!it.customIcon.empty())  ofs << "    customIcon: " << QuoteYaml(it.customIcon) << "\n";
        if (it.isUrl)                ofs << "    isUrl: true\n";
        if (it.isFolder)             ofs << "    isFolder: true\n";
        ofs << "    separatorBefore: " << (it.separatorBefore ? "true" : "false") << "\n";
    }
    return true;
}

static AppConfig ParseConfigYamlStream(std::istream& is) {
    AppConfig cfg;
    std::string line;
    bool inItems = false;
    ShortcutItem cur{};
    bool hasCur = false;

    auto flushCur = [&]() {
        if (!hasCur) return;
        if (cur.id.empty()) cur.id = ShellUtils::GenerateId();
        if (cur.key.empty()) cur.key = ShellUtils::SanitizeKey(cur.name);
        if (cur.nativeIconPath.empty()) cur.nativeIconPath = cur.targetPath;
        cfg.items.push_back(std::move(cur));
        cur = ShortcutItem{};
        hasCur = false;
    };

    while (std::getline(is, line)) {
        std::string trimmed = TrimA(line);
        if (trimmed.empty() || trimmed[0] == '#') continue;

        bool indented = (line[0] == ' ' || line[0] == '\t');
        if (!indented) {
            flushCur();
            std::string k, v;
            if (!SplitKeyVal(trimmed, k, v)) continue;
            if (k == "items") {
                inItems = true;
            } else {
                inItems = false;
                if (k == "activeTheme") cfg.activeTheme = Utf8ToWide(v);
                else if (k == "dockEdge") cfg.dockEdge = (v == "bottom") ? DockEdge::Bottom : DockEdge::Top;
                else if (k == "themeMode") cfg.themeMode = static_cast<ThemeMode>(std::clamp(ParseIntA(v, 0), 0, 2));
                else if (k == "autoHide") cfg.autoHide = ParseBoolA(v, true);
                else if (k == "doubleClickLaunch") cfg.doubleClickLaunch = ParseBoolA(v, true);
                else if (k == "baseIconSize") cfg.baseIconDip = std::clamp(ParseFloatA(v, 46.0f), 32.0f, 72.0f);
                else if (k == "hoverZoomScale") cfg.maxHoverScale = std::clamp(ParseFloatA(v, 1.55f), 1.0f, 2.2f);
                else if (k == "waveRadius") cfg.waveRadiusDip = std::clamp(ParseFloatA(v, 115.0f), 50.0f, 240.0f);
            }
        } else if (inItems) {
            std::string body = trimmed;
            if (body.rfind("- ", 0) == 0 || body == "-") {
                flushCur();
                hasCur = true;
                body = (body.size() > 2) ? TrimA(body.substr(2)) : "";
            }
            if (hasCur && !body.empty()) {
                std::string k, v;
                if (SplitKeyVal(body, k, v)) {
                    if (k == "key") cur.key = Utf8ToWide(v);
                    else if (k == "name") cur.name = Utf8ToWide(v);
                    else if (k == "target") cur.targetPath = Utf8ToWide(v);
                    else if (k == "arguments") cur.arguments = Utf8ToWide(v);
                    else if (k == "workingDir") cur.workingDir = Utf8ToWide(v);
                    else if (k == "nativeIcon") cur.nativeIconPath = Utf8ToWide(v);
                    else if (k == "iconIndex") cur.iconIndex = ParseIntA(v, 0);
                    else if (k == "customIcon") cur.customIcon = Utf8ToWide(v);
                    else if (k == "isUrl") cur.isUrl = ParseBoolA(v, false);
                    else if (k == "isFolder") cur.isFolder = ParseBoolA(v, false);
                    else if (k == "separatorBefore") cur.separatorBefore = ParseBoolA(v, false);
                }
            }
        }
    }
    flushCur();
    return cfg;
}

AppConfig YamlStore::LoadConfig() {
    std::error_code ec;
    fs::path p(GetConfigYamlPath());
    if (!fs::exists(p, ec)) {
        AppConfig def = CreateDefaultConfig();
        SaveConfig(def);
        return def;
    }
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs.is_open()) return CreateDefaultConfig();
    AppConfig cfg = ParseConfigYamlStream(ifs);
    if (cfg.items.empty()) {
        cfg.items = CreateDefaultConfig().items;
    }
    if (cfg.activeTheme.empty()) cfg.activeTheme = L"default";
    return cfg;
}

std::wstring YamlStore::ResolveIconSource(const ShortcutItem& item, const ThemePack& theme) {
    std::error_code ec;
    // 1. Per-item manual custom override
    if (!item.customIcon.empty()) {
        fs::path cp(item.customIcon);
        if (cp.is_relative()) cp = fs::path(ShellUtils::GetDataDirectory()) / cp;
        if (fs::exists(cp, ec)) return cp.wstring();
    }

    // 2. Active theme icon map (if not native theme)
    if (!theme.useNativeIcons) {
        auto it = theme.iconMap.find(item.key);
        if (it != theme.iconMap.end() && fs::exists(it->second, ec)) {
            return it->second;
        }
    }

    // 3. Native icon fallback
    return !item.nativeIconPath.empty() ? item.nativeIconPath : item.targetPath;
}

bool YamlStore::AssignProcessedIcon(IWICImagingFactory* wic,
                                    AppConfig& cfg,
                                    ThemePack& activeTheme,
                                    int itemIndex,
                                    const std::wstring& srcImagePath) {
    if (!wic || itemIndex < 0 || itemIndex >= static_cast<int>(cfg.items.size())) return false;

    auto& item = cfg.items[itemIndex];
    if (item.key.empty()) item.key = ShellUtils::SanitizeKey(item.name);

    // Ensure unique key among items so changing one item's icon doesn't accidentally overwrite a duplicate key
    int dupCount = 0;
    for (int i = 0; i < static_cast<int>(cfg.items.size()); ++i) {
        if (i != itemIndex && cfg.items[i].key == item.key) ++dupCount;
    }
    if (dupCount > 0) {
        item.key += L"_" + item.id.substr(0, 4);
    }

    if (!activeTheme.useNativeIcons) {
        // Save processed 256x256 PNG directly into current theme's `icons/<key>.png`!
        fs::path dstPng = fs::path(GetThemesRootDir()) / activeTheme.id / L"icons" / (item.key + L".png");
        if (!ImageProcessor::ProcessToDisplayIconPng(wic, srcImagePath, dstPng.wstring(), 256, true)) {
            return false;
        }
        activeTheme.iconMap[item.key] = dstPng.wstring();
        item.customIcon.clear();
        SaveTheme(activeTheme);
        SaveConfig(cfg);
        return true;
    } else {
        // On native default theme: store as per-item override in `MydeskData/custom_icons/<key>.png`
        fs::path relPath = fs::path(L"custom_icons") / (item.key + L".png");
        fs::path dstPng = fs::path(ShellUtils::GetDataDirectory()) / relPath;
        if (!ImageProcessor::ProcessToDisplayIconPng(wic, srcImagePath, dstPng.wstring(), 256, true)) {
            return false;
        }
        item.customIcon = relPath.generic_wstring();
        SaveConfig(cfg);
        return true;
    }
}

bool YamlStore::ExportPreset(const std::wstring& destFolder,
                             const AppConfig& cfg,
                             const ThemePack& activeTheme,
                             std::wstring& outExportedPath) {
    if (destFolder.empty()) return false;

    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t folderName[128] = {};
    swprintf_s(folderName, L"MydeskPreset_%s_%04d%02d%02d_%02d%02d",
               activeTheme.id.c_str(), st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);

    std::error_code ec;
    fs::path root = fs::path(destFolder) / folderName;
    fs::path iconsDir = root / L"icons";
    fs::create_directories(iconsDir, ec);

    // Copy all active non-native PNG icons into `icons/` for 100% portable self-containment
    AppConfig exportedCfg = cfg;
    for (auto& it : exportedCfg.items) {
        it.customIcon.clear();
        std::wstring resolved = ResolveIconSource(it, activeTheme);
        if (!resolved.empty() && fs::exists(resolved, ec)) {
            std::wstring ext = fs::path(resolved).extension().wstring();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
            if (ext == L".png" || ext == L".ico" || ext == L".webp" || ext == L".jpg") {
                fs::path dst = iconsDir / (it.key + ext);
                fs::copy_file(resolved, dst, fs::copy_options::overwrite_existing, ec);
            }
        }
    }

    // Write `preset.yaml`
    std::ofstream ofs(root / L"preset.yaml", std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;

    ofs << "# =====================================================================\n";
    ofs << "# Mydesk 完整预设包 (包含软件排布、动效参数与同级 icons/ 文件夹内的全部图标)\n";
    ofs << "# 导入方法：在 Mydesk 控制面板点击「导入预设」并选择此文件夹即可一键还原！\n";
    ofs << "# =====================================================================\n\n";
    ofs << "themeId: " << QuoteYaml(activeTheme.id) << "\n";
    ofs << "themeDisplayName: " << QuoteYaml(activeTheme.displayName) << "\n";
    ofs << "useNativeIcons: " << (activeTheme.useNativeIcons ? "true" : "false") << "\n";
    ofs << "activeTheme: " << QuoteYaml(activeTheme.id) << "\n";
    ofs << "dockEdge: " << (exportedCfg.dockEdge == DockEdge::Bottom ? "bottom" : "top") << "\n";
    ofs << "themeMode: " << static_cast<int>(exportedCfg.themeMode) << "\n";
    ofs << "autoHide: " << (exportedCfg.autoHide ? "true" : "false") << "\n";
    ofs << "doubleClickLaunch: " << (exportedCfg.doubleClickLaunch ? "true" : "false") << "\n";
    ofs << std::fixed << std::setprecision(2);
    ofs << "baseIconSize: " << exportedCfg.baseIconDip << "\n";
    ofs << "hoverZoomScale: " << exportedCfg.maxHoverScale << "\n";
    ofs << "waveRadius: " << exportedCfg.waveRadiusDip << "\n\n";
    ofs << "items:\n";
    for (const auto& it : exportedCfg.items) {
        ofs << "  - key: " << QuoteYaml(it.key) << "\n";
        ofs << "    name: " << QuoteYaml(it.name) << "\n";
        ofs << "    target: " << QuoteYaml(it.targetPath) << "\n";
        if (!it.arguments.empty())  ofs << "    arguments: " << QuoteYaml(it.arguments) << "\n";
        if (!it.workingDir.empty()) ofs << "    workingDir: " << QuoteYaml(it.workingDir) << "\n";
        if (!it.nativeIconPath.empty() && it.nativeIconPath != it.targetPath) {
            ofs << "    nativeIcon: " << QuoteYaml(it.nativeIconPath) << "\n";
        }
        if (it.iconIndex != 0)      ofs << "    iconIndex: " << it.iconIndex << "\n";
        if (it.isUrl)               ofs << "    isUrl: true\n";
        if (it.isFolder)            ofs << "    isFolder: true\n";
        ofs << "    separatorBefore: " << (it.separatorBefore ? "true" : "false") << "\n";
    }

    outExportedPath = root.wstring();
    return true;
}

bool YamlStore::ImportPreset(IWICImagingFactory* wic,
                             const std::wstring& srcPresetFolder,
                             AppConfig& outCfg) {
    std::error_code ec;
    fs::path root(srcPresetFolder);
    if (!fs::exists(root, ec)) return false;

    fs::path yamlFile = root / L"preset.yaml";
    if (!fs::exists(yamlFile, ec)) yamlFile = root / L"config.yaml";

    std::wstring themeId = ShellUtils::SanitizeKey(root.filename().wstring());
    std::wstring themeDisplay = root.filename().wstring();
    bool useNative = false;

    if (fs::exists(yamlFile, ec)) {
        // First read theme metadata headers
        {
            std::ifstream hfs(yamlFile, std::ios::binary);
            std::string line;
            while (std::getline(hfs, line)) {
                std::string t = TrimA(line);
                if (t.empty() || t[0] == '#' || line[0] == ' ' || line[0] == '\t') continue;
                std::string k, v;
                if (!SplitKeyVal(t, k, v)) continue;
                if (k == "themeId" && !v.empty()) themeId = ShellUtils::SanitizeKey(Utf8ToWide(v));
                else if (k == "themeDisplayName" && !v.empty()) themeDisplay = Utf8ToWide(v);
                else if (k == "useNativeIcons") useNative = ParseBoolA(v, false);
            }
        }
        std::ifstream ifs(yamlFile, std::ios::binary);
        outCfg = ParseConfigYamlStream(ifs);
    } else {
        outCfg = LoadConfig();
    }

    // Avoid overwriting built-in `default` theme if importing custom icons
    fs::path srcIcons = root / L"icons";
    if (!fs::exists(srcIcons, ec)) srcIcons = root; // Also allow importing a raw folder of PNG icons directly!

    ThemePack importedTheme;
    importedTheme.id = (themeId == L"default") ? L"imported_theme" : themeId;
    importedTheme.displayName = themeDisplay;
    importedTheme.useNativeIcons = useNative;

    fs::path dstIcons = fs::path(GetThemesRootDir()) / importedTheme.id / L"icons";
    fs::create_directories(dstIcons, ec);

    int importedCount = 0;
    for (const auto& entry : fs::directory_iterator(srcIcons, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::wstring ext = entry.path().extension().wstring();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
        if (ext == L".png" || ext == L".jpg" || ext == L".jpeg" || ext == L".webp" || ext == L".ico") {
            std::wstring key = entry.path().stem().wstring();
            fs::path dstPng = dstIcons / (key + L".png");
            if (wic && ImageProcessor::ProcessToDisplayIconPng(wic, entry.path().wstring(), dstPng.wstring(), 256, true)) {
                importedTheme.iconMap[key] = dstPng.wstring();
                ++importedCount;
            } else {
                fs::copy_file(entry.path(), dstPng, fs::copy_options::overwrite_existing, ec);
                importedTheme.iconMap[key] = dstPng.wstring();
                ++importedCount;
            }
        }
    }

    if (importedCount > 0) {
        importedTheme.useNativeIcons = false;
        SaveTheme(importedTheme);
        outCfg.activeTheme = importedTheme.id;
    }

    if (outCfg.items.empty()) {
        outCfg.items = LoadConfig().items;
    }
    SaveConfig(outCfg);
    return true;
}

} // namespace mydesk
