/******************************************************************************
 *  ext_demo.cpp - 竹影清风PE文件资源管理器  外置右键菜单扩展 示例
 *  竹影清风制作   FirTeam出品
 *
 *  演示外置预留接口（zywfm_ext.h）的两种用法：
 *    1. commandLine 方式：只填一行命令模板，宿主负责执行
 *         %1 = 选中项完整路径（多选时逐项执行一次）
 *         %d = 当前目录
 *    2. ZywFmExtInvoke 回调方式：扩展自己处理点击（本例：把完整路径复制到剪贴板）
 *
 *  编译（x64 Release，静态 CRT，不依赖 VC 运行库；也可直接运行 build.bat）：
 *      cl /nologo /LD /MT /O2 /utf-8 ext_demo.cpp /Fe:ext_demo.dll
 *  部署：把生成的 ext_demo.dll 放到
 *      <竹影清风PE文件资源管理器.exe 所在目录>\extensions\ext_demo.dll
 *  然后右键任意文件 / 文件夹 / 空白处 / 驱动器，即可在菜单末尾看到示例项。
 ******************************************************************************/
#include "zywfm_ext.h"
#include <string>

/* 32 位（x86）下 WINAPI = __stdcall，导出名会被修饰成 _ZywFmExtGetMenu@8；
 * 宿主按不含修饰的名字查找导出，所以用链接器 pragma 额外导出一份干净的名字。 */
#ifdef _M_IX86
#pragma comment(linker, "/EXPORT:ZywFmExtGetMenu=_ZywFmExtGetMenu@8")
#pragma comment(linker, "/EXPORT:ZywFmExtInvoke=_ZywFmExtInvoke@8")
#endif

/* 把一段文本放进剪贴板（CF_UNICODETEXT） */
static void CopyTextToClipboard(HWND owner, const wchar_t* text)
{
    if (!text) return;
    size_t len = wcslen(text) + 1;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, len * sizeof(wchar_t));
    if (!mem) return;
    void* p = GlobalLock(mem);
    if (p) {
        memcpy(p, text, len * sizeof(wchar_t));
        GlobalUnlock(mem);
    }
    if (!OpenClipboard(owner)) { GlobalFree(mem); return; }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);
    CloseClipboard();
}

static void AddCmd(const ZywFmExtMenuBuilder* b, const wchar_t* label,
                   const wchar_t* verb, const wchar_t* cmd)
{
    ZywFmExtItem it = {};
    it.cbSize      = sizeof(it);
    it.label       = label;
    it.verb        = verb;
    it.commandLine = cmd;
    b->addItem(b->user, &it);
}

/* 【必须导出】宿主在右键菜单弹出前调用，返回添加的菜单项个数 */
extern "C" __declspec(dllexport) DWORD WINAPI ZywFmExtGetMenu(const ZywFmExtContext* ctx,
                                                              const ZywFmExtMenuBuilder* b)
{
    DWORD n = 0;
    if (!ctx || !b || b->cbSize < sizeof(ZywFmExtMenuBuilder) || !b->addItem) return 0;

    switch (ctx->target) {
    case ZYW_FM_EXT_BACKGROUND:
        /* 文件夹空白处：命令模板里用 %d 取当前目录 */
        AddCmd(b, L"\u5728\u547D\u4EE4\u63D0\u793A\u7B26\u4E2D\u6253\u5F00(&C)",
               L"cmd_here", L"%ComSpec% /k cd /d \"%d\"");
        n++;
        break;
    case ZYW_FM_EXT_ITEMS:
        /* 选中了文件/文件夹：回调方式（verb = copy_path） + 命令行方式（%1 逐项执行） */
        AddCmd(b, L"\u590D\u5236\u5B8C\u6574\u8DEF\u5F84(&P)", L"copy_path", NULL);
        AddCmd(b, L"\u7528\u8BB0\u4E8B\u672C\u6253\u5F00\uFF08\u6269\u5C55\u793A\u4F8B\uFF09(&T)",
               L"open_notepad", L"notepad.exe \"%1\"");
        n += 2;
        break;
    case ZYW_FM_EXT_DRIVES:
        /* 「此电脑」里的驱动器：%1 是驱动器根路径，如 C:\ */
        AddCmd(b, L"\u5728\u547D\u4EE4\u63D0\u793A\u7B26\u4E2D\u8FDB\u5165\u8BE5\u76D8(&C)",
               L"drive_cmd", L"%ComSpec% /k cd /d \"%1\"");
        n++;
        break;
    }
    return n;
}

/* 【可选导出】菜单项被点击时先回调这里；返回 TRUE 表示已处理，宿主不再执行 commandLine */
extern "C" __declspec(dllexport) BOOL WINAPI ZywFmExtInvoke(const ZywFmExtContext* ctx, LPCWSTR verb)
{
    if (!ctx || !verb) return FALSE;
    if (wcscmp(verb, L"copy_path") == 0) {
        std::wstring all;
        for (int i = 0; i < ctx->pathCount; i++) {
            if (i) all += L"\r\n";
            all += ctx->paths[i];
        }
        CopyTextToClipboard(ctx->hwndOwner, all.c_str());
        return TRUE;
    }
    return FALSE;   /* 其余动词交给宿主执行 commandLine */
}