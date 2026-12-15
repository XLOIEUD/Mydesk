#include "shell_utils.h"

#include <shlobj.h>
#include <shobjidl.h>
#include <shldisp.h>
#include <exdisp.h>
#include <shlguid.h>
#include <shellapi.h>
#include <psapi.h>
#include <filesystem>
#include <sstream>
#include <set>
#include <algorithm>
#include <random>
#include <iomanip>

namespace fs = std::filesystem;

namespace mydesk {

namespace {

std::wstring ToLower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), ::towlower);
    return s;
}

bool ResolveLnkFile(const std::wstring& lnkPath,
                    std::wstring& outTarget,
                    std::wstring& outArgs,
                    std::wstring& outWorkDir,
                    std::wstring& outIconPath,
                    int& outIconIndex) {
    IShellLinkW* psl = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IShellLinkW, reinterpret_cast<void**>(&psl));
    if (FAILED(hr) || !psl) return false;

    IPersistFile* ppf = nullptr;
    hr = psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&ppf));
    bool ok = false;
    if (SUCCEEDED(hr) && ppf) {
        if (SUCCEEDED(ppf->Load(lnkPath.c_str(), STGM_READ))) {
            wchar_t buf[MAX_PATH * 2] = {};
            WIN32_FIND_DATAW wfd{};
            if (SUCCEEDED(psl->GetPath(buf, MAX_PATH * 2, &wfd, SLGP_RAWPATH)) && buf[0] != L'\0') {
                outTarget = buf;
                ok = true;
            }
            buf[0] = L'\0';
            if (SUCCEEDED(psl->GetArguments(buf, MAX_PATH * 2))) outArgs = buf;
            buf[0] = L'\0';
            if (SUCCEEDED(psl->GetWorkingDirectory(buf, MAX_PATH * 2))) outWorkDir = buf;
            buf[0] = L'\0';
            int iconIdx = 0;
            if (SUCCEEDED(psl->GetIconLocation(buf, MAX_PATH * 2, &iconIdx)) && buf[0] != L'\0') {
                outIconPath = buf;
                outIconIndex = iconIdx;
            }
        }
        ppf->Release();
    }
    psl->Release();
    return ok;
}

std::wstring ReadUrlFromFile(const std::wstring& urlFilePath) {
    wchar_t buf[2048] = {};
    GetPrivateProfileStringW(L"InternetShortcut", L"URL", L"", buf, 2048, urlFilePath.c_str());
    return buf;
}

ID2D1Bitmap* HBitmapToD2DBitmap(ID2D1RenderTarget* rt, HBITMAP hBmp) {
    if (!rt || !hBmp) return nullptr;

    BITMAP bm{};
    if (!GetObjectW(hBmp, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) return nullptr;

    int w = bm.bmWidth;
    int h = bm.bmHeight;
    std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4, 0);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    HDC hdc = GetDC(nullptr);
    int lines = GetDIBits(hdc, hBmp, 0, h, pixels.data(), &bmi, DIB_RGB_COLORS);
    ReleaseDC(nullptr, hdc);
    if (lines == 0) return nullptr;

    bool hasAlpha = false;
    for (size_t i = 3; i < pixels.size(); i += 4) {
        if (pixels[i] != 0) { hasAlpha = true; break; }
    }
    if (!hasAlpha) {
        for (size_t i = 0; i < pixels.size(); i += 4) {
            if (pixels[i] || pixels[i + 1] || pixels[i + 2]) pixels[i + 3] = 255;
        }
    } else {
        for (size_t i = 0; i < pixels.size(); i += 4) {
            uint8_t a = pixels[i + 3];
            pixels[i + 0] = static_cast<uint8_t>((pixels[i + 0] * a + 127) / 255);
            pixels[i + 1] = static_cast<uint8_t>((pixels[i + 1] * a + 127) / 255);
            pixels[i + 2] = static_cast<uint8_t>((pixels[i + 2] * a + 127) / 255);
        }
    }

    D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ID2D1Bitmap* d2dBmp = nullptr;
    rt->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h)),
                     pixels.data(), static_cast<UINT32>(w * 4), props, &d2dBmp);
    return d2dBmp;
}

