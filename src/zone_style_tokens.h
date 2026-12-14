/**
 * @file zone_style_tokens.h
 * @brief 分区的设计令牌（材质与标题尺寸）及其外部文件热重载。
 *
 * 目的：调分区观感时不需要重新编译。令牌集中在一个可编辑的 JSON 中，
 * 程序在启动时读取一次，并在文件变化后重新读取并请求重绘。
 *
 * 边界：只有数值可热更。新增一种需要新绘制算法的材质仍然要改代码。
 */

#pragma once

#include <array>
#include <cstddef>
#include <string>

namespace snowdesktop::zone_style
{

/** 一种分区材质的完整视觉参数（全部为显示像素/0-1 比例）。 */
struct MaterialToken
{
    /** 面板底色（RGB，0-1）。 */
    float tintR = 0.92f;
    float tintG = 0.94f;
    float tintB = 0.96f;
    /** 底色不透明度（0-1）；越接近 0 越透明。 */
    float tintAlpha = 0.18f;
    /** 面板纵向渐变的末端额外不透明度（0-1）。 */
    float gradientEndAlpha = 0.0f;
    /** 原生背景模糊半径（像素）。 */
    float blurRadius = 28.0f;
    /** 圆角（CU）。 */
    float cornerRadius = 16.0f;
    /** 描边不透明度（0-1）。 */
    float borderAlpha = 0.18f;
    /** 内顶部 1px 高光强度（0-1）。 */
    float innerHighlight = 0.45f;
    /** 外阴影不透明度（0-1）；0 表示不画阴影。 */
    float shadowAlpha = 0.22f;
    /** 外阴影模糊σ（像素）。 */
    float shadowBlur = 18.0f;
    /** 外阴影向下偏移（像素）。 */
    float shadowOffsetY = 4.0f;
    /** 是否请求原生亚克力噪点。 */
    bool acrylicNoise = false;
    /** 内容主题：0 深色文字，1 浅色文字。 */
    int contentTheme = 0;
};

/** 标题胶囊的尺寸令牌。 */
struct TitleToken
{
    /** 胶囊高度（CU）。 */
    float height = 26.0f;
    /** 左右内边距（CU）。 */
    float paddingX = 11.0f;
    /** 字号（CU）。 */
    float fontSize = 13.0f;
    /** 胶囊底色不透明度（0-1）。 */
    float backgroundAlpha = 1.0f;
    /** 胶囊圆角相对自身高度的比例（0-0.5）。 */
    float cornerRatio = 0.5f;
    /** 标题与面板上边缘的距离（CU）。0 表示紧贴面板上边缘。 */
    float offsetY = 0.0f;
    /** 标题胶囊相对面板左边缘的额外水平偏移（CU）。 */
    float offsetX = 0.0f;
    /**
     * 标题胶囊相对面板上边缘的贴靠方式：
     * 0 面板内部（旧行为），1 完全在面板上方，2 跨骑面板上边缘（默认）。
     */
    int placement = 2;
    /** 标题图标字号（CU）；0 表示不显示图标。 */
    float glyphSize = 15.0f;
    /** 图标与文字之间的间距（CU）。 */
    float glyphGap = 6.0f;
    /** 标题文字的不透明度（0-1）。 */
    float textAlpha = 0.95f;
    /**
     * 标题胶囊下沿与分区内图标之间的最小留白（CU）。
     *
     * 分区内的图标按这个留白让位，避免图标顶到标题上：胶囊跨骑面板上
     * 边缘时有一半压在面板里，没有留白就会压住第一排图标。
     */
    float contentGap = 8.0f;
};

/**
 * @brief 一套分区配色。
 *
 * 配色只决定颜色身份：面板底色、标题胶囊底色、边框与图标底色各自独立，
 * 这样同一材质下不同分区也能一眼区分。面板与胶囊都保持半透明，因此仍能
 * 透出壁纸，不会变成不透明的色块。
 */
struct AccentToken
{
    /** 面板底色（RGB，0-1）。 */
    float panelR = 0.96f;
    float panelG = 0.97f;
    float panelB = 0.99f;
    /** 面板底色不透明度（0-1）。 */
    float panelAlpha = 0.10f;
    /** 标题胶囊底色（RGB，0-1）。 */
    float pillR = 0.99f;
    float pillG = 0.93f;
    float pillB = 0.88f;
    /** 标题胶囊不透明度（0-1）。 */
    float pillAlpha = 1.0f;
    /** 标题文字颜色（RGB，0-1）。 */
    float textR = 0.24f;
    float textG = 0.18f;
    float textB = 0.14f;
    /** 边框颜色（RGB，0-1）与不透明度。 */
    float borderR = 1.0f;
    float borderG = 1.0f;
    float borderB = 1.0f;
    float borderAlpha = 0.30f;
};

/**
 * @brief 面板不透明度的全局设置。
 *
 * `opacity` 是倍数系数，作用在 accents[] 每套配色自带的 panelAlpha 上：
 * 配色决定「这套色有多实」，本系数决定「整体再压多少」。按分区的显式
 * 不透明度（DesktopZone::panelOpacity > 0）优先于两者。
 */
struct PanelToken
{
    /** 全局不透明度系数（0-2）；1 表示完全采用配色自带的值。 */
    float opacity = 1.0f;
};

/** 面板相对网格跨度矩形的内缩（CU）。 */
inline constexpr float kPanelInsetCu = 3.0f;
/** 右下手柄命中边长（CU）。 */
inline constexpr float kResizeHandleCu = 24.0f;

/** 令牌数组长度：索引 0 占位，1..4 为四种材质。 */
inline constexpr std::size_t kMaterialCount = 5;
/** 可选材质数量（1..4），与 zone_rules::kMaterialCount 一致。 */
inline constexpr std::size_t kOverrideMaterialCount = kMaterialCount - 1;
/** 调色板长度：索引 0 为默认配色，1..6 为可区分的六套配色。 */
inline constexpr std::size_t kAccentCount = 7;

/**
 * @brief 全部令牌。
 *
 * 索引 0 未使用：材质编号从 1 开始（1 浅色磨砂、2 深色磨砂、3 纯色、
 * 4 亚克力），与 zone_rules::NormalizeMaterial 的取值范围一致。
 * accents 的索引 0 是默认配色，1..6 对应 zone_rules 的配色编号。
 */
struct Tokens
{
    std::array<MaterialToken, kMaterialCount> materials{};
    std::array<AccentToken, kAccentCount> accents{};
    TitleToken title{};
    PanelToken panel{};

