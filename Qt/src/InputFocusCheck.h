#pragma once

class Engine;
class QQuickWindow;

// 真实 QML 的键入焦点回归：搜索页关闭后焦点必须回到 inputLayer，Space 才能到达播放控制。
// 只在 --check-input-focus 测试入口调用；返回进程退出码。
int runInputFocusCheck(Engine &engine, QQuickWindow *window);