ID2D1Bitmap* HIconToD2DBitmap(ID2D1RenderTarget* rt, IWICImagingFactory* wic, HICON hIcon) {
    if (!rt || !wic || !hIcon) return nullptr;

    IWICBitmap* wicBmp = nullptr;
    if (FAILED(wic->CreateBitmapFromHICON(hIcon, &wicBmp)) || !wicBmp) return nullptr;

    IWICFormatConverter* converter = nullptr;
    ID2D1Bitmap* d2dBmp = nullptr;
    if (SUCCEEDED(wic->CreateFormatConverter(&converter)) && converter) {
        if (SUCCEEDED(converter->Initialize(
                wicBmp, GUID_WICPixelFormat32bppPBGRA,
                WICBitmapDitherTypeNone, nullptr, 0.0,
                WICBitmapPaletteTypeMedianCut))) {
            rt->CreateBitmapFromWicBitmap(converter, nullptr, &d2dBmp);
        }
        converter->Release();
    }
    wicBmp->Release();
    return d2dBmp;
}

std::wstring GetKnownFolder(REFKNOWNFOLDERID rfid) {
    PWSTR path = nullptr;
    std::wstring result;
    if (SUCCEEDED(SHGetKnownFolderPath(rfid, 0, nullptr, &path)) && path) {
        result = path;
        CoTaskMemFree(path);
    }
    return result;
}

void SetDialogInitialDir(IFileDialog* dlg, const std::wstring& dir) {
    if (!dlg || dir.empty()) return;
    std::error_code ec;
    if (!fs::exists(dir, ec)) return;
    IShellItem* folderItem = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(dir.c_str(), nullptr, IID_IShellItem,
                                              reinterpret_cast<void**>(&folderItem))) && folderItem) {
        dlg->SetFolder(folderItem);
        folderItem->Release();
    }
}

} // namespace

