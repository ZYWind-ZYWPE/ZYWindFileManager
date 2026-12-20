/******************************************************************************
 *  fm_ext.cpp - 外置扩展（右键菜单接口）宿主实现
 *  竹影清风PE文件资源管理器   竹影清风制作  FirTeam出品
 *
 *  ────────────────────────────────────────────────────────────────────────
 *  加载  <exe 目录>\extensions\*.dll ，每个 DLL 导出 ZywFmExtGetMenu 即可在
 *  右键菜单里追加自己的菜单项（接口定义见 zywfm_ext.h）。
 *
 *  扩展项追加在原生 Shell 右键菜单（fm_shellmenu.cpp）之后、同一级显示。
 *
 *  设计要点：
 *    · 扩展 DLL 只在第一次弹右键菜单时才扫描加载（延迟加载），
 *      没有 extensions 目录时零开销；
 *    · 扩展回调里只交出菜单文字 / 命令行的**副本**，DLL 无需管理生命周期；
 *    · 命令行支持 %1（选中项完整路径，多项逐项执行）与 %d（当前目录）；
 *    · 单个 DLL 加载失败、缺少导出、回调抛错都只记日志并跳过，不影响主程序。
 * ────────────────────────────────────────────────────────────────────────
 ******************************************************************************/
#include "zywpe.h"
#include "fm_ext.h"
#include <algorithm>

namespace {

struct ExtDll {
    HMODULE            hmod = NULL;
    std::wstring       path;
    ZywFmExtGetMenuFn  getMenu = NULL;
    ZywFmExtInvokeFn   invoke = NULL;
};

std::vector<ExtDll> g_exts;
bool                g_extScanned = false;

/* 扩展项图标（菜单项位图，在菜单存活期间必须有效） */
std::vector<HBITMAP> g_extIcons;

/* HICON → 32bpp 位图（菜单项 MIIM_BITMAP 用）。
 * DrawIconEx 画进 32bpp DIB 后：本身带 alpha 的图标保留 alpha；老式无 alpha 的
 * 图标（alpha 全 0）把非黑像素补成不透明，避免菜单里画出来是透明的一片。 */
HBITMAP IconToMenuBitmap(HICON ic, int sz)
{
    if (!ic || sz <= 0) return NULL;
    HDC screen = GetDC(NULL);
    if (!screen) return NULL;
    BITMAPINFO bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth       = sz;
    bi.bmiHeader.biHeight      = -sz;
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = NULL;
    HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    HDC mdc = CreateCompatibleDC(screen);
    ReleaseDC(NULL, screen);
    if (!dib || !bits || !mdc) {
        if (dib) DeleteObject(dib);
        if (mdc) DeleteDC(mdc);
        return NULL;
    }
    HGDIOBJ old = SelectObject(mdc, dib);
    memset(bits, 0, (size_t)sz * sz * 4);
    DrawIconEx(mdc, 0, 0, ic, sz, sz, 0, NULL, DI_NORMAL);
    SelectObject(mdc, old);
    DeleteDC(mdc);

    unsigned char* p = (unsigned char*)bits;
    bool anyAlpha = false;
    for (int i = 0; i < sz * sz; i++) if (p[i * 4 + 3]) { anyAlpha = true; break; }
    if (!anyAlpha) {
        for (int i = 0; i < sz * sz; i++)
            if (p[i * 4] | p[i * 4 + 1] | p[i * 4 + 2]) p[i * 4 + 3] = 255;
    }
    return dib;
}

/* 一次 AppendMenu 过程的临时状态（通过 builder.user 传给回调） */
struct ExtBuildState {
    HMENU                      hMenu = NULL;
    UINT                       nextId = 0;
    UINT                       idMax = 0;
    int                        dllIndex = -1;
    DWORD                      count = 0;
    std::vector<FmExtMenuItem>* out = NULL;
};

/* cx 目录（exe 所在目录） */
std::wstring ExeDir()
{
    wchar_t buf[MAX_PATH * 2] = { 0 };
    DWORD n = GetModuleFileNameW(NULL, buf, _countof(buf));
    if (!n || n >= _countof(buf)) return L"";
    std::wstring p(buf, n);
    size_t k = p.find_last_of(L"\\/");
    return (k == std::wstring::npos) ? L"" : p.substr(0, k + 1);   /* 带结尾 '\' */
}

void ExtScan()
{
    if (g_extScanned) return;
    g_extScanned = true;

    const std::wstring dir = ExeDir() + L"extensions";
    const std::wstring pat = dir + L"\\*.dll";
    WIN32_FIND_DATAW fd;
    HANDLE hf = FindFirstFileW(pat.c_str(), &fd);
    if (hf == INVALID_HANDLE_VALUE) return;      /* 没有 extensions 目录：正常情况 */

    std::vector<std::wstring> names;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        names.push_back(fd.cFileName);
    } while (FindNextFileW(hf, &fd));
    FindClose(hf);
    std::sort(names.begin(), names.end());       /* 按文件名排序，菜单顺序稳定 */

