#include "AppRegister.hpp"
#include <shellapi.h>
#include <shlobj.h>
#include <propvarutil.h>
#include <propkey.h>
#include <tlhelp32.h>
#include <sddl.h>
#include <taskschd.h>
#include <oleauto.h>
#include <vector>

static const wchar_t* APP_ID         = L"KeremKuyucu.CopilotButton";
static const wchar_t* APP_NAME       = L"Copilot Button";
static const wchar_t* APP_VERSION    = L"4.0.0";
static const wchar_t* APP_PUBLISHER  = L"Kerem Kuyucu";
static const wchar_t* RUN_REG_KEY    = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* APP_PATHS_KEY  = L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\CopilotButton.exe";
static const wchar_t* UNINSTALL_KEY  = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\CopilotButton";

static std::wstring GetCurrentExePath() {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return path;
}

static std::wstring GetFolder(int csidl) {
    wchar_t path[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, csidl, nullptr, 0, path))) return {};
    return path;
}

// Kurulum klasörü yalnızca yöneticilerce yazılabilir olmalıdır: zamanlanmış görev
// bu exe'yi UAC sormadan yükseltilmiş yetkiyle çalıştırır.
static std::wstring GetInstallDir() {
    std::wstring base = GetFolder(CSIDL_PROGRAM_FILES);
    return base.empty() ? base : base + L"\\CopilotButton";
}

// 4.0.0 ve öncesinin kullanıcı tarafından yazılabilir kurulum klasörü
static std::wstring GetLegacyInstallDir() {
    std::wstring base = GetFolder(CSIDL_LOCAL_APPDATA);
    return base.empty() ? base : base + L"\\CopilotButton";
}

bool IsRunningFromInstallDir() {
    std::wstring dir = GetInstallDir();
    return !dir.empty() &&
           _wcsicmp(GetCurrentExePath().c_str(), (dir + L"\\CopilotButton.exe").c_str()) == 0;
}

void RemoveLegacyInstall() {
    std::wstring dir = GetLegacyInstallDir();
    if (dir.empty()) return;
    DeleteFileW((dir + L"\\CopilotButton.exe").c_str());
    RemoveDirectoryW(dir.c_str());   // Yalnızca klasör boşsa silinir
}

bool HasCommandLineFlag(const wchar_t* flag) {
    if (!flag || !*flag) return false;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return false;

    bool found = false;
    for (int i = 1; i < argc; ++i) {
        if (_wcsicmp(argv[i], flag) == 0) {
            found = true;
            break;
        }
    }
    LocalFree(argv);
    return found;
}