std::wstring ShellUtils::GetExeDirectory() {
    wchar_t buf[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    return fs::path(buf).parent_path().wstring();
}

std::wstring ShellUtils::GetDataDirectory() {
    fs::path exeDir(GetExeDirectory());
    // If running from build\Mydesk.exe, keep MydeskData at project root next to parent if preferred,
    // or directly next to exe. If parent has src/ and build/, put MydeskData in project root!
    std::error_code ec;
    if (ToLower(exeDir.filename().wstring()) == L"build" &&
        fs::exists(exeDir.parent_path() / L"src", ec)) {
        fs::path rootData = exeDir.parent_path() / L"MydeskData";
        fs::create_directories(rootData, ec);
        return rootData.wstring();
    }
    fs::path dataDir = exeDir / L"MydeskData";
    fs::create_directories(dataDir, ec);
    return dataDir.wstring();
}

std::wstring ShellUtils::GenerateId() {
    static std::mt19937_64 rng{ std::random_device{}() };
    std::wstringstream ss;
    ss << std::hex << std::setfill(L'0') << std::setw(12) << (rng() & 0xFFFFFFFFFFFFULL);
    return ss.str();
}

std::wstring ShellUtils::SanitizeKey(const std::wstring& raw) {
    std::wstring out;
    for (wchar_t ch : raw) {
        if ((ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9') || ch == L'_') {
            out += ch;
        } else if (ch >= L'A' && ch <= L'Z') {
            out += static_cast<wchar_t>(ch - L'A' + L'a');
        } else if (ch == L' ' || ch == L'-' || ch == L'.') {
            if (!out.empty() && out.back() != L'_') out += L'_';
        }
    }
    while (!out.empty() && out.back() == L'_') out.pop_back();
    if (out.empty()) out = L"app_" + GenerateId().substr(0, 6);
    return out;
}

bool ShellUtils::LaunchViaExplorer(const std::wstring& target,
                                   const std::wstring& args,
                                   const std::wstring& workDir,
                                   bool asAdmin) {
    if (target.empty()) return false;

    if (asAdmin) {
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.lpVerb = L"runas";
        sei.lpFile = target.c_str();
        sei.lpParameters = args.empty() ? nullptr : args.c_str();
        sei.lpDirectory = workDir.empty() ? nullptr : workDir.c_str();
        sei.nShow = SW_SHOWNORMAL;
        return ShellExecuteExW(&sei) != FALSE;
    }

    bool launched = false;
    IShellWindows* psw = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER,
                                   IID_IShellWindows, reinterpret_cast<void**>(&psw))) && psw) {
        VARIANT vEmpty;
        VariantInit(&vEmpty);
        long hwnd = 0;
        IDispatch* pdisp = nullptr;
        if (SUCCEEDED(psw->FindWindowSW(&vEmpty, &vEmpty, SWC_DESKTOP, &hwnd,
                                        SWFO_NEEDDISPATCH, &pdisp)) && pdisp) {
            IServiceProvider* psp = nullptr;
            if (SUCCEEDED(pdisp->QueryInterface(IID_IServiceProvider,
                                                reinterpret_cast<void**>(&psp))) && psp) {
                IShellBrowser* psb = nullptr;
                if (SUCCEEDED(psp->QueryService(SID_STopLevelBrowser, IID_IShellBrowser,
                                                reinterpret_cast<void**>(&psb))) && psb) {
                    IShellView* psv = nullptr;
                    if (SUCCEEDED(psb->QueryActiveShellView(&psv)) && psv) {
                        IDispatch* pdispBg = nullptr;
                        if (SUCCEEDED(psv->GetItemObject(SVGIO_BACKGROUND, IID_IDispatch,
                                                         reinterpret_cast<void**>(&pdispBg))) && pdispBg) {
                            IShellFolderViewDual* psfvd = nullptr;
                            if (SUCCEEDED(pdispBg->QueryInterface(IID_IShellFolderViewDual,
                                                                  reinterpret_cast<void**>(&psfvd))) && psfvd) {
                                IDispatch* pdispApp = nullptr;
                                if (SUCCEEDED(psfvd->get_Application(&pdispApp)) && pdispApp) {
                                    IShellDispatch2* psd2 = nullptr;
                                    if (SUCCEEDED(pdispApp->QueryInterface(IID_IShellDispatch2,
                                                                           reinterpret_cast<void**>(&psd2))) && psd2) {
                                        BSTR bFile = SysAllocString(target.c_str());
                                        VARIANT vArgs, vDir, vOp, vShow;
                                        VariantInit(&vArgs);
                                        VariantInit(&vDir);
                                        VariantInit(&vOp);
                                        VariantInit(&vShow);
                                        if (!args.empty()) { vArgs.vt = VT_BSTR; vArgs.bstrVal = SysAllocString(args.c_str()); }
                                        if (!workDir.empty()) { vDir.vt = VT_BSTR; vDir.bstrVal = SysAllocString(workDir.c_str()); }
                                        vOp.vt = VT_BSTR; vOp.bstrVal = SysAllocString(L"open");
                                        vShow.vt = VT_I4; vShow.lVal = SW_SHOWNORMAL;

                                        if (SUCCEEDED(psd2->ShellExecute(bFile, vArgs, vDir, vOp, vShow))) {
                                            launched = true;
                                        }
                                        SysFreeString(bFile);
                                        VariantClear(&vArgs);
                                        VariantClear(&vDir);
                                        VariantClear(&vOp);
                                        VariantClear(&vShow);
                                        psd2->Release();
                                    }
                                    pdispApp->Release();
                                }
                                psfvd->Release();
                            }
                            pdispBg->Release();
                        }
                        psv->Release();
                    }
                    psb->Release();
                }
                psp->Release();
            }
            pdisp->Release();
        }
        psw->Release();
    }

    if (!launched) {
        HINSTANCE hRes = ShellExecuteW(
            nullptr, L"open", target.c_str(),
            args.empty() ? nullptr : args.c_str(),
            workDir.empty() ? nullptr : workDir.c_str(),
            SW_SHOWNORMAL);
        launched = reinterpret_cast<intptr_t>(hRes) > 32;
    }
    return launched;
}

bool ShellUtils::LaunchShortcut(const ShortcutItem& item, bool asAdmin) {
    return LaunchViaExplorer(item.targetPath, item.arguments, item.workingDir, asAdmin);
}

void ShellUtils::OpenFileLocation(const std::wstring& path) {
    if (path.empty()) return;
    std::wstring param = L"/select,\"" + path + L"\"";
    LaunchViaExplorer(L"explorer.exe", param);
}

void ShellUtils::EmptyRecycleBin(HWND parentHwnd, bool silent) {
    DWORD flags = silent ? (SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI) : 0;
    SHEmptyRecycleBinW(parentHwnd, nullptr, flags);
}

