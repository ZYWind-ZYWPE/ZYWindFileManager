/******************************************************************************
 *  fm_shellmenu.cpp - Windows 原生 Shell 右键菜单宿主（IContextMenu2 / IContextMenu3）
 *  竹影清风PE文件资源管理器   竹影清风制作  FirTeam出品
 *
 *  ────────────────────────────────────────────────────────────────────────
 *  目的：让右键菜单和 Windows 原生文件资源管理器**完全一致**——
 *    · 选中 1 个 / 多个文件或文件夹：IShellFolder::GetUIObjectOf(IID_IContextMenu)
 *      拿到 Shell 的真实菜单：「打开 / 打开方式 / 发送到 / 剪切 / 复制 / 创建快捷方式 /
 *      删除 / 重命名 / 属性」以及 7-Zip、WinRAR、Git、杀软等所有已注册的
 *      Shell 扩展项、注册表静态动词（HKCR\*\shell、Directory\shell …）；
 *    · 文件夹空白处：IShellFolder::CreateViewObject(IID_IContextMenu)，
 *      即「查看 / 排序方式 / 分组依据 / 刷新 / 粘贴 / 新建 / 撤销 …」；
 *    · 「此电脑」里选中的驱动器：按驱动器根路径（C:\）走同一套 GetUIObjectOf。
 *
 *  实现要点：
 *    · IContextMenu2/IContextMenu3 的 WM_INITMENUPOPUP / WM_DRAWITEM /
 *      WM_MEASUREITEM / WM_MENUCHAR 必须转发给 Shell，否则级联子菜单和自绘项
 *      （例如「发送到 ▸」「打开方式」）会画不出来或点不动；
 *    · 原生项命令 ID 从 idFirst 起连续编号，TrackPopupMenu 返回后按偏移量以
 *      MAKEINTRESOURCE(offset) 调 InvokeCommand（CMIC_MASK_UNICODE）；
 *    · 任何一步失败（SHParseDisplayName / GetUIObjectOf / CreateViewObject /
 *      QueryContextMenu）都干净回滚并返回 false，此时菜单里只剩外置扩展项（如有）。
 * ────────────────────────────────────────────────────────────────────────
 ******************************************************************************/
#include "zywpe.h"
#include <shlguid.h>
#include "fm_shellmenu.h"

namespace {

struct ShellMenuState {
    HWND           hwnd    = NULL;
    IContextMenu*  pcm     = NULL;
    IContextMenu2* pcm2    = NULL;
    IContextMenu3* pcm3    = NULL;
    UINT           idFirst = 0;
    UINT           count   = 0;
    std::wstring   folder;
    bool           active  = false;
};

ShellMenuState g_sm;

/* 从选中项路径取 (父文件夹 IShellFolder, 子 PIDL 列表) */
bool BindSelected(HWND hwnd, const std::vector<std::wstring>& selected, IContextMenu** out)
{
    *out = NULL;
    if (selected.empty()) return false;

    std::vector<PIDLIST_RELATIVE> children;
    std::vector<PVOID> owned;                 /* 全部需要 CoTaskMemFree 的绝对 PIDL */
    for (size_t i = 0; i < selected.size(); i++) {
        PIDLIST_ABSOLUTE pidl = NULL;
        HRESULT hr = SHParseDisplayName(selected[i].c_str(), NULL, &pidl, 0, NULL);
        if (FAILED(hr) || !pidl) {
            for (size_t k = 0; k < owned.size(); k++) CoTaskMemFree(owned[k]);
            return false;
        }
        owned.push_back(pidl);
        /* 同一文件夹下的各个选中项，其绝对 PIDL 的最后一段就是相对父文件夹的子 PIDL。
         * （不要用 psf->ParseDisplayName 解析完整路径——它只认相对名，多个选中项会失败） */
        children.push_back(ILFindLastID(pidl));
    }

    IShellFolder* psf = NULL;
    PCUITEMID_CHILD childFirst = NULL;
    HRESULT hr = SHBindToParent((PCIDLIST_ABSOLUTE)owned[0], IID_IShellFolder,
                                (void**)&psf, &childFirst);
    if (FAILED(hr) || !psf) {
        for (size_t k = 0; k < owned.size(); k++) CoTaskMemFree(owned[k]);
        return false;
    }
    /* 第一项用 SHBindToParent 给出的子 PIDL（与 children[0] 等价，这里显式替换更稳） */
    if (childFirst) children[0] = (PIDLIST_RELATIVE)childFirst;

    IContextMenu* cm = NULL;
    hr = psf->GetUIObjectOf(hwnd, (UINT)children.size(),
                            (PCUITEMID_CHILD_ARRAY)&children[0],
                            IID_IContextMenu, NULL, (void**)&cm);
    if (SUCCEEDED(hr) && cm) *out = cm;

    psf->Release();
    for (size_t k = 0; k < owned.size(); k++) CoTaskMemFree(owned[k]);
    return *out != NULL;
}

/* 文件夹空白处：取该文件夹视图的 CreateViewObject(IContextMenu) */
bool BindBackground(HWND hwnd, const std::wstring& folder, IContextMenu** out)
{
    *out = NULL;
    if (folder.empty()) return false;

    PIDLIST_ABSOLUTE pidl = NULL;
    HRESULT hr = SHParseDisplayName(folder.c_str(), NULL, &pidl, 0, NULL);
    if (FAILED(hr) || !pidl) return false;

    IShellFolder* desktop = NULL;
    hr = SHGetDesktopFolder(&desktop);
    if (FAILED(hr) || !desktop) { CoTaskMemFree(pidl); return false; }

    IShellFolder* psf = NULL;
    hr = desktop->BindToObject(pidl, NULL, IID_IShellFolder, (void**)&psf);
    desktop->Release();
    CoTaskMemFree(pidl);
    if (FAILED(hr) || !psf) return false;

    IContextMenu* cm = NULL;
    hr = psf->CreateViewObject(hwnd, IID_IContextMenu, (void**)&cm);
    psf->Release();
    if (SUCCEEDED(hr) && cm) *out = cm;
    return *out != NULL;
}

/* IContextMenu2::HandleMenuMsg 不返回 LRESULT，按消息类型给一个合理的默认返回值 */
LRESULT DefaultMsgResult(UINT msg)
{
    if (msg == WM_MEASUREITEM || msg == WM_DRAWITEM) return TRUE;
    return 0;
}

} /* namespace */