bool IsPortableMode() {
    if (HasCommandLineFlag(L"--portable") || HasCommandLineFlag(L"/portable")) {
        return true;
    }

    std::wstring exePath = GetCurrentExePath();
    size_t lastSlash = exePath.find_last_of(L"\\/");
    if (lastSlash != std::wstring::npos) {
        std::wstring flagPath = exePath.substr(0, lastSlash) + L"\\portable.flag";
        if (GetFileAttributesW(flagPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
            return true;
        }
    }
    return false;
}

static void TerminateRunningAppInstances() {
    DWORD currentPid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    PROCESSENTRY32W pe = {};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID != currentPid &&
                _wcsicmp(pe.szExeFile, L"CopilotButton.exe") == 0) {
                HANDLE hProc = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
                if (hProc) {
                    TerminateProcess(hProc, 0);
                    WaitForSingleObject(hProc, 1000);
                    CloseHandle(hProc);
                }
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

// ─────────────────────────────────────────────
//  Başlat Menüsü Kısayolu (%APPDATA%\...\Start Menu\Programs\Copilot Button.lnk)
// ─────────────────────────────────────────────
static void CreateStartMenuShortcut(const std::wstring& exePath) {
    HRESULT hrInit = CoInitialize(nullptr);

    wchar_t programsPath[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, 0, programsPath))) {
        std::wstring shortcutPath = std::wstring(programsPath) + L"\\Copilot Button.lnk";

        IShellLinkW* pShellLink = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_IShellLinkW, reinterpret_cast<void**>(&pShellLink)))) {
            pShellLink->SetPath(exePath.c_str());

            size_t lastSlash = exePath.find_last_of(L"\\/");
            if (lastSlash != std::wstring::npos) {
                pShellLink->SetWorkingDirectory(exePath.substr(0, lastSlash).c_str());
            }

            pShellLink->SetIconLocation(exePath.c_str(), 0);
            pShellLink->SetDescription(APP_NAME);

            IPropertyStore* pPropStore = nullptr;
            if (SUCCEEDED(pShellLink->QueryInterface(IID_IPropertyStore, reinterpret_cast<void**>(&pPropStore)))) {
                PROPVARIANT pv;
                PropVariantInit(&pv);
                pv.vt = VT_LPWSTR;
                pv.pwszVal = const_cast<wchar_t*>(APP_ID);
                pPropStore->SetValue(PKEY_AppUserModel_ID, pv);
                pPropStore->Commit();
                pPropStore->Release();
            }

            IPersistFile* pPersistFile = nullptr;
            if (SUCCEEDED(pShellLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pPersistFile)))) {
                if (SUCCEEDED(pPersistFile->Save(shortcutPath.c_str(), TRUE))) {
                    SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, shortcutPath.c_str(), nullptr);
                }
                pPersistFile->Release();
            }
            pShellLink->Release();
        }
    }

    if (SUCCEEDED(hrInit)) {
        CoUninitialize();
    }
}

