// 构建、测试和分发共用的 Linux 桌面应用布局。
const layouts = {
    linux: {
        app: 'output/RhineMusicDatabase.AppDir',
        resourceDirectory: 'usr/bin/resources',
        executable: 'usr/bin/RhineMusicDatabase',
    },
};
const layout = layouts[process.platform];
if (!layout) {
    throw new Error('Supported platform: Linux');
}
module.exports = layout;
