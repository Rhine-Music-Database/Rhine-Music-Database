#pragma once

/** 详情页背景架体是否跳过。纯函数，场景帧生成与回归测试共用。
 *
 *  #194 评审：旧判定挂在「模式 + 歌曲面板」这类排版前置信号上，进入歌曲页头几帧架体就被整批隐藏
 *  （唱片还没抽出来）；暂停中放大窗口时又会在镜头插值期间立刻恢复。这里只看实际抽取进度
 * detail（detail<=0.02 视为资料库/回位完成，照画；离开即隐藏）与镜头是否已适配当前视口。 */
bool songPageRackHidden(bool portrait, bool viewer, double aspect, double detail, bool cameraSettled,
                        bool previouslyHidden);