    for (size_t i = 0; i < names.size(); i++) {
        const std::wstring full = dir + L"\\" + names[i];
        HMODULE hm = LoadLibraryW(full.c_str());
        if (!hm) {
            LogWrite(L"WARN", (L"ext: LoadLibrary 失败 " + full).c_str());
            continue;
        }
        ZywFmExtGetMenuFn gm = (ZywFmExtGetMenuFn)GetProcAddress(hm, "ZywFmExtGetMenu");
        if (!gm) {
            LogWrite(L"WARN", (L"ext: 缺少导出 ZywFmExtGetMenu " + full).c_str());
            FreeLibrary(hm);
            continue;
        }
        ExtDll e;
        e.hmod    = hm;
        e.path    = full;
        e.getMenu = gm;
        e.invoke  = (ZywFmExtInvokeFn)GetProcAddress(hm, "ZywFmExtInvoke");
        g_exts.push_back(e);
        LogWrite(L"INFO", (L"ext: 已加载 " + full).c_str());
    }
}

/* 构造给扩展 DLL 看的 C 版上下文（路径指针指向 paths 里的稳定缓冲区） */
struct ExtCtxC {
    ZywFmExtContext          c;
    std::vector<LPCWSTR>     ptrs;
};

ExtCtxC MakeExtCtxC(const FmExtHostContext& ctx)
{
    ExtCtxC o;
    ZeroMemory(&o.c, sizeof(o.c));
    o.ptrs.reserve(ctx.paths.size());
    for (size_t i = 0; i < ctx.paths.size(); i++) o.ptrs.push_back(ctx.paths[i].c_str());
    o.c.cbSize     = sizeof(ZywFmExtContext);
    o.c.version    = ZYW_FM_EXT_VERSION;
    o.c.hwndOwner  = ctx.hwndOwner;
    o.c.target     = ctx.target;
    o.c.currentDir = ctx.currentDir.c_str();
    o.c.paths      = o.ptrs.empty() ? NULL : &o.ptrs[0];
    o.c.pathCount  = (int)o.ptrs.size();
    return o;
}

void WINAPI ExtAddItemCb(void* user, const ZywFmExtItem* item)
{
    ExtBuildState* st = (ExtBuildState*)user;
    if (!st || !item || !st->hMenu || !st->out) return;
    if (item->cbSize < sizeof(ZywFmExtItem)) return;
    if (!item->label || !item->label[0]) return;
    if (st->count >= 256) return;                       /* 单项扩展上限，防失控 */
    if (st->nextId >= st->idMax) return;

    const UINT id = st->nextId++;
    FmExtMenuItem mi;
    mi.label       = item->label;
    mi.verb        = item->verb ? item->verb : L"";
    mi.iconPath    = item->iconPath ? item->iconPath : L"";
    mi.iconIndex   = item->iconIndex;
    mi.flags       = item->flags;
    mi.commandLine = item->commandLine ? item->commandLine : L"";
    mi.dllIndex    = st->dllIndex;

    UINT mf = MF_STRING;
    if (item->flags & ZYW_FM_EXT_ITEM_DISABLED)  mf |= MF_GRAYED;
    if (item->flags & ZYW_FM_EXT_ITEM_CHECKED)   mf |= MF_CHECKED;
    /* 单选标记（RADIOCHECK）在普通字符串菜单项上按勾选显示即可 */
    if (item->flags & ZYW_FM_EXT_ITEM_RADIOCHECK) mf |= MF_CHECKED;
    if (!AppendMenuW(st->hMenu, mf, id, mi.label.c_str())) return;

    /* 图标（可选）：从 exe / dll / ico 里取系统小图标尺寸 */
    if (!mi.iconPath.empty()) {
        int sz = GetSystemMetrics(SM_CXSMICON);
        if (sz <= 0) sz = 16;
        HICON ic = NULL;
        ExtractIconExW(mi.iconPath.c_str(), mi.iconIndex, NULL, &ic, 1);
        if (!ic) ic = (HICON)LoadImageW(NULL, mi.iconPath.c_str(), IMAGE_ICON, sz, sz,
                                        LR_LOADFROMFILE);
        if (ic) {
            HBITMAP bmp = IconToMenuBitmap(ic, sz);
            DestroyIcon(ic);
            if (bmp) {
                g_extIcons.push_back(bmp);
                MENUITEMINFOW mii;
                ZeroMemory(&mii, sizeof(mii));
                mii.cbSize   = sizeof(mii);
                mii.fMask    = MIIM_BITMAP;
                mii.hbmpItem = bmp;
                SetMenuItemInfoW(st->hMenu, id, FALSE, &mii);
            }
        }
    }
    if (item->flags & ZYW_FM_EXT_ITEM_DEFAULT)
        SetMenuDefaultItem(st->hMenu, id, FALSE);

    st->out->push_back(mi);
    st->count++;
}

void WINAPI ExtAddSepCb(void* user)
{
    ExtBuildState* st = (ExtBuildState*)user;
    if (!st || !st->hMenu) return;
    AppendMenuW(st->hMenu, MF_SEPARATOR, 0, NULL);
}

