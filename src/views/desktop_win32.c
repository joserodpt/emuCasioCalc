/* --install-desktop on Windows: a shortcut in the Start menu, which finds
 * the emulator by name and can be pinned to the taskbar. The icon is the
 * one in the program. */
#include <stdio.h>
#include <string.h>

#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>

#include "host.h"
#include "platform.h"

#define SHORTCUT    L"\\emuCasioCalc.lnk"
#define CONSOLE_EXE "emucasiocalc.exe"
#define WINDOW_EXE  "emucasiocalcw.exe" /* the same without a console */

static bool to_wide(const char *s, wchar_t *w, int cap)
{
    return MultiByteToWideChar(CP_UTF8, 0, s, -1, w, cap) > 0;
}

/* Writes the shortcut file lnk, running target in folder. */
static HRESULT write_shortcut(const wchar_t *lnk, const wchar_t *target, const wchar_t *folder)
{
    IShellLinkW *link = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link);
    if (FAILED(hr))
        return hr;
    hr = IShellLinkW_SetPath(link, target);
    if (SUCCEEDED(hr))
        hr = IShellLinkW_SetWorkingDirectory(link, folder); /* where storage\ is */
    if (SUCCEEDED(hr))
        hr = IShellLinkW_SetDescription(link, L"Emulator for Casio fx-CG graphing calculator add-ins");
    if (SUCCEEDED(hr))
        hr = IShellLinkW_SetIconLocation(link, target, 0);
    IPersistFile *file = NULL;
    if (SUCCEEDED(hr))
        hr = IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&file);
    if (SUCCEEDED(hr)) {
        hr = IPersistFile_Save(file, lnk, TRUE);
        IPersistFile_Release(file);
    }
    IShellLinkW_Release(link);
    return hr;
}

bool desktop_install(const char *run)
{
    char full[HOST_PATH_MAX];
    if (!host_realpath(run, full, sizeof full)) {
        fprintf(stderr, "install: can't find %s\n", run);
        return false;
    }
    /* The console program opens a console window from the Start menu: run the
     * windowed one beside it */
    if (!host_strcasecmp(host_basename(full), CONSOLE_EXE)) {
        char folder[HOST_PATH_MAX], windowed[HOST_PATH_MAX];
        snprintf(folder, sizeof folder, "%s", full);
        host_parent(folder);
        host_join(windowed, sizeof windowed, folder, WINDOW_EXE);
        HostStat st;
        if (host_stat(windowed, &st))
            snprintf(full, sizeof full, "%s", windowed);
    }
    char folder[HOST_PATH_MAX];
    snprintf(folder, sizeof folder, "%s", full);
    host_parent(folder);

    wchar_t target[HOST_PATH_MAX], start_in[HOST_PATH_MAX], lnk[MAX_PATH + 32];
    if (!to_wide(full, target, HOST_PATH_MAX) || !to_wide(folder, start_in, HOST_PATH_MAX))
        return false;
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_PROGRAMS | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, lnk))) {
        fprintf(stderr, "install: can't find the Start menu's folder\n");
        return false;
    }
    wcscat(lnk, SHORTCUT);
    char shown[(MAX_PATH + 32) * 3];
    if (WideCharToMultiByte(CP_UTF8, 0, lnk, -1, shown, sizeof shown, NULL, NULL) <= 0)
        snprintf(shown, sizeof shown, "the shortcut");

    HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    HRESULT hr = write_shortcut(lnk, target, start_in);
    if (SUCCEEDED(init))
        CoUninitialize();
    if (FAILED(hr)) {
        fprintf(stderr, "install: can't write %s (error 0x%08lX)\n", shown, (unsigned long)hr);
        return false;
    }
    printf("wrote %s (runs %s)\n", shown, full);
    return true;
}
