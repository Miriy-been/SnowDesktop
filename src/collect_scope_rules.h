/**
 * @file collect_scope_rules.h
 * @brief 桌面文件“收集”的页面作用域规则。
 *
 * “收集桌面项目”只应把组件所在页面的图标收进组件，其他页面上的图标
 * 留在原页。运行时代码和单元测试共用这里的判定，避免各处各自比较 pageId
 * 后出现“预览收一页、实际收全桌面”的不一致。
 */

#pragma once

#include "constants.h"

#include <string_view>

namespace snowdesktop::collect_scope_rules
{

/**
 * @brief 判断某个桌面项是否落在收集作用域内。
 * @param scopePageId 收集作用域页；为空表示不做页面限制（旧的全桌面收集）。
 * @param itemPageId 桌面项所在页。
 * @return 应收录返回 true。
 *
 * Dock 伪页不是桌面页，任何作用域下都不收集；空 pageId 表示图标尚未
 * 落位，只在没有页面作用域时按旧行为处理。
 */
inline bool MatchesScope(
    std::wstring_view scopePageId, std::wstring_view itemPageId)
{
    if (itemPageId == kDockPageId) return false;
    if (scopePageId.empty()) return true;
    if (itemPageId.empty()) return false;
    return itemPageId == scopePageId;
}

} // namespace snowdesktop::collect_scope_rules
