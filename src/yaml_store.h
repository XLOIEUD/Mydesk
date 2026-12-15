#pragma once

#include <wincodec.h>
#include <string>
#include <vector>
#include "types.h"

namespace mydesk {

class YamlStore {
public:
    static std::wstring GetConfigYamlPath();
    static std::wstring GetThemesRootDir();
    static std::wstring GetPresetsRootDir();

    // Bootstraps MydeskData/config.yaml + themes/default + themes/anime on first launch
    static void EnsureBootstrapped(IWICImagingFactory* wic);

    static AppConfig LoadConfig();
    static bool SaveConfig(const AppConfig& cfg);

    static std::vector<ThemePack> LoadAllThemes();
    static ThemePack LoadTheme(const std::wstring& themeId);
    static bool SaveTheme(const ThemePack& theme);

    // Resolves which icon source path an item should render right now under `theme`
    static std::wstring ResolveIconSource(const ShortcutItem& item, const ThemePack& theme);

    // Processes an arbitrary user-picked image into 256x256 display PNG and assigns it:
    // - If active theme is NOT useNativeIcons (e.g. "anime"), saves into themes/<theme>/icons/<key>.png
    //   and clears item.customIcon so theme switching stays clean!
    // - If active theme IS "default" (native), saves into custom_icons/<key>.png and sets item.customIcon.
    static bool AssignProcessedIcon(IWICImagingFactory* wic,
                                    AppConfig& cfg,
                                    ThemePack& activeTheme,
                                    int itemIndex,
                                    const std::wstring& srcImagePath);

    // Export current layout + settings + active theme's icons into a self-contained folder:
    //   <destParentDir>\<presetName>\preset.yaml + icons\*.png
    static bool ExportPreset(const std::wstring& destFolder,
                             const AppConfig& cfg,
                             const ThemePack& activeTheme,
                             std::wstring& outExportedPath);

    // Import a preset folder (containing preset.yaml / config.yaml + icons\*.png) into MydeskData,
    // auto-processing any oversized images to 256x256, and switching to it immediately!
    static bool ImportPreset(IWICImagingFactory* wic,
                             const std::wstring& srcPresetFolder,
                             AppConfig& outCfg);

    static AppConfig CreateDefaultConfig();
};

} // namespace mydesk
