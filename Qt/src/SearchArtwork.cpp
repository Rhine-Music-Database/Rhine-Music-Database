#include "SearchArtwork.h"
#include <QPainter>
#include <algorithm>
#include <array>
#include <mutex>

namespace {
constexpr int SheetSize = 24;
struct Sheet {
    const char *path;
    int edges[7];
};
constexpr Sheet sheets[] = {
    {":/hud/search-genres.png", {0, 199, 398, 584, 759, 927, 1086}},
    {":/hud/search-genres-extra.png", {0, 193, 386, 579, 761, 930, 1086}},
    {":/hud/search-scenes.png", {0, 199, 398, 584, 760, 929, 1086}},
    {":/hud/search-podcasts.png", {0, 180, 362, 543, 724, 905, 1086}},
};
constexpr int PhotoCount = SheetSize * std::size(sheets);

// 图集顺序为从左至右、从上到下。精确匹配优先，其次选最长的别名。
int preferredPhoto(const QString &name) {
    static const QStringList aliases[] = {
        {"电子", "电音", "electronic", "dj"},
        {"流行", "pop", "国际流行"},
        {"热门", "热歌", "榜单", "全部"},
        {"摇滚", "rock"},
        {"灵魂", "soul"},
        {"说唱", "嘻哈", "rap", "hip-hop", "hip hop"},
        {"乡村", "country"},
        {"r&b", "rnb", "节奏布鲁斯", "r&b/soul", "r&b/灵魂乐"},
        {"爵士", "jazz"},
        {"古典", "classical", "交响", "提琴"},
        {"acg", "动画", "动漫", "anime"},
        {"黑胶", "混音", "remix", "唱片", "经典"},
        {"华语", "国语", "粤语", "c-pop", "mandopop", "cantopop"},
        {"独立", "另类", "indie", "alternative", "欧美"},
        {"自然", "治愈"},
        {"睡", "夜", "冥想", "sleep"},
        {"运动", "跑步", "健身"},
        {"驾驶", "车载", "开车", "驾车"},
        {"学习", "阅读", "专注"},
        {"海", "夏", "清晨"},
        {"播客", "电台", "广播", "翻唱", "原唱"},
        {"年代", "怀旧", "复古"},
        {"演出", "现场", "派对", "演唱会", "live", "硬摇滚", "hard rock", "综艺"},
        {"钢琴", "纯音乐", "演奏", "福音歌曲"},
        {"音乐", "music", "耳机"},
        {"节庆", "节日", "圣诞", "holiday", "christmas"},
        {"k-pop", "韩语", "korean"},
        {"儿童", "亲子", "kids", "children"},
        {"金属", "metal"},
        {"蓝调", "blues"},
        {"唱作", "创作歌手", "songwriter", "民谣", "folk"},
        {"鼓", "打击乐", "drums", "独立摇滚"},
        {"拉丁", "latin", "探戈"},
        {"雷鬼", "reggae"},
        {"朋克", "punk"},
        {"舞曲", "舞蹈", "dance", "disco"},
        {"日语", "j-pop", "japanese"},
        {"非洲", "african", "世界音乐", "world"},
        {"中国", "国风", "古风", "民乐", "华语传统", "chinese traditional"},
        {"印度", "indian", "bollywood", "器乐"},
        {"影视", "电影", "原声", "soundtrack"},
        {"歌剧", "opera", "音乐剧"},
        {"合唱", "福音", "gospel", "宗教"},
        {"铜管", "小号", "器乐爵士", "墨西哥地方"},
        {"新世纪", "太空", "new age", "ambient"},
        {"游戏", "game"},
        {"街头", "嘻哈音乐", "funk", "拉丁都市", "80后"},
        {"合成器", "电子舞曲", "techno", "house"},
        {"音乐节", "另类和南美摇滚"},
        {"吉他", "americana"},
        {"下午茶", "咖啡"},
        {"浪漫"},
        {"工作"},
        {"校园"},
        {"午休", "起床"},
        {"伤感"},
        {"70后"},
        {"地铁"},
        {"放松"},
        {"孤独"},
        {"90后"},
        {"感动"},
        {"网络歌曲"},
        {"旅行"},
        {"兴奋"},
        {"ktv", "卡拉OK"},
        {"快乐"},
        {"散步"},
        {"民族"},
        {"酒吧"},
        {"安静"},
        {"英伦"},
        {"思念"},
        {"清新"},
        {"轻音乐"},
        {"00后"},
        {"后摇", "post-rock"},
        {"bossa nova", "桑巴"},
        {"情感"},
        {"音乐播客"},
        {"有声书"},
        {"脱口秀"},
        {"创作翻唱"},
        {"播客 · 电音"},
        {"知识"},
        {"二次元"},
        {"明星专区"},
        {"生活"},
        {"播客 · 亲子"},
        {"资讯"},
        {"广播剧"},
        {"故事"},
        {"人文历史"},
        {"娱乐"},
        {"相声曲艺"},
        {"文学出版"}};
    static_assert(std::size(aliases) == PhotoCount);
    qsizetype best = 0;
    int photo = -1;
    for (int i = 0; i < PhotoCount; ++i) {
        for (const auto &alias : aliases[i]) {
            if (alias.size() > best && name.contains(alias, Qt::CaseInsensitive)) {
                // 总分类只匹配同名项，避免抢占子分类的图片。
                if (name.size() != alias.size() && (alias == "音乐" || alias == "music" || alias == "播客")) {
                    continue;
                }
                if (name.size() == alias.size()) {
                    return i;
                }
                best = alias.size();
                photo = i;
            }
        }
    }
    return photo;
}

// 超出图集容量时绘制各自的唱片纹样，不循环使用前面的照片。
QImage sleeve(quint32 index) {
    QImage image(358, 202, QImage::Format_RGB32);
    const auto hue = int(index * 137u % 360);
    QLinearGradient gradient(0, 0, 358, 202);
    gradient.setColorAt(0, QColor::fromHsv(hue, 220, 210));
    gradient.setColorAt(1, QColor::fromHsv((hue + 48) % 360, 168, 255));
    QPainter painter(&image);
    painter.fillRect(image.rect(), gradient);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(244 + int(index * 23u % 51), 84 + int(index * 31u % 40));
    painter.rotate(index * 47u % 180);
    const double ratio = .38 + (index * 19u % 56) / 100.;
    for (int i = 0; i < 26; ++i) {
        const double radius = 13 + i * 5;
        painter.rotate(1. + (index % 9) * .7);
        painter.setPen(QPen(QColor(14, 8, 33, 196 - i * 4), 3.5));
        painter.drawEllipse(QPointF(), radius, radius * ratio);
    }
    return image;
}
}

