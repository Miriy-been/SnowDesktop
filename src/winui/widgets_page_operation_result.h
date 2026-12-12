#pragma once

#include <functional>
#include <string>

/**
 * @file widgets_page_operation_result.h
 * @brief 组件页操作结果值类型（无 WinRT 依赖）。
 *
 * 该类型被宿主（DesktopApp 的 Steam 订阅轮询状态）与 WinUI 组件页共用，
 * 因此单独放在不含 WinRT 头的文件里，避免宿主头文件被动引入 XAML 控件树。
 */

namespace snowdesktop::winui
{

struct WidgetsPageHostOperationResult
{
    bool succeeded = false;
    bool changed = false;
    std::wstring message;

    [[nodiscard]] static WidgetsPageHostOperationResult Success(
        bool changed = true, std::wstring message = {});
    [[nodiscard]] static WidgetsPageHostOperationResult Failure(
        std::wstring message);
};

/** 异步完成回调签名；宿主用它登记待完成的 Steam 订阅操作。 */
using WidgetsPageAsyncCompletion =
    std::function<void(WidgetsPageHostOperationResult result)>;

} // namespace snowdesktop::winui