    Tokens();
};

/** @brief 返回当前生效的令牌（从未加载过时返回内置默认值）。 */
const Tokens& Current();

/** @brief 令牌文件路径；由宿主在启动时通过 ConfigurePath 注入。 */
std::wstring GetTokensPath();

/**
 * @brief 注入令牌文件路径（宿主用数据目录拼出绝对路径）。
 *
 * 令牌模块本身不依赖 data_paths，这样它可以被单元测试直接链接。
 */
void ConfigurePath(const std::wstring& path);

/**
 * @brief 从磁盘读取令牌。
 * @param path      令牌文件路径。
 * @param out       解析结果；失败时保持原值不变。
 * @param error     可选错误说明。
 * @return 文件存在且解析成功返回 true。缺字段沿用内置默认值。
 */
bool Load(const std::wstring& path, Tokens& out, std::string* error = nullptr);

/**
 * @brief 加载并替换进程内令牌；失败时保留上一份可用令牌。
 * @return 是否真的更新了令牌。
 */
bool Reload(const std::wstring& path, std::string* error = nullptr);

/**
 * @brief 首次使用时按默认路径加载一次。文件不存在则写入一份模板，
 *        方便用户直接编辑。
 */
void EnsureLoaded();

/** @brief 只在本进程内覆盖令牌（测试用，不访问磁盘）。 */
void ReplaceForTest(const Tokens& tokens);

/** @brief 生成带注释说明的默认令牌 JSON 文本。 */
std::string DefaultJson();

} // namespace snowdesktop::zone_style