QStringList SearchArtwork::keys(const QStringList &categories) {
    // 先为命中主题的分类占位，剩余分类再取未使用的图片。分配只在数据到达时执行。
    QStringList result;
    result.reserve(categories.size());
    std::array<bool, PhotoCount> used{};
    const auto key = [](int i) { return QStringLiteral("search-art:") + QString::number(i); };
    for (const auto &name : categories) {
        const int photo = preferredPhoto(name);
        if (photo >= 0 && !used[photo]) {
            used[photo] = true;
            result.append(key(photo));
        } else {
            result.append(QString());
        }
    }
    int next = 0;
    for (auto &art : result) {
        if (art.isEmpty()) {
            while (next < PhotoCount && used[next]) {
                ++next;
            }
            art = key(next++);
        }
    }
    return result;
}

// 原图为左侧留字的横幅。取偏右的主体，按 36 pt @3x 预缩放，文字在图外独立排版。
static QImage thumbnail(const QImage &source, int center) {
    const int side = std::min(source.width(), source.height());
    const int x = std::clamp(center - side / 2, 0, source.width() - side);
    auto image = source.copy(x, 0, side, side)
                     .scaled(108, 108, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                     .convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        auto *pixels = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int i = 0; i < image.width(); ++i) {
            const auto p = pixels[i];
            const auto tone = (54 * qRed(p) + 183 * qGreen(p) + 19 * qBlue(p)) >> 8;
            const auto tint = [tone](int c) { return (43 * c + 48 * tone + 9 * 128) / 100; };
            pixels[i] = qRgb(tint(qRed(p)), tint(qGreen(p)), tint(qBlue(p)));
        }
    }
    return image;
}