void RegisterAppWithWindows() {
    SetCurrentProcessExplicitAppUserModelID(APP_ID);
    std::wstring exePath = GetCurrentExePath();
    CreateStartMenuShortcut(exePath);

    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, APP_PATHS_KEY, 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(hKey, nullptr, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(exePath.c_str()),
                       static_cast<DWORD>((exePath.length() + 1) * sizeof(wchar_t)));

        size_t lastSlash = exePath.find_last_of(L"\\/");
        if (lastSlash != std::wstring::npos) {
            std::wstring dirPath = exePath.substr(0, lastSlash);
            RegSetValueExW(hKey, L"Path", 0, REG_SZ,
                           reinterpret_cast<const BYTE*>(dirPath.c_str()),
                           static_cast<DWORD>((dirPath.length() + 1) * sizeof(wchar_t)));
        }
        RegCloseKey(hKey);
    }

    std::wstring aumidKey = std::wstring(L"Software\\Classes\\AppUserModelId\\") + APP_ID;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, aumidKey.c_str(), 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(hKey, L"DisplayName", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(APP_NAME),
                       static_cast<DWORD>((wcslen(APP_NAME) + 1) * sizeof(wchar_t)));

        std::wstring iconUri = exePath + L",0";
        RegSetValueExW(hKey, L"IconUri", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(iconUri.c_str()),
                       static_cast<DWORD>((iconUri.length() + 1) * sizeof(wchar_t)));
        RegCloseKey(hKey);
    }

    // ── Windows Ayarları (Yüklü Uygulamalar / Apps & Features) Kaydı ──
    if (RegCreateKeyExW(HKEY_CURRENT_USER, UNINSTALL_KEY, 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        // DisplayName
        RegSetValueExW(hKey, L"DisplayName", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(APP_NAME),
                       static_cast<DWORD>((wcslen(APP_NAME) + 1) * sizeof(wchar_t)));

        // DisplayVersion
        RegSetValueExW(hKey, L"DisplayVersion", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(APP_VERSION),
                       static_cast<DWORD>((wcslen(APP_VERSION) + 1) * sizeof(wchar_t)));

        // Publisher
        RegSetValueExW(hKey, L"Publisher", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(APP_PUBLISHER),
                       static_cast<DWORD>((wcslen(APP_PUBLISHER) + 1) * sizeof(wchar_t)));

        // DisplayIcon
        std::wstring iconUri = exePath + L",0";
        RegSetValueExW(hKey, L"DisplayIcon", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(iconUri.c_str()),
                       static_cast<DWORD>((iconUri.length() + 1) * sizeof(wchar_t)));

        // InstallLocation
        size_t lastSlash = exePath.find_last_of(L"\\/");
        if (lastSlash != std::wstring::npos) {
            std::wstring dirPath = exePath.substr(0, lastSlash);
            RegSetValueExW(hKey, L"InstallLocation", 0, REG_SZ,
                           reinterpret_cast<const BYTE*>(dirPath.c_str()),
                           static_cast<DWORD>((dirPath.length() + 1) * sizeof(wchar_t)));
        }

        // UninstallString
        std::wstring uninstCmd = L"\"" + exePath + L"\" --uninstall";
        RegSetValueExW(hKey, L"UninstallString", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(uninstCmd.c_str()),
                       static_cast<DWORD>((uninstCmd.length() + 1) * sizeof(wchar_t)));

        // QuietUninstallString
        std::wstring quietUninstCmd = L"\"" + exePath + L"\" --uninstall --silent";
        RegSetValueExW(hKey, L"QuietUninstallString", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(quietUninstCmd.c_str()),
                       static_cast<DWORD>((quietUninstCmd.length() + 1) * sizeof(wchar_t)));

        // URLInfoAbout & HelpLink
        const wchar_t* url = L"https://github.com/KeremKuyucu/copilot-button";
        RegSetValueExW(hKey, L"URLInfoAbout", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(url),
                       static_cast<DWORD>((wcslen(url) + 1) * sizeof(wchar_t)));
        RegSetValueExW(hKey, L"HelpLink", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(url),
                       static_cast<DWORD>((wcslen(url) + 1) * sizeof(wchar_t)));

        // Comments
        const wchar_t* comments = L"Copilot Button - Windows Hotkey & Media Controller";
        RegSetValueExW(hKey, L"Comments", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(comments),
                       static_cast<DWORD>((wcslen(comments) + 1) * sizeof(wchar_t)));

        // EstimatedSize (KB)
        DWORD estSize = 1024;
        WIN32_FILE_ATTRIBUTE_DATA fad = {};
        if (GetFileAttributesExW(exePath.c_str(), GetFileExInfoStandard, &fad)) {
            ULARGE_INTEGER fileSize;
            fileSize.LowPart = fad.nFileSizeLow;
            fileSize.HighPart = fad.nFileSizeHigh;
            estSize = static_cast<DWORD>(fileSize.QuadPart / 1024);
        }
        RegSetValueExW(hKey, L"EstimatedSize", 0, REG_DWORD,
                       reinterpret_cast<const BYTE*>(&estSize), sizeof(DWORD));

        // NoModify & NoRepair
        DWORD dwOne = 1;
        RegSetValueExW(hKey, L"NoModify", 0, REG_DWORD,
                       reinterpret_cast<const BYTE*>(&dwOne), sizeof(DWORD));
        RegSetValueExW(hKey, L"NoRepair", 0, REG_DWORD,
                       reinterpret_cast<const BYTE*>(&dwOne), sizeof(DWORD));

        // VersionMajor & VersionMinor
        DWORD vMaj = 4, vMin = 0;
        RegSetValueExW(hKey, L"VersionMajor", 0, REG_DWORD,
                       reinterpret_cast<const BYTE*>(&vMaj), sizeof(DWORD));
        RegSetValueExW(hKey, L"VersionMinor", 0, REG_DWORD,
                       reinterpret_cast<const BYTE*>(&vMin), sizeof(DWORD));

        // InstallDate (YYYYMMDD)
        SYSTEMTIME st;
        GetLocalTime(&st);
        wchar_t dateBuf[16] = {};
        wsprintfW(dateBuf, L"%04d%02d%02d", st.wYear, st.wMonth, st.wDay);
        RegSetValueExW(hKey, L"InstallDate", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(dateBuf),
                       static_cast<DWORD>((wcslen(dateBuf) + 1) * sizeof(wchar_t)));

        RegCloseKey(hKey);
    }
}

