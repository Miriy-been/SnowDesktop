#include "zone_rules.h"

#include <iostream>

namespace
{
int failures = 0;

void Expect(bool condition, const char* message)
{
    if (condition)
        return;
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
}
}

int main()
{
    using namespace snowdesktop::zone_rules;

    // 材质与标题样式收敛到合法范围。
    Expect(NormalizeMaterial(-5) == 0, "material below range clamps to 0");
    Expect(NormalizeMaterial(99) == kMaterialCount - 1,
        "material above range clamps to last");
    Expect(NormalizeTitleStyle(-1) == 0, "title style below range clamps to 0");
    Expect(NormalizeTitleStyle(9) == kTitleStyleCount - 1,
        "title style above range clamps to last");

    // 跨度超过页面时收缩到整页，起点贴齐左上。
    {
        int column = 3;
        int row = 2;
        int spanColumns = 40;
        int spanRows = 30;
        ClampToPage(column, row, spanColumns, spanRows, 20, 8);
        Expect(spanColumns == 20 && spanRows == 8,
            "span clamps to page dimensions");
        Expect(column == 0 && row == 0,
            "start clamps to zero when span fills page");
    }

    // 起点越界时收缩到剩余空间。
    {
        int column = 19;
        int row = 7;
        int spanColumns = 4;
        int spanRows = 4;
        ClampToPage(column, row, spanColumns, spanRows, 20, 8);
        Expect(column == 16 && row == 4,
            "start clamps so span stays inside the page");
    }

    // 页面尺寸非法时退化为 1×1。
    {
        int column = 5;
        int row = 5;
        int spanColumns = 0;
        int spanRows = -3;
        ClampToPage(column, row, spanColumns, spanRows, 0, 0);
        Expect(spanColumns == 1 && spanRows == 1,
            "non-positive spans degrade to 1x1");
        Expect(column == 0 && row == 0, "degraded zone anchors at origin");
    }

    // 整体位移不改变跨度，并在边界停住。
    {
        int column = 18;
        int row = 1;
        int spanColumns = 4;
        int spanRows = 2;
        MoveBy(column, row, 10, 1, spanColumns, spanRows, 20, 8);
        Expect(column == 16, "move clamps column at page edge");
        Expect(row == 2, "move keeps row inside page");
        Expect(spanColumns == 4 && spanRows == 2, "move keeps span");
    }

    // 右下手柄缩放：最小 1×1，最大到页面边界。
    {
        int column = 10;
        int row = 2;
        int spanColumns = 2;
        int spanRows = 2;
        ResizeFromBottomRight(column, row, spanColumns, spanRows, -99, -99, 20, 8);
        Expect(spanColumns == 1 && spanRows == 1,
            "resize never goes below 1x1");
        Expect(column == 10 && row == 2, "resize keeps start on shrink");
        ResizeFromBottomRight(column, row, spanColumns, spanRows, 99, 99, 20, 8);
        Expect(column + spanColumns == 20 && row + spanRows == 8,
            "resize stops at page edge");
    }

    // 默认跨度不超过页面。
    {
        int spanColumns = 0;
        int spanRows = 0;
        DefaultSpanForPage(spanColumns, spanRows, 2, 1);
        Expect(spanColumns == 2 && spanRows == 1,
            "default span fits a tiny page");
        DefaultSpanForPage(spanColumns, spanRows, 20, 8);
        Expect(spanColumns == kDefaultSpanColumns &&
                spanRows == kDefaultSpanRows,
            "default span on a normal page");
    }

    // 格子包含判定使用左闭右开区间。
    Expect(ContainsCell(2, 3, 4, 2, 2, 3), "contains includes top-left cell");
    Expect(ContainsCell(2, 3, 4, 2, 5, 4), "contains includes bottom-right cell");
    Expect(!ContainsCell(2, 3, 4, 2, 6, 4), "contains excludes cell right of span");
    Expect(!ContainsCell(2, 3, 4, 2, 5, 5), "contains excludes cell below span");

    // 页面归属只接受非空且相等的页面 ID。
    Expect(BelongsToPage(L"page-1", L"page-1"), "same page id belongs");
    Expect(!BelongsToPage(L"page-1", L"page-2"), "different page id does not belong");
    Expect(!BelongsToPage(L"", L""), "empty page id never belongs");

    if (failures != 0)
    {
        std::cerr << failures << " zone rule check(s) failed\n";
        return 1;
    }
    std::cout << "zone_rules: all checks passed\n";
    return 0;
}
