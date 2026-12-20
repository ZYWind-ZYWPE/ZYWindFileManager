/******************************************************************************
 *  zywfm_ext.h - 竹影清风PE文件资源管理器  外置扩展接口（右键菜单）
 *  竹影清风制作   FirTeam出品
 *
 *  ────────────────────────────────────────────────────────────────────────
 *  这是程序**预留的外置接口**：不需要改主程序源码，外部模块编译成一个普通
 *  的 DLL 放进 exe 同目录的 extensions\ 文件夹，就能往右键菜单里添加菜单项。
 *  菜单项与原生 Windows 资源管理器的 Shell 菜单项平级显示（同一级、同一个
 *  弹出菜单），点击后由扩展自己的命令行或回调处理。
 *
 *  用法：
 *    1. 新建 DLL 工程，包含本头文件；
 *    2. 导出 ZywFmExtGetMenu（必须）—— 在里面调用 builder->addItem / addSeparator
 *       添加菜单项；导出 ZywFmExtInvoke（可选）—— 菜单项被点击时收回调；
 *    3. 编译为 DLL，放到  <exe 目录>\extensions\  （例如 extensions\demo.dll）；
 *    4. 重新打开右键菜单即可看到扩展添加的菜单项。
 *
 *  最小示例（C/C++ 均可编译，完整版见 examples\ext_demo）：
 *
 *      #include "zywfm_ext.h"
 *
 *      DWORD WINAPI ZywFmExtGetMenu(const ZywFmExtContext* ctx,
 *                                   const ZywFmExtMenuBuilder* b)
 *      {
 *          ZywFmExtItem it = {0};
 *          it.cbSize = sizeof(it);
 *          it.label  = L"在命令提示符中打开(&C)";
 *          it.commandLine = L"%ComSpec% /k cd /d \"%d\"";   // %d = 当前目录
 *          b->addItem(b->user, &it);
 *          return 1;
 *      }
 *
 *  规则：
 *    · 所有字符串由宿主在回调返回前拷贝，扩展无需保留生命周期；
 *    · 返回的是添加的「菜单项」个数（addSeparator 不计）；
 *    · 扩展 DLL 抛出异常/崩溃会影响主程序，请自行保证稳定；
 *    · 卸载：扩展 DLL 在进程退出前一直驻留，无需手动释放。
 * ────────────────────────────────────────────────────────────────────────
 ******************************************************************************/
#ifndef ZYW_FM_EXT_H
#define ZYW_FM_EXT_H

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ZYW_FM_EXT_VERSION 1u

/* 右键菜单的上下文类型（对应 ZywFmExtContext::target） */
enum ZywFmExtTarget {
    ZYW_FM_EXT_BACKGROUND = 0,   /* 在文件夹空白处右键（paths 为空）        */
    ZYW_FM_EXT_ITEMS      = 1,   /* 右键了选中的文件 / 文件夹               */
    ZYW_FM_EXT_DRIVES     = 2    /* 在「此电脑」里右键了驱动器               */
};

/* 菜单项标志（ZywFmExtItem::flags 的位组合） */
#define ZYW_FM_EXT_ITEM_DEFAULT    0x00000001u   /* 默认项（粗体）          */
#define ZYW_FM_EXT_ITEM_DISABLED   0x00000002u   /* 置灰不可点              */
#define ZYW_FM_EXT_ITEM_CHECKED    0x00000004u   /* 带勾选标记              */
#define ZYW_FM_EXT_ITEM_RADIOCHECK 0x00000008u   /* 带圆点（单选）标记      */

/* 菜单上下文：由宿主填写，传给扩展的 ZywFmExtGetMenu / ZywFmExtInvoke */
typedef struct ZywFmExtContext {
    DWORD    cbSize;        /* = sizeof(ZywFmExtContext)                     */
    DWORD    version;       /* = ZYW_FM_EXT_VERSION                          */
    HWND     hwndOwner;     /* 主窗口句柄                                    */
    int      target;        /* ZywFmExtTarget：背景 / 选中项 / 驱动器        */
    LPCWSTR  currentDir;    /* 当前目录；「此电脑」下为 L""                  */
    LPCWSTR* paths;         /* 选中项完整路径数组（驱动器形如 L"C:\\"）      */
    int      pathCount;     /* 路径个数；空白处右键时为 0                    */
} ZywFmExtContext;

/* 一条菜单项 */
typedef struct ZywFmExtItem {
    DWORD   cbSize;         /* = sizeof(ZywFmExtItem)                        */
    LPCWSTR label;          /* 菜单文字，可带 & 快捷字母，如 L"打开(&O)"     */
    LPCWSTR verb;           /* 扩展自定义的动词，点击回调时原样传回（可空） */
    LPCWSTR iconPath;       /* 可选：图标来源（exe / dll / ico），可空       */
    int     iconIndex;      /* iconPath 为 exe/dll 时的图标索引（0 起）      */
    DWORD   flags;          /* ZYW_FM_EXT_ITEM_* 位组合                      */
    LPCWSTR commandLine;    /* 可选：点击后宿主直接执行的命令行              */
                            /*   %1 = 选中项完整路径（多项时每项执行一次）   */
                            /*   %d = 当前目录                               */
                            /*   没有 %1 则只执行一次                        */
} ZywFmExtItem;

/* 宿主提供的回调：扩展调用它们把菜单项交给宿主 */
typedef void (WINAPI *ZywFmExtAddItemFn)(void* user, const ZywFmExtItem* item);
typedef void (WINAPI *ZywFmExtAddSeparatorFn)(void* user);

typedef struct ZywFmExtMenuBuilder {
    DWORD                  cbSize;        /* = sizeof(ZywFmExtMenuBuilder) */
    void*                  user;          /* 宿主私有数据，回调时原样带回 */
    ZywFmExtAddItemFn      addItem;       /* 添加一条菜单项                */
    ZywFmExtAddSeparatorFn addSeparator;  /* 添加一条分隔线                */
} ZywFmExtMenuBuilder;

/* ============================ 扩展 DLL 导出函数 ============================ */

/* 【必须导出】右键菜单弹出前调用一次，扩展通过 builder 添加自己的菜单项。
 *   ctx      : 本次右键的上下文（目标类型 / 当前目录 / 选中路径）
 *   builder  : 宿主提供的添加回调
 *   返回值   : 添加的菜单项个数（0 = 本次不添加；addSeparator 不计数） */
typedef DWORD (WINAPI *ZywFmExtGetMenuFn)(const ZywFmExtContext* ctx,
                                          const ZywFmExtMenuBuilder* builder);

/* 【可选导出】扩展的菜单项被点击时先回调本函数（无论该项是否带 commandLine）。
 *   verb     : 该菜单项的 item->verb（原样传回）
 *   返回值   : TRUE = 扩展已自行处理，宿主不再执行 commandLine；
 *              FALSE = 宿主继续执行该菜单项的 commandLine（若有） */
typedef BOOL (WINAPI *ZywFmExtInvokeFn)(const ZywFmExtContext* ctx, LPCWSTR verb);

#ifdef __cplusplus
}
#endif

#endif /* ZYW_FM_EXT_H */