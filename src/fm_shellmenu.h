/******************************************************************************
 *  fm_shellmenu.h - Windows 原生 Shell 右键菜单（IContextMenu 宿主）内部接口
 *  竹影清风PE文件资源管理器   竹影清风制作  FirTeam出品
 ******************************************************************************/
#pragma once
#include <windows.h>
#include <string>
#include <vector>

/* 尝试为本次右键构造 Windows 原生 Shell 菜单（与资源管理器完全一致：注册表静态
 * 动词 + 已安装的 Shell 扩展）。成功返回 true，原生项的命令 ID 范围是
 * [outIdFirst, outIdFirst + outCount)。失败（PE 裁剪环境 / 无菜单项）返回 false。 */
bool ShellMenu_Build(HWND hwnd, const std::wstring& folder,
                     const std::vector<std::wstring>& selected,
                     HMENU hMenu, UINT idFirst, UINT idLast,
                     UINT* outIdFirst, UINT* outCount);

/* TrackPopupMenu 返回后调用：cmdId 命中原生项则 InvokeCommand 并返回 true。
 * 调用方随后必须调用 ShellMenu_End() 释放 COM 对象。 */
bool ShellMenu_TryInvoke(HWND hwnd, int cmdId);

/* 把 WM_INITMENUPOPUP / WM_DRAWITEM / WM_MEASUREITEM / WM_MENUCHAR 转发给
 * IContextMenu2 / IContextMenu3。返回 true 表示已转发，*out 为应返回给系统的值。 */
bool ShellMenu_OnMenuMsg(UINT msg, WPARAM wp, LPARAM lp, LRESULT* out);

/* 释放本轮原生菜单相关的 COM 引用，复位状态。可重复调用。 */
void ShellMenu_End();

/* 当前是否有一轮原生菜单处于打开/待执行状态 */
bool ShellMenu_Active();