bool ShellMenu_Build(HWND hwnd, const std::wstring& folder,
                     const std::vector<std::wstring>& selected,
                     HMENU hMenu, UINT idFirst, UINT idLast,
                     UINT* outIdFirst, UINT* outCount)
{
    if (outIdFirst) *outIdFirst = idFirst;
    if (outCount)   *outCount = 0;
    if (!hMenu) return false;

    ShellMenu_End();

    IContextMenu* pcm = NULL;
    bool got = selected.empty() ? BindBackground(hwnd, folder, &pcm)
                                : BindSelected(hwnd, selected, &pcm);
    if (!got || !pcm) return false;

    /* CMF_EXPLORE：与资源管理器一致的「资源管理器动词集」；
     * 按住 Shift 再右键 = 扩展动词（如「在此处打开 PowerShell 窗口」）。 */
    UINT flags = CMF_NORMAL | CMF_EXPLORE;
    if (GetKeyState(VK_SHIFT) & 0x8000) flags |= CMF_EXTENDEDVERBS;

    int pos = GetMenuItemCount(hMenu);
    if (pos < 0) pos = 0;

    HRESULT hr = pcm->QueryContextMenu(hMenu, pos, idFirst, idLast, flags);
    if (FAILED(hr)) { pcm->Release(); return false; }

    UINT added = (UINT)HRESULT_CODE(hr);
    if (added == 0) { pcm->Release(); return false; }

    IContextMenu2* cm2 = NULL;
    IContextMenu3* cm3 = NULL;
    pcm->QueryInterface(IID_IContextMenu3, (void**)&cm3);
    pcm->QueryInterface(IID_IContextMenu2, (void**)&cm2);

    g_sm.hwnd    = hwnd;
    g_sm.pcm     = pcm;
    g_sm.pcm2    = cm2;
    g_sm.pcm3    = cm3;
    g_sm.idFirst = idFirst;
    g_sm.count   = added;
    g_sm.folder  = folder;
    g_sm.active  = true;

    if (outIdFirst) *outIdFirst = idFirst;
    if (outCount)   *outCount = added;
    return true;
}

bool ShellMenu_TryInvoke(HWND hwnd, int cmdId)
{
    if (!g_sm.active || !g_sm.pcm) return false;
    if (cmdId < (int)g_sm.idFirst || cmdId >= (int)(g_sm.idFirst + g_sm.count)) return false;

    CMINVOKECOMMANDINFOEX ici;
    ZeroMemory(&ici, sizeof(ici));
    ici.cbSize       = sizeof(ici);
    ici.fMask        = CMIC_MASK_UNICODE;
    ici.hwnd         = hwnd;
    ici.lpVerb       = MAKEINTRESOURCEA(cmdId - (int)g_sm.idFirst);
    ici.lpVerbW      = MAKEINTRESOURCEW(cmdId - (int)g_sm.idFirst);
    ici.nShow        = SW_SHOWNORMAL;
    ici.lpDirectoryW = g_sm.folder.empty() ? NULL : g_sm.folder.c_str();

    g_sm.pcm->InvokeCommand((LPCMINVOKECOMMANDINFO)&ici);
    return true;
}

bool ShellMenu_OnMenuMsg(UINT msg, WPARAM wp, LPARAM lp, LRESULT* out)
{
    if (out) *out = 0;
    if (!g_sm.active) return false;
    if (msg != WM_INITMENUPOPUP && msg != WM_DRAWITEM && msg != WM_MEASUREITEM &&
        msg != WM_MENUCHAR)
        return false;

    if (g_sm.pcm3) {
        LRESULT lr = 0;
        HRESULT hr = g_sm.pcm3->HandleMenuMsg2(msg, wp, lp, &lr);
        if (SUCCEEDED(hr)) {
            if (out) *out = lr;
            return true;
        }
    }
    if (g_sm.pcm2) {
        HRESULT hr = g_sm.pcm2->HandleMenuMsg(msg, wp, lp);
        if (SUCCEEDED(hr)) {
            if (out) *out = DefaultMsgResult(msg);
            return true;
        }
    }
    return false;
}

void ShellMenu_End()
{
    if (g_sm.pcm3) g_sm.pcm3->Release();
    if (g_sm.pcm2) g_sm.pcm2->Release();
    if (g_sm.pcm)  g_sm.pcm->Release();
    g_sm.pcm     = NULL;
    g_sm.pcm2    = NULL;
    g_sm.pcm3    = NULL;
    g_sm.hwnd    = NULL;
    g_sm.idFirst = 0;
    g_sm.count   = 0;
    g_sm.folder.clear();
    g_sm.active  = false;
}

bool ShellMenu_Active() { return g_sm.active; }