ShortcutItem ShellUtils::CreateItemFromPath(const std::wstring& path, const std::wstring& keyHint) {
    ShortcutItem item;
    item.id = GenerateId();

    fs::path p(path);
    item.name = p.stem().wstring();
    if (item.name.empty()) item.name = p.filename().wstring();
    if (item.name.empty()) item.name = path;

    std::error_code ec;
    if (fs::is_directory(p, ec)) {
        item.targetPath = path;
        item.nativeIconPath = path;
        item.isFolder = true;
        item.key = keyHint.empty() ? SanitizeKey(item.name) : keyHint;
        return item;
    }

    std::wstring ext = ToLower(p.extension().wstring());
    if (ext == L".lnk") {
        std::wstring target, args, workDir, iconPath;
        int iconIdx = 0;
        if (ResolveLnkFile(path, target, args, workDir, iconPath, iconIdx) && !target.empty()) {
            if (fs::exists(target, ec)) {
                item.targetPath = target;
                item.arguments = args;
                item.workingDir = workDir.empty() ? fs::path(target).parent_path().wstring() : workDir;
                item.nativeIconPath = iconPath.empty() ? target : iconPath;
                item.iconIndex = iconIdx;
            } else {
                item.targetPath = path;
                item.nativeIconPath = path;
            }
        } else {
            item.targetPath = path;
            item.nativeIconPath = path;
        }
    } else if (ext == L".url") {
        std::wstring url = ReadUrlFromFile(path);
        item.targetPath = url.empty() ? path : url;
        item.nativeIconPath = path;
        item.isUrl = !url.empty();
    } else {
        item.targetPath = path;
        item.workingDir = p.parent_path().wstring();
        item.nativeIconPath = path;
    }

    item.key = keyHint.empty() ? SanitizeKey(fs::path(item.targetPath).stem().wstring()) : keyHint;
    return item;
}

ShortcutItem ShellUtils::CreateUrlItem(const std::wstring& name, const std::wstring& url) {
    ShortcutItem item;
    item.id = GenerateId();
    item.name = name.empty() ? url : name;
    item.key = SanitizeKey(name);
    item.targetPath = url;
    item.isUrl = true;
    return item;
}

