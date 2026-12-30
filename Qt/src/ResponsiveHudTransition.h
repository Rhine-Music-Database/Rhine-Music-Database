#pragma once
#include "HudGlassSurface.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QVector>
#include <algorithm>
#include <cmath>

/** 保存已显示页面的绘制快照；歌词用整页位移，歌曲取出跟随场景进度，一级页切换只淡换内容。 */
class ResponsiveHudTransition {
  public:
    enum class ScenePage { Other, Archive, Song, Collection };
    struct TransitionComposition {
        bool active = false;
        QJsonArray outgoingCommands;
        QJsonArray incomingCommands;
        double outgoingOpacity = 0.;
        double outgoingOffsetY = 0.;
        double incomingOpacity = 1.;
        double incomingOffsetY = 0.;
        double outgoingOffsetX = 0.;
        double incomingOffsetX = 0.;
    };
    const TransitionComposition &composition() const {
        return m_composition;
    }

    void drag(double distance) {
        m_drag = std::max(0., distance);
        m_returning = false;
    }
    bool release() {
        m_returning = true;
        return m_drag >= 90;
    }
    bool active(double time) const {
        return time < m_start + duration() || m_sceneRunning || (m_returning && m_drag > .5);
    }
    double songPanelOpacity() const {
        return m_lastSongPanelOpacity;
    }
    bool retainingSongPanel() const {
        return m_sceneRunning && !m_enteringScene && m_lastSongPanelOpacity > .001;
    }
    bool needsBackground(const QString &key) const {
        // 音质页使用短距离淡入淡出，铺设不透明纸色底会导致进入或退出瞬间闪白/闪色。
        if (key.startsWith("quality:") || m_key.startsWith("quality:")) {
            return false;
        }
        return isFullPage(key) || isFullPage(m_key);
    }
    void apply(QJsonArray &commands, QJsonArray &hits, QString key, double time, double height, bool reduced,
               ScenePage scenePage = ScenePage::Other, double sceneProgress = 0,
               const QJsonArray &background = {}, QVector<HudGlassSurface> *glassSurfaces = nullptr) {
        m_composition = {};
        const auto transformGlass = [](QVector<HudGlassSurface> &surfaces, double opacity, double offset = 0.,
                                       bool departing = false) {
            for (auto &surface : surfaces) {
                surface.opacity *= opacity;
                surface.offsetY += offset;
                surface.acceptsInput = false;
                surface.departing = departing;
            }
        };
        const auto slideGlass = [&](QVector<HudGlassSurface> &surfaces, double opacity, double x,
                                    bool departing = false) {
            transformGlass(surfaces, opacity, 0., departing);
            for (auto &surface : surfaces) {
                surface.fadeAsGroup = true;
                surface.offsetX += x;
            }
        };
        if (reduced) {
            if (key != m_key || m_returning) {
                m_drag = 0;
            }
            m_key = key;
            m_scenePage = scenePage;
            m_last = commands;
            if (glassSurfaces) {
                m_lastGlass = *glassSurfaces;
            } else {
                m_lastGlass.clear();
            }
            m_start = -1;
            m_sceneRunning = false;
            m_followScene = false;
            m_lastSongPanelOpacity = scenePage == ScenePage::Song ? 1. : 0.;
            m_old = {};
            m_oldGlass.clear();
            if (m_drag > 0) {
                QJsonArray moved;
                if (!background.isEmpty()) {
                    moved.append(background);
                }
                moved.append(QJsonArray{"save"});
                moved.append(QJsonArray{"translate", 0, m_drag});
                for (const auto &command : commands) {
                    moved.append(command);
                }
                moved.append(QJsonArray{"restore"});
                commands = moved;
                hits = {};
                if (glassSurfaces) {
                    transformGlass(*glassSurfaces, 1., m_drag);
                }
            }
            return;
        }
        if (m_key.isEmpty()) {
            m_key = key;
            m_scenePage = scenePage;
            m_lastSongPanelOpacity = scenePage == ScenePage::Song ? 1. : 0.;
            m_last = commands;
            if (glassSurfaces) {
                m_lastGlass = *glassSurfaces;
            }
            return;
        }
        if (key != m_key || scenePage != m_scenePage) {
            // 只有资料库与歌曲详情之间有可跟随的 3D 动画。歌手、专辑和歌单共用详情模式，
            // 但它们的竖屏场景会隐藏，不能以该模式下的镜头进度阻塞页面切换。
            m_enteringScene = m_scenePage == ScenePage::Archive && scenePage == ScenePage::Song;
            m_followScene = m_enteringScene || (m_scenePage == ScenePage::Song && scenePage == ScenePage::Archive);
            m_collectionFade = m_scenePage == ScenePage::Collection || scenePage == ScenePage::Collection;
            m_old = m_last;
            m_oldGlass = m_lastGlass;
            // 只给明确的父子页做水平过渡。设置页内部层级由设置布局自己处理。
            const auto childOf = [](const QString &parent, const QString &page) {
                if (parent == "mine") {
                    return page == "mine-detail" || page.startsWith("saved:") ||
                           page.startsWith("settings:") || page.startsWith("playlist-form:");
                }
                if (parent.startsWith("settings:")) {
                    return page.startsWith("audio-cache:") || page.startsWith("plugins:");
                }
                return parent.startsWith("plugins:") &&
                       (page.startsWith("plugin-detail:") || page.startsWith("plugin-install:"));
            };
            // 同一标签内的换歌、检索分类和来源刷新只更新数据。
            const auto root = [](const QString &route) {
                if (route.startsWith(":archive")) {
                    return QStringLiteral("home");
                }
                if (route.startsWith("search:") || route.startsWith("discover:") || route == "mine") {
                    return route.section(':', 0, 0);
                }
                return QString{};
            };
            const auto fromTab = root(m_key);
            const auto toTab = root(key);
            m_tabFade = !fromTab.isEmpty() && !toTab.isEmpty() && fromTab != toTab;
            const bool returning = childOf(key, m_key);
            m_back = returning || (!toTab.isEmpty() && fromTab.isEmpty()) ||
                     (isFullPage(m_key) && !isFullPage(key));
            // 从迷你播放条进入/返回时没有可跟随的资料库唱片镜头，复用二级页过渡。
            m_navigationSlide = returning || childOf(m_key, key) ||
                                (!m_followScene && ((!fromTab.isEmpty() && scenePage == ScenePage::Song) ||
                                                    (!toTab.isEmpty() && m_scenePage == ScenePage::Song)));
            m_fromPage = isFullPage(m_key);
            m_toPage = isFullPage(key);
            m_drag = 0;
            m_returning = false;
            m_key = key;
            m_scenePage = scenePage;
            m_start = time;
            // 页内数据变化不触发整页转场。
            if (!m_tabFade && !m_collectionFade && !m_navigationSlide && !m_followScene && !m_fromPage &&
                !m_toPage) {
                m_start = -1;
                m_old = {};
                m_oldGlass.clear();
                m_sceneRunning = false;
            }
        }
        m_last = commands;
        if (glassSurfaces) {
            m_lastGlass = *glassSurfaces;
        } else {
            m_lastGlass.clear();
        }
        if (m_returning) {
            m_drag *= std::exp(-std::max(0., time - m_lastTime) * 16);
            if (m_drag < .5) {
                m_drag = 0;
            }
        }
        m_lastTime = time;
        double progress = std::clamp((time - m_start) / duration(), 0., 1.);
        if (m_followScene) {
            progress = std::clamp(m_enteringScene ? sceneProgress : 1 - sceneProgress, 0., 1.);
            if (progress > .995) {
                progress = 1;
                m_followScene = false;
            }
        }
        m_sceneRunning = m_followScene && progress < 1;
        if (m_sceneRunning) {
            m_lastSongPanelOpacity =
                m_enteringScene ? std::clamp(progress, 0., 1.) : std::clamp(1. - progress, 0., 1.);
        } else {
            m_lastSongPanelOpacity = scenePage == ScenePage::Song ? 1. : 0.;
        }
        if (progress >= 1 && m_drag == 0) {
            // 稳态保留原数组的隐式共享，不逐条复制或添加无效变换。
            m_old = {};
            m_oldGlass.clear();
            return;
        }
        const double eased = 1 - std::pow(1 - progress, 3);
        QJsonArray result;
        // 整页切换和拖动时先铺固定纸色底，避免页面位移后露出下层 3D 场景。
        if (!background.isEmpty()) {
            result.append(background);
        }
        const auto layer = [&](const QJsonArray &content, double opacity, double offset, double x = 0.) {
            result.append(QJsonArray{"save"});
            result.append(QJsonArray{"alpha", opacity});
            result.append(QJsonArray{"translate", x, offset});
            for (const auto &command : content) {
                result.append(command);
            }
            result.append(QJsonArray{"restore"});
        };
        if (progress < 1 && (m_navigationSlide || m_tabFade)) {
            const double fade = progress * progress * (3. - 2. * progress);
            const double shift = m_tabFade ? 0. : (m_back ? -1. : 1.) * height * .045;
            layer(m_old, 1. - fade, 0., -shift * fade);
            layer(commands, fade, 0., shift * (1. - fade));
            m_composition = {true, m_old, commands,      1. - fade,          0.,
                             fade, 0.,    -shift * fade, shift * (1. - fade)};
            if (glassSurfaces) {
                // 两页共用的底栏只绘制一次。其余玻璃与各自页面共用透明度，不独立计时。
                auto outgoing = m_oldGlass;
                for (auto &surface : *glassSurfaces) {
                    surface.acceptsInput = m_tabFade && surface.tabBar.has_value();
                    const auto match = std::find_if(outgoing.begin(), outgoing.end(), [&](const auto &old) {
                        return old.bounds == surface.bounds && old.tabBar.has_value() == surface.tabBar.has_value();
                    });
                    if (match != outgoing.end()) {
                        outgoing.erase(match);
                    } else {
                        surface.fadeAsGroup = true;
                        surface.opacity *= m_composition.incomingOpacity;
                        surface.offsetX += m_composition.incomingOffsetX;
                    }
                }
                slideGlass(outgoing, m_composition.outgoingOpacity, m_composition.outgoingOffsetX, true);
                *glassSurfaces += outgoing;
            }
        } else if (progress < 1 && (m_fromPage || m_toPage)) {
            // 评论从右侧进入，返回时沿原路退出。
            const double shift = (m_back ? -1. : 1.) * height * .065;
            const double offset = shift * (1. - eased);
            // 纸色遮住下层唱片，出发页保留到目标页可见，避免切换时露出空白底色。
            if (!m_old.isEmpty()) {
                layer(m_old, 1. - eased, 0., -shift * eased);
            }
            layer(commands, eased, 0., offset);
            if (glassSurfaces) {
                // 原生玻璃单独渲染，同步保留两侧的控件，避免播放页圆钮切到评论播控时突变。
                slideGlass(*glassSurfaces, eased, offset);
                auto outgoing = m_oldGlass;
                slideGlass(outgoing, 1. - eased, -shift * eased, true);
                *glassSurfaces += outgoing;
            }
        } else if (progress < 1) {
            // 资料库与歌曲详情共用底部空间，先淡出旧页，再淡入新页，避免两套控件叠在一起。
            const bool sharedControls = m_followScene && glassSurfaces &&
                                        (!glassSurfaces->isEmpty() || !m_oldGlass.isEmpty());
            const double outgoingOpacity = sharedControls
                                               ? std::pow(std::max(0., 1. - 2. * progress), 3)
                                               : 1. - eased;
            const double incomingOpacity = sharedControls
                                               ? 1. - std::pow(std::min(1., 2. * (1. - progress)), 3)
                                               : eased;
            const double outgoingOffset = m_collectionFade ? 0. : -18. * (1. - outgoingOpacity);
            const double incomingOffset = m_collectionFade ? 0. : 24. * (1. - incomingOpacity);
            const double shift = m_collectionFade ? (m_back ? -1. : 1.) * height * .045 : 0.;
            layer(m_old, outgoingOpacity, outgoingOffset, -shift * eased);
            layer(commands, incomingOpacity, incomingOffset, shift * (1. - eased));
            if (background.isEmpty()) {
                m_composition = {true,
                                 m_old,
                                 commands,
                                 outgoingOpacity,
                                 outgoingOffset,
                                 incomingOpacity,
                                 incomingOffset,
                                 -shift * eased,
                                 shift * (1. - eased)};
            }
            if (glassSurfaces) {
                // 底栏固定在原位，透明度跟随所属列表的转场进度。
                if (sharedControls && progress < .5) {
                    // 播放页也有独立玻璃按钮。上下半程分别保留旧、新控件，避免系统底栏提前消失。
                    *glassSurfaces = m_oldGlass;
                    transformGlass(*glassSurfaces, outgoingOpacity, 0., true);
                } else if (!glassSurfaces->isEmpty()) {
                    const bool sharedTabs = m_collectionFade && std::any_of(
                        m_oldGlass.cbegin(), m_oldGlass.cend(), [](const auto &s) { return s.tabBar.has_value(); });
                    for (auto &surface : *glassSurfaces) {
                        // 资料库与歌单共用系统底栏，只切换页面按钮，不让底栏一起隐藏再显示。
                        if (!sharedTabs || !surface.tabBar) {
                            surface.opacity *= incomingOpacity;
                        }
                        if (surface.collectionControl) {
                            surface.offsetX += m_composition.incomingOffsetX;
                        } else if (sharedControls && !surface.tabBar) {
                            surface.offsetY += incomingOffset;
                        }
                        surface.acceptsInput = false;
                    }
                } else if (!m_oldGlass.isEmpty()) {
                    *glassSurfaces = m_oldGlass;
                    transformGlass(*glassSurfaces, outgoingOpacity, 0., true);
                }
            }
        } else {
            layer(commands, 1, m_drag);
            if (glassSurfaces && m_drag > 0.) {
                transformGlass(*glassSurfaces, 1., m_drag);
            }
            m_old = {};
            m_oldGlass.clear();
        }
        commands = result;
        // 过渡中的内容尚未抵达目标位置，禁止点中其最终位置的按钮。
        if (progress < 1 && m_tabFade && m_drag == 0.) {
            for (qsizetype i = hits.size(); i > 0; --i) {
                const auto action = hits.at(i - 1).toObject()["action"].toString();
                if (action != "home" && action != "discover" && action != "search" && action != "saved" &&
                    !action.startsWith("player:")) {
                    hits.removeAt(i - 1);
                }
            }
        } else if (progress < 1 || m_drag > 0) {
            hits = {};
        }
    }

  private:
    double duration() const {
        if (m_tabFade) {
            return .16;
        }
        return m_collectionFade || m_navigationSlide || m_toPage || m_fromPage ? .26 : .46;
    }
    bool m_tabFade = false;
    bool m_back = false;
    bool m_collectionFade = false;
    bool m_navigationSlide = false;
    static bool isFullPage(const QString &key) {
        return key == "comments" || key.startsWith("player:") || key.startsWith("quality:");
    }

    QString m_key;
    ScenePage m_scenePage = ScenePage::Other;
    QJsonArray m_last;
    QJsonArray m_old;
    QVector<HudGlassSurface> m_lastGlass;
    QVector<HudGlassSurface> m_oldGlass;
    TransitionComposition m_composition;
    double m_start = -1;
    double m_drag = 0;
    double m_lastTime = 0;
    double m_lastSongPanelOpacity = 0.;
    bool m_fromPage = false;
    bool m_toPage = false;
    bool m_returning = false;
    bool m_followScene = false;
    bool m_enteringScene = false;
    bool m_sceneRunning = false;
};
