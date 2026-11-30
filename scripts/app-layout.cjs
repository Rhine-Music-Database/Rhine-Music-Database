// 构建、测试和分发共用的桌面应用布局。
const layouts = {
    darwin: {
        app: 'output/RHINE MUSIC DATABASE.app',
        resourceDirectory: 'Contents/Resources',
        executable: 'Contents/MacOS/RhineMusicDatabase',
    },
    linux: {
        app: 'output/RhineMusicDatabase.AppDir',
        resourceDirectory: 'usr/bin/resources',
        executable: 'usr/bin/RhineMusicDatabase',
    },
};
const layout = layouts[process.platform];
if (!layout) {
    throw new Error('Supported platforms: macOS and Linux');
}
module.exports = layout;