ID2D1Bitmap* ShellUtils::LoadIconBitmapFromSource(ID2D1RenderTarget* rt,
                                                  IWICImagingFactory* wic,
                                                  const std::wstring& srcPath,
                                                  int iconIndex,
                                                  bool isUrl,
                                                  int sizePx) {
    if (!rt || !wic) return nullptr;

    // 1. Direct WIC image decode (.png/.ico/.jpg/.webp/.bmp) with highest-res frame + Fant 256px cap
    if (!srcPath.empty()) {
        std::wstring ext = ToLower(fs::path(srcPath).extension().wstring());
        if (ext == L".png" || ext == L".jpg" || ext == L".jpeg" ||
            ext == L".bmp" || ext == L".webp" || ext == L".ico") {
            IWICBitmapDecoder* decoder = nullptr;
            if (SUCCEEDED(wic->CreateDecoderFromFilename(
                    srcPath.c_str(), nullptr, GENERIC_READ,
                    WICDecodeMetadataCacheOnLoad, &decoder)) && decoder) {
                UINT frameCount = 0;
                decoder->GetFrameCount(&frameCount);
                UINT bestIndex = 0;
                uint64_t bestArea = 0;
                for (UINT fi = 0; fi < frameCount; ++fi) {
                    IWICBitmapFrameDecode* f = nullptr;
                    if (SUCCEEDED(decoder->GetFrame(fi, &f)) && f) {
                        UINT fw = 0, fh = 0;
                        if (SUCCEEDED(f->GetSize(&fw, &fh)) && static_cast<uint64_t>(fw) * fh > bestArea) {
                            bestArea = static_cast<uint64_t>(fw) * fh;
                            bestIndex = fi;
                        }
                        f->Release();
                    }
                }
                IWICBitmapFrameDecode* frame = nullptr;
                if (frameCount > 0 && SUCCEEDED(decoder->GetFrame(bestIndex, &frame)) && frame) {
                    IWICBitmapSource* source = frame;
                    IWICBitmapScaler* scaler = nullptr;
                    UINT fw = 0, fh = 0;
                    if (SUCCEEDED(frame->GetSize(&fw, &fh)) && (fw > 256 || fh > 256)) {
                        UINT dstW = (fw >= fh) ? 256 : std::max<UINT>(1, static_cast<UINT>((static_cast<uint64_t>(fw) * 256) / fh));
                        UINT dstH = (fh > fw)  ? 256 : std::max<UINT>(1, static_cast<UINT>((static_cast<uint64_t>(fh) * 256) / fw));
                        if (SUCCEEDED(wic->CreateBitmapScaler(&scaler)) && scaler) {
                            if (SUCCEEDED(scaler->Initialize(frame, dstW, dstH, WICBitmapInterpolationModeFant))) {
                                source = scaler;
                            } else {
                                scaler->Release();
                                scaler = nullptr;
                            }
                        }
                    }

                    IWICFormatConverter* converter = nullptr;
                    if (SUCCEEDED(wic->CreateFormatConverter(&converter)) && converter) {
                        if (SUCCEEDED(converter->Initialize(
                                source, GUID_WICPixelFormat32bppPBGRA,
                                WICBitmapDitherTypeNone, nullptr, 0.0,
                                WICBitmapPaletteTypeMedianCut))) {
                            ID2D1Bitmap* d2dBmp = nullptr;
                            rt->CreateBitmapFromWicBitmap(converter, nullptr, &d2dBmp);
                            converter->Release();
                            if (scaler) scaler->Release();
                            frame->Release();
                            decoder->Release();
                            if (d2dBmp) return d2dBmp;
                        } else {
                            converter->Release();
                        }
                    }
                    if (scaler) scaler->Release();
                    frame->Release();
                }
                decoder->Release();
            }
        }
    }

    // 2. IShellItemImageFactory for crisp Win11 native icons (.exe, .lnk, folders, shell:..., UWP)
    if (!isUrl && !srcPath.empty()) {
        IShellItemImageFactory* factory = nullptr;
        HRESULT hr = SHCreateItemFromParsingName(
            srcPath.c_str(), nullptr, IID_IShellItemImageFactory,
            reinterpret_cast<void**>(&factory));
        if (FAILED(hr) && srcPath.find(L'\\') == std::wstring::npos && srcPath.find(L':') == std::wstring::npos) {
            wchar_t sysDir[MAX_PATH] = {};
            if (GetSystemDirectoryW(sysDir, MAX_PATH) > 0) {
                std::wstring fullSys = std::wstring(sysDir) + L"\\" + srcPath;
                hr = SHCreateItemFromParsingName(
                    fullSys.c_str(), nullptr, IID_IShellItemImageFactory,
                    reinterpret_cast<void**>(&factory));
            }
        }
        if (SUCCEEDED(hr) && factory) {
            HBITMAP hBmp = nullptr;
            SIZE sz = { sizePx, sizePx };
            hr = factory->GetImage(sz, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &hBmp);
            if (FAILED(hr) || !hBmp) {
                hr = factory->GetImage(sz, SIIGBF_RESIZETOFIT, &hBmp);
            }
            factory->Release();
            if (SUCCEEDED(hr) && hBmp) {
                ID2D1Bitmap* bmp = HBitmapToD2DBitmap(rt, hBmp);
                DeleteObject(hBmp);
                if (bmp) return bmp;
            }
        }
    }

    // 3. ExtractIconExW fallback
    if (!srcPath.empty()) {
        HICON hLarge = nullptr;
        if (ExtractIconExW(srcPath.c_str(), iconIndex, &hLarge, nullptr, 1) > 0 && hLarge) {
            ID2D1Bitmap* bmp = HIconToD2DBitmap(rt, wic, hLarge);
            DestroyIcon(hLarge);
            if (bmp) return bmp;
        }
    }

    // 4. Generic SHGetFileInfoW fallback
    SHFILEINFOW sfi{};
    UINT flags = SHGFI_ICON | SHGFI_LARGEICON;
    std::wstring queryPath = srcPath;
    if (isUrl || queryPath.empty()) {
        queryPath = L"dummy.url";
        flags |= SHGFI_USEFILEATTRIBUTES;
    }
    if (SHGetFileInfoW(queryPath.c_str(), FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi), flags) && sfi.hIcon) {
        ID2D1Bitmap* bmp = HIconToD2DBitmap(rt, wic, sfi.hIcon);
        DestroyIcon(sfi.hIcon);
        return bmp;
    }
    return nullptr;
}

std::vector<ShortcutItem> ShellUtils::ImportDesktopShortcuts() {
    std::vector<ShortcutItem> result;
    std::set<std::wstring> seen;
    for (const auto& dir : { GetKnownFolder(FOLDERID_Desktop), GetKnownFolder(FOLDERID_PublicDesktop) }) {
        std::error_code ec;
        if (dir.empty() || !fs::exists(dir, ec)) continue;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (ec) break;
            std::wstring fn = ToLower(entry.path().filename().wstring());
            if (fn == L"desktop.ini" || fn == L"thumbs.db") continue;
            std::wstring ext = ToLower(entry.path().extension().wstring());
            if (entry.is_directory(ec) || ext == L".lnk" || ext == L".url" || ext == L".exe") {
                ShortcutItem it = CreateItemFromPath(entry.path().wstring());
                if (seen.insert(ToLower(it.targetPath)).second) {
                    result.push_back(std::move(it));
                }
            }
        }
    }
    return result;
}

