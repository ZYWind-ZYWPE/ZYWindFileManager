/******************************************************************************
 *  fm_ext.h - 外置扩展（右键菜单）宿主侧内部声明
 *  竹影清风PE文件资源管理器   竹影清风制作  FirTeam出品
 *
 *  对外公开的接口契约在 zywfm_ext.h（给扩展 DLL 作者看的）；
 *  本文件只在主程序内部使用，描述宿主这一侧怎么调用扩展、怎么回收结果。
 ******************************************************************************/
#pragma once
#include "zywfm_ext.h"
#include <windows.h>
#include <string>
#include <vector>

/* 宿主保存的一条外置菜单项副本 */
struct FmExtMenuItem {
    std::wstring label;
    std::wstring verb;
    std::wstring iconPath;
    int          iconIndex = 0;
    DWORD        flags = 0;
    std::wstring commandLine;
    int          dllIndex = -1;
};

/* 本次右键的上下文（宿主侧，字符串用 std::wstring 持有） */
struct FmExtHostContext {
    HWND                     hwndOwner = NULL;
    int                      target = ZYW_FM_EXT_BACKGROUND;
    std::wstring             currentDir;
    std::vector<std::wstring> paths;
};

/* 把外置扩展提供的菜单项追加到 hMenu。
 *   hMenu       目标弹出菜单（非空时自动先补一条分隔线）
 *   idFirst     分给这些菜单项的命令 ID 起点（idFirst .. idMax-1）
 *   outItems    输出：按命令 ID 顺序排列的菜单项副本（下标 = cmdId - idFirst）
 * 返回追加的菜单项个数（不含分隔线）。不修改 outItems 的已有内容。 */
int  FmExt_AppendMenu(HMENU hMenu, UINT idFirst, UINT idMax,
                      const FmExtHostContext& ctx, std::vector<FmExtMenuItem>& outItems);

/* 处理外置扩展菜单项的点击（cmdId 为 TrackPopupMenu 的返回值）。
 * 返回 true 表示确实命中了某个扩展项（调用方应刷新列表）。 */
bool FmExt_Invoke(UINT idFirst, const std::vector<FmExtMenuItem>& items,
                  UINT cmdId, const FmExtHostContext& ctx);

/* 卸载全部扩展 DLL（退出时调用；不调用也会随进程结束释放） */
void FmExt_UnloadAll();