/* 把 s 里所有 from 替换成 to（to 每次取 vals[i] 或者固定值；这里用回调形式太绕，直接写两份） */
std::wstring ReplaceAllW(const std::wstring& s, const wchar_t* from, const std::wstring& to)
{
    std::wstring r;
    const size_t fl = wcslen(from);
    size_t pos = 0;
    for (;;) {
        size_t k = s.find(from, pos);
        if (k == std::wstring::npos) { r.append(s, pos, std::wstring::npos); break; }
        r.append(s, pos, k - pos);
        r += to;
        pos = k + fl;
    }
    return r;
}

void RunExtensionCommand(const std::wstring& tmpl, const FmExtHostContext& ctx)
{
    if (tmpl.empty()) return;
    std::wstring base = tmpl;
    if (!ctx.currentDir.empty())
        base = ReplaceAllW(base, L"%d", ctx.currentDir);

    if (base.find(L"%1") != std::wstring::npos && !ctx.paths.empty()) {
        for (size_t i = 0; i < ctx.paths.size(); i++) {
            std::wstring cmd = ReplaceAllW(base, L"%1", ctx.paths[i]);
            RunCommand(cmd);
        }
    } else {
        RunCommand(base);
    }
}

/* 单独拆出来：函数里只有 POD 局部变量，才能安全使用 SEH 的 __try/__except
 * （带析构对象（std::wstring 等）的函数里写 __try 会触发 C2712）。 */
bool SafeCallGetMenu(ZywFmExtGetMenuFn fn, const ZywFmExtContext* c,
                     const ZywFmExtMenuBuilder* b)
{
    __try {
        fn(c, b);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SafeCallInvoke(ZywFmExtInvokeFn fn, const ZywFmExtContext* c, LPCWSTR verb, BOOL* handled)
{
    __try {
        *handled = fn(c, verb);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} /* namespace */

int FmExt_AppendMenu(HMENU hMenu, UINT idFirst, UINT idMax,
                     const FmExtHostContext& ctx, std::vector<FmExtMenuItem>& outItems)
{
    if (!hMenu) return 0;
    ExtScan();

    /* 上一轮菜单的图标位图可以回收了（旧菜单此时早已销毁） */
    for (size_t i = 0; i < g_extIcons.size(); i++) if (g_extIcons[i]) DeleteObject(g_extIcons[i]);
    g_extIcons.clear();

    if (g_exts.empty()) return 0;

    ExtCtxC cc = MakeExtCtxC(ctx);
    ExtBuildState st;
    st.hMenu  = hMenu;
    st.nextId = idFirst;
    st.idMax  = idMax;
    st.out    = &outItems;

    ZywFmExtMenuBuilder b;
    b.cbSize       = sizeof(b);
    b.user         = &st;
    b.addItem      = ExtAddItemCb;
    b.addSeparator = ExtAddSepCb;

    /* 先收集再一次性写入菜单：只要有一项，就在菜单末尾前补一条分隔线。
     * 做法：先记下当前项数，扩展添加完后再把分隔线插到「原末尾」位置。 */
    int before = GetMenuItemCount(hMenu);
    if (before < 0) before = 0;

    UINT total = 0;
    for (int i = 0; i < (int)g_exts.size(); i++) {
        st.dllIndex = i;
        st.count = 0;
        if (!SafeCallGetMenu(g_exts[i].getMenu, &cc.c, &b))
            LogWrite(L"ERR ", (L"ext: 回调异常，已跳过 " + g_exts[i].path).c_str());
        total += st.count;
    }

    if (total > 0 && before > 0)
        InsertMenuW(hMenu, before, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);

    return (int)total;
}

bool FmExt_Invoke(UINT idFirst, const std::vector<FmExtMenuItem>& items,
                  UINT cmdId, const FmExtHostContext& ctx)
{
    if (cmdId < idFirst) return false;
    UINT idx = cmdId - idFirst;
    if (idx >= items.size()) return false;
    const FmExtMenuItem& mi = items[idx];

    ExtCtxC cc = MakeExtCtxC(ctx);
    BOOL handled = FALSE;
    bool invoked = false;
    if (mi.dllIndex >= 0 && mi.dllIndex < (int)g_exts.size() && g_exts[mi.dllIndex].invoke) {
        if (SafeCallInvoke(g_exts[mi.dllIndex].invoke, &cc.c, mi.verb.c_str(), &handled))
            invoked = (handled != FALSE);
        else
            LogWrite(L"ERR ", (L"ext: 回调异常 " + g_exts[mi.dllIndex].path).c_str());
    }
    if (!invoked && !mi.commandLine.empty()) {
        RunExtensionCommand(mi.commandLine, ctx);
        invoked = true;
    }
    (void)invoked;
    return true;
}

void FmExt_UnloadAll()
{
    for (size_t i = 0; i < g_extIcons.size(); i++) if (g_extIcons[i]) DeleteObject(g_extIcons[i]);
    g_extIcons.clear();
    for (size_t i = 0; i < g_exts.size(); i++)
        if (g_exts[i].hmod) FreeLibrary(g_exts[i].hmod);
    g_exts.clear();
    g_extScanned = false;
}