std::wstring ShellUtils::BrowseForFolder(HWND parentHwnd, const std::wstring& title, const std::wstring& initialDir) {
    std::wstring result;
    IFileOpenDialog* pfd = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_IFileOpenDialog, reinterpret_cast<void**>(&pfd))) && pfd) {
        DWORD opts = 0;
        pfd->GetOptions(&opts);
        pfd->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        pfd->SetTitle(title.c_str());
        SetDialogInitialDir(pfd, initialDir);
        if (SUCCEEDED(pfd->Show(parentHwnd))) {
            IShellItem* psi = nullptr;
            if (SUCCEEDED(pfd->GetResult(&psi)) && psi) {
                PWSTR path = nullptr;
                if (SUCCEEDED(psi->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    result = path;
                    CoTaskMemFree(path);
                }
                psi->Release();
            }
        }
        pfd->Release();
    }
    return result;
}

std::wstring ShellUtils::BrowseForFile(HWND parentHwnd, const std::wstring& title) {
    std::wstring result;
    IFileOpenDialog* pfd = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_IFileOpenDialog, reinterpret_cast<void**>(&pfd))) && pfd) {
        DWORD opts = 0;
        pfd->GetOptions(&opts);
        pfd->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_NODEREFERENCELINKS);
        pfd->SetTitle(title.c_str());
        COMDLG_FILTERSPEC filters[] = {
            { L"程序与快捷方式 (*.exe;*.lnk;*.url;*.bat)", L"*.exe;*.lnk;*.url;*.bat;*.cmd" },
            { L"所有文件 (*.*)", L"*.*" }
        };
        pfd->SetFileTypes(2, filters);
        if (SUCCEEDED(pfd->Show(parentHwnd))) {
            IShellItem* psi = nullptr;
            if (SUCCEEDED(pfd->GetResult(&psi)) && psi) {
                PWSTR path = nullptr;
                if (SUCCEEDED(psi->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    result = path;
                    CoTaskMemFree(path);
                }
                psi->Release();
            }
        }
        pfd->Release();
    }
    return result;
}

std::wstring ShellUtils::BrowseForIconFile(HWND parentHwnd, const std::wstring& title, const std::wstring& initialDir) {
    std::wstring result;
    IFileOpenDialog* pfd = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_IFileOpenDialog, reinterpret_cast<void**>(&pfd))) && pfd) {
        DWORD opts = 0;
        pfd->GetOptions(&opts);
        pfd->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_NODEREFERENCELINKS);
        pfd->SetTitle(title.c_str());
        SetDialogInitialDir(pfd, initialDir);
        COMDLG_FILTERSPEC filters[] = {
            { L"图片与图标 (*.png;*.jpg;*.webp;*.ico;*.bmp;*.exe)", L"*.png;*.jpg;*.jpeg;*.webp;*.ico;*.bmp;*.exe;*.dll" },
            { L"所有文件 (*.*)", L"*.*" }
        };
        pfd->SetFileTypes(2, filters);
        if (SUCCEEDED(pfd->Show(parentHwnd))) {
            IShellItem* psi = nullptr;
            if (SUCCEEDED(pfd->GetResult(&psi)) && psi) {
                PWSTR path = nullptr;
                if (SUCCEEDED(psi->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    result = path;
                    CoTaskMemFree(path);
                }
                psi->Release();
            }
        }
        pfd->Release();
    }
    return result;
}

bool ShellUtils::IsAutoStartEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0, size = 0;
    bool exists = (RegQueryValueExW(hKey, L"MydeskWin11", nullptr, &type, nullptr, &size) == ERROR_SUCCESS);
    RegCloseKey(hKey);
    return exists;
}

void ShellUtils::SetAutoStartEnabled(bool enable) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
        return;
    }
    if (enable) {
        wchar_t exePath[MAX_PATH] = {};
        if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
            std::wstring cmd = L"\"" + std::wstring(exePath) + L"\"";
            RegSetValueExW(hKey, L"MydeskWin11", 0, REG_SZ,
                           reinterpret_cast<const BYTE*>(cmd.c_str()),
                           static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
        }
    } else {
        RegDeleteValueW(hKey, L"MydeskWin11");
    }
    RegCloseKey(hKey);
}

void ShellUtils::TrimWorkingSet() {
    EmptyWorkingSet(GetCurrentProcess());
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
}

} // namespace mydesk