static std::wstring GetCurrentUserSid() {
    std::wstring result;
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return result;

    DWORD len = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &len);
    std::vector<BYTE> buf(len);
    if (len > 0 && GetTokenInformation(token, TokenUser, buf.data(), len, &len)) {
        LPWSTR sid = nullptr;
        if (ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buf.data())->User.Sid, &sid)) {
            result = sid;
            LocalFree(sid);
        }
    }
    CloseHandle(token);
    return result;
}

// schtasks.exe pil ve süre sınırı ayarlarını sunmadığından görev XML ile tanımlanır.
// Varsayılanlar pilde başlatmayı engeller, fiş çekilince ve 72 saat sonra süreci sonlandırır.
static std::wstring BuildLogonTaskXml(const std::wstring& exePath, const std::wstring& sid) {
    std::wstring exe;
    for (wchar_t c : exePath) {
        if (c == L'&') exe += L"&amp;";
        else           exe += c;
    }
    return
        L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">"
        L"<Triggers><LogonTrigger><UserId>" + sid + L"</UserId></LogonTrigger></Triggers>"
        L"<Principals><Principal id=\"Author\"><UserId>" + sid + L"</UserId>"
        L"<LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel>"
        L"</Principal></Principals>"
        L"<Settings>"
        L"<MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>"
        L"<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
        L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>"
        L"<ExecutionTimeLimit>PT0S</ExecutionTimeLimit>"
        L"</Settings>"
        L"<Actions Context=\"Author\"><Exec><Command>\"" + exe + L"\"</Command></Exec></Actions>"
        L"</Task>";
}

static void UpdateLogonTask(bool enable) {
    ITaskService* service = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(TaskScheduler), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&service)))) {
        return;
    }

    VARIANT empty = {};
    BSTR root = SysAllocString(L"\\");
    BSTR name = SysAllocString(L"CopilotButton");
    ITaskFolder* folder = nullptr;
    if (SUCCEEDED(service->Connect(empty, empty, empty, empty)) &&
        SUCCEEDED(service->GetFolder(root, &folder)) && folder) {
        if (enable) {
            std::wstring sid = GetCurrentUserSid();
            if (!sid.empty()) {
                BSTR xml = SysAllocString(BuildLogonTaskXml(GetCurrentExePath(), sid).c_str());
                IRegisteredTask* task = nullptr;
                folder->RegisterTask(name, xml, TASK_CREATE_OR_UPDATE, empty, empty,
                                     TASK_LOGON_INTERACTIVE_TOKEN, empty, &task);
                if (task) task->Release();
                SysFreeString(xml);
            }
        } else {
            folder->DeleteTask(name, 0);
        }
        folder->Release();
    }
    SysFreeString(name);
    SysFreeString(root);
    service->Release();
}

void SetAutoStartRegistry(bool enable) {
    // 1. HKCU\...\Run altındaki kaydı daima temizle:
    // Copilot Button yönetici yetkisi (requireAdministrator) ile çalıştığından,
    // Windows Explorer oturum açılışında UAC politikası nedeniyle Run anahtarındaki
    // elevated uygulamaları yok sayar (yutar). Bu sebeple Run anahtarı kullanılmaz,
    // mükerrer kayıt ve çakışma olmaması için yalnızca Task Scheduler (/rl highest) kullanılır.
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_REG_KEY, 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        RegDeleteValueW(hKey, L"CopilotButton");
        RegCloseKey(hKey);
    }

    HRESULT hrInit = CoInitialize(nullptr);
    UpdateLogonTask(enable);
    if (SUCCEEDED(hrInit)) {
        CoUninitialize();
    }
}

