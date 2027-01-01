// WebView2 使用独立的双向消息通道。登录页没有注册此通道，消息不经过 opener。
export function connectWebView2(channel) {
    let deferred;
    channel.addEventListener('message', async ({ data }) => {
        if (data?.v !== 1) return;
        if (data.event === 'renewDeferred') {
            deferred?.(false);
            deferred = undefined;
        } else if (data.event === 'popupClosed') {
            window.rhineMusic.popupClosed();
        } else if (data.event === 'cancel') {
            window.rhineMusic.cancel();
        } else if (Number.isSafeInteger(data.id) && Array.isArray(data.args)) {
            const result = await window.rhineMusic.execute(data);
            channel.postMessage({ v: 1, event: 'reply', id: data.id, result });
        }
    });
    return (message) => {
        if (message.event === 'renew') {
            // 接受续期会直接重载当前页面。只有宿主仍有在途指令时需要重新安排计时器。
            return new Promise((resolve) => {
                deferred = resolve;
                channel.postMessage({ v: 1, ...message });
            });
        }
        channel.postMessage({ v: 1, ...message });
    };
}