QImage SearchArtwork::render(int index) {
    if (index < 0) {
        return {};
    }
    if (index >= PhotoCount) {
        return thumbnail(sleeve(index - PhotoCount), 260);
    }
    // 按需解码并切分，每张图集只保留裁好的小图，缓存与绘制共享像素。
    static std::once_flag loaded[std::size(sheets)];
    static QImage covers[PhotoCount];
    const int sheet = index / SheetSize;
    std::call_once(loaded[sheet], [sheet] {
        const QImage image(QString::fromLatin1(sheets[sheet].path));
        if (image.isNull()) {
            return;
        }
        const auto &edges = sheets[sheet].edges;
        for (int i = 0; i < SheetSize; ++i) {
            const int row = i / 4;
            const int photo = sheet * SheetSize + i;
            const auto tile =
                image.copy(i % 4 * 362 + 2, edges[row] + 2, 358, edges[row + 1] - edges[row] - 4);
            const int center = photo == 12 || photo == 24 ? 248 : 212;
            covers[photo] = thumbnail(tile, center);
        }
    });
    return covers[index];
}

// 仅在 Host 图片缓存缺失时合成，复用音质页唱片，不开启额外的实时场景。
QImage SearchArtwork::charts(bool glass, bool dark) {
    QImage image(353 * 3, 114 * 3, QImage::Format_RGB32);
    QPainter p(&image);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.scale(3., 3.);
    QLinearGradient background(0, 0, 353, 114);
    background.setColorAt(0, glass ? QColor("#1c2a40") : dark ? QColor("#202e27") : QColor("#e5e7da"));
    background.setColorAt(1, glass ? QColor("#354962") : dark ? QColor("#36473e") : QColor("#d9dccc"));
    p.fillRect(QRectF(0, 0, 353, 114), background);
    p.translate(299, 64);
    p.rotate(-17);
    p.shear(-.14, 0);
    QLinearGradient edge(-125, -64, -60, 77);
    edge.setColorAt(0, glass ? QColor("#b8d0e7") : QColor("#e4e6d9"));
    edge.setColorAt(1, glass ? QColor("#4b617b") : QColor("#819389"));
    for (int i = 0; i < 6; ++i) {
        const QRectF box(-125 + i * 12, -64 + i * 2, 121, 141);
        p.setOpacity(.16 + .15 * i);
        p.setBrush(edge);
        p.setPen(QPen(QColor(255, 255, 255, 175), .7));
        p.drawRoundedRect(box, 3., 3.);
        p.fillRect(box.left() + 4, box.top() + 2, 2, 140, QColor(44, 52, 61, 55));
    }
    p.setOpacity(1.);
    p.translate(4, -1);
    p.drawImage(QRectF(-94, -94, 188, 188), QImage(QStringLiteral(":/hud/quality-disc.png")));
    p.setPen(Qt::NoPen);
    p.setBrush(glass ? QColor(49, 99, 163, 65) : QColor(42, 70, 52, 45));
    p.drawEllipse(QPointF(), 87, 87);
    p.setBrush(QColor("#131b20"));
    p.drawEllipse(QPointF(), 31, 31);
    p.setBrush(glass ? QColor("#9acbff") : QColor("#deb367"));
    p.drawEllipse(QPointF(), 24, 24);
    p.setBrush(QColor(255, 255, 255, 70));
    p.drawChord(QRectF(-24, -24, 48, 48), 20 * 16, 140 * 16);
    p.setPen(QPen(QColor(20, 30, 40, 80), .6));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(), 17, 17);
    p.setPen(QPen(QColor("#132028"), 1.7));
    p.setBrush(QColor("#eef0e5"));
    p.drawEllipse(QPointF(), 3, 3);
    return image;
}