// Süreç kapandıktan sonra kurulum klasörlerini silecek arka plan cmd işlemi
static void ScheduleInstallCleanup() {
    std::wstring sysDir     = GetFolder(CSIDL_SYSTEM);
    std::wstring installDir = GetInstallDir();
    std::wstring legacyDir  = GetLegacyInstallDir();
    if (sysDir.empty()) return;

    std::wstring cmdExe   = sysDir + L"\\cmd.exe";
    std::wstring cleanCmd = L"cmd.exe /d /c " + sysDir + L"\\ping.exe 127.0.0.1 -n 3 >nul";
    if (!installDir.empty()) cleanCmd += L" & rmdir /s /q \"" + installDir + L"\"";
    if (!legacyDir.empty())  cleanCmd += L" & rmdir /s /q \"" + legacyDir + L"\"";
    if (!IsRunningFromInstallDir()) {
        cleanCmd += L" & del /f /q \"" + GetCurrentExePath() + L"\"";
    }

    std::vector<wchar_t> cmdBuf(cleanCmd.begin(), cleanCmd.end());
    cmdBuf.push_back(L'\0');

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = {};
    // Çalışma dizini System32: kurulum klasörü cmd tarafından kilitlenmez
    if (CreateProcessW(cmdExe.c_str(), cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                       nullptr, sysDir.c_str(), &si, &pi)) {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
}

// ─────────────────────────────────────────────
//  Uygulamayı ve Tüm Bileşenlerini Sistemden Kaldırma
// ─────────────────────────────────────────────
bool UninstallApp(bool silent) {
    if (!silent) {
        int choice = MessageBoxW(
            nullptr,
            L"Copilot Button uygulamasını ve tüm ayarlarını kaldırmak istediğinize emin misiniz?",
            L"Copilot Button Kaldırma",
            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2
        );
        if (choice != IDYES) {
            return false;
        }
    }

    // 1. Diğer çalışan CopilotButton örneklerini sonlandır
    TerminateRunningAppInstances();

    // 2. Başlangıç görevlerini kaldır
    SetAutoStartRegistry(false);

    // 3. Kayıt Defteri anahtarlarını sil
    RegDeleteKeyW(HKEY_CURRENT_USER, UNINSTALL_KEY);
    RegDeleteKeyW(HKEY_CURRENT_USER, APP_PATHS_KEY);

    std::wstring aumidKey = std::wstring(L"Software\\Classes\\AppUserModelId\\") + APP_ID;
    RegDeleteKeyW(HKEY_CURRENT_USER, aumidKey.c_str());

    HKEY hRun = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_REG_KEY, 0, KEY_SET_VALUE, &hRun) == ERROR_SUCCESS) {
        RegDeleteValueW(hRun, L"CopilotButton");
        RegCloseKey(hRun);
    }

    // 4. Başlat Menüsü kısayolunu sil
    wchar_t programsPath[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, 0, programsPath))) {
        std::wstring shortcutPath = std::wstring(programsPath) + L"\\Copilot Button.lnk";
        DeleteFileW(shortcutPath.c_str());
        SHChangeNotify(SHCNE_DELETE, SHCNF_PATHW, shortcutPath.c_str(), nullptr);
    }

    if (!silent) {
        MessageBoxW(
            nullptr,
            L"Copilot Button ve tüm bileşenleri başarıyla sistemden kaldırıldı.",
            L"Copilot Button",
            MB_OK | MB_ICONINFORMATION
        );
    }

    // 5. Kurulum klasörlerini temizle. Çalışan exe silinemediğinden bu adım,
    // mesaj kutusu kapandıktan sonra, süreç sonlanmadan hemen önce başlatılır.
    ScheduleInstallCleanup();
    return true;
}

// ─────────────────────────────────────────────
//  Kendi Kendini %ProgramFiles%\CopilotButton Klasörüne Taşıma
// ─────────────────────────────────────────────
bool CheckAndPerformSelfRelocate() {
    wchar_t currentExe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, currentExe, MAX_PATH);

    std::wstring targetDir = GetInstallDir();
    if (targetDir.empty()) {
        return false;
    }

    std::wstring targetExe = targetDir + L"\\CopilotButton.exe";

    // Zaten hedef konumda (%ProgramFiles%\CopilotButton\CopilotButton.exe) çalışıyorsa taşıma yapma
    if (_wcsicmp(currentExe, targetExe.c_str()) == 0) {
        return false;
    }

    CreateDirectoryW(targetDir.c_str(), nullptr);

    // Hedef konumda eski çalışan bir örnek varsa sonlandır ki CopyFile kilitlenmesin
    TerminateRunningAppInstances();
    Sleep(150);

    bool copied = false;
    for (int retry = 0; retry < 5; ++retry) {
        if (CopyFileW(currentExe, targetExe.c_str(), FALSE)) {
            copied = true;
            break;
        }
        Sleep(200);
    }

    if (!copied) {
        return false;
    }

    CreateStartMenuShortcut(targetExe);

    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, APP_PATHS_KEY, 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(hKey, nullptr, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(targetExe.c_str()),
                       static_cast<DWORD>((targetExe.length() + 1) * sizeof(wchar_t)));
        RegSetValueExW(hKey, L"Path", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(targetDir.c_str()),
                       static_cast<DWORD>((targetDir.length() + 1) * sizeof(wchar_t)));
        RegCloseKey(hKey);
    }

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    std::wstring launchCmd = L"\"" + targetExe + L"\" --delete-source \"" + currentExe + L"\"";

    std::vector<wchar_t> cmdBuf(launchCmd.begin(), launchCmd.end());
    cmdBuf.push_back(L'\0');

    if (CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, 0, nullptr, targetDir.c_str(), &si, &pi)) {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return true;
    }

    return false;
}

static constexpr UINT_PTR TIMER_ID_CLEANUP_OLD_SOURCE = 100;
static std::wstring       g_pendingDeleteSource;
static int                g_pendingDeleteAttempts = 0;

static void CALLBACK CleanupOldSourceTimerProc(HWND hwnd, UINT, UINT_PTR idEvent, DWORD) {
    if (g_pendingDeleteSource.empty() ||
        DeleteFileW(g_pendingDeleteSource.c_str()) ||
        ++g_pendingDeleteAttempts >= 20) {
        KillTimer(hwnd, idEvent);
        g_pendingDeleteSource.clear();
        g_pendingDeleteAttempts = 0;
    }
}

void CleanupOldSourceIfRequested(HWND hWnd) {
    const wchar_t* cmdLine = GetCommandLineW();
    const wchar_t* tag = L"--delete-source ";
    const wchar_t* pos = wcsstr(cmdLine, tag);
    if (!pos) return;

    pos += wcslen(tag);
    std::wstring sourcePath;

    if (*pos == L'"') {
        pos++;
        const wchar_t* end = wcschr(pos, L'"');
        if (end) sourcePath = std::wstring(pos, end - pos);
    } else {
        const wchar_t* end = wcschr(pos, L' ');
        if (end) sourcePath = std::wstring(pos, end - pos);
        else sourcePath = pos;
    }

    if (sourcePath.empty()) return;

    if (DeleteFileW(sourcePath.c_str())) {
        return;
    }

    if (hWnd && IsWindow(hWnd)) {
        g_pendingDeleteSource = std::move(sourcePath);
        g_pendingDeleteAttempts = 0;
        SetTimer(hWnd, TIMER_ID_CLEANUP_OLD_SOURCE, 500, CleanupOldSourceTimerProc);
    }
}
