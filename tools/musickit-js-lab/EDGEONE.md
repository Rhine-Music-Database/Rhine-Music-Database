# EdgeOne 上的 MusicKit 签发服务

## 生产环境部署与复验

1. 在原 EdgeOne Pages / Makers 项目为 `musickit.mikequ.top` 开启[强制 HTTPS 访问](https://makers.edgeone.link/document/configuring-an-https-certificate)。如已开启，保持现有设置。等 `node tools/musickit-js-lab/check-ingress.mjs` 确认 HTTP 入口已重定向。只配证书或 HSTS 不满足此条件。
2. 在原生产环境选择[直接上传](https://cloud.tencent.com/document/product/1552/127371)，只上传 `output/music-lab/Rhine-MusicKit-EdgeOne-Node-v6.zip`。按完整版本替换，根目录只有 `index.html` 和 `cloud-functions/api/musickit/token.js`。不要混入旧的 `edge-functions`、旧的单文件脚本、应用包或任何密钥文件。
3. 保留原域名、HTTPS 和下面四个变量。之前已经配置正确时无需重新粘贴私钥。部署记录应显示一条 [Node.js 云函数路由](https://cloud.tencent.com/document/product/1552/127419) `/api/musickit/token`。如有独立规则拦截该路径，先核对其归属，避免旧的边缘函数继续接管。
4. 先检查下方的版本和状态码，再从 [Rhine Music Lab](README.md) 连接。首页只能证明静态文件可用。

## 生产环境的四个变量

在项目[应用环境](https://cloud.tencent.com/document/product/1552/127392)中配置，仅授权必要的服务和管理员访问。变量改动后重新部署。云函数通过 `context.env` 读取，前端不使用这些变量。

| 名称 | 值 |
| --- | --- |
| `MUSICKIT_TEAM_ID` | Apple Developer 团队 ID，10 位大写字母和数字 |
| `MUSICKIT_KEY_ID` | 与 Media Services 私钥对应的 Key ID，10 位大写字母和数字 |
| `MUSICKIT_PRIVATE_KEY` | .p8 文件去掉首尾标记和全部空白后的单行 Base64 正文，保留正文中的 `+`、`/`、`=`。不加引号，无需再次编码 |
| `MUSICKIT_WEB_ORIGIN` | `http://127.0.0.1:18769`，末尾没有斜杠。这里填 Mac 播放器页面的来源，签发服务本身走 HTTPS |

**私钥仅供签发服务使用。** 严格控制环境变量的查看和导出权限，关闭路由缓存、请求体和响应体日志。若项目无法限制密钥读取权限，先解决凭据保管问题再开放服务。联调期建议按来源 IP 限流或限制访问。浏览器会检查跨域规则，其他客户端仍能构造同样的 Origin。公开发行前需独立的正式页面来源、访问控制与密钥轮换策略。

## 协议和路由

v3 线上从公网 HTTPS 发起的 OPTIONS 和 POST 均被 Node 入口以 `https_required` 拒绝。签发代码此时还未读取私钥。一般回源场景的 `X-Forwarded-Proto` 和内部 URL 不能可靠证明这个 Makers 云函数的访客协议。

从 v4 起，域名入口处理强制 HTTPS。打包前从公网对同一路径检查 HTTP OPTIONS 和空 POST，两者均不得传入 Origin、令牌、凭据或跟随跳转。只接受跳转到同一 HTTPS 接口的 301、302、307 或 308。部署后保持强制 HTTPS 开启，修改域名、证书、路由规则或迁移项目时重新检查。若入口失去强制跳转，应立即暂停该路由。

v4 在生产域名上实际返回 `host_mismatch`。这表明函数拿到的 Host 或 URL 主机与访客使用的域名不匹配。v6 延续 v5 的[云函数文件路由](https://cloud.tencent.com/document/product/1552/127419)和无查询参数的精确路径，验证页面 Origin、请求方法和空请求。签发不依赖内部 Host、协议、转发头或请求 ID。客户端仍固定访问正式 HTTPS 地址，不跟随跳转。

**域名限制需在 EdgeOne 入口设置。** v6 的 Node 代码无法区分经网关转发的不同域名。检查生产项目的其他绑定、默认域名和预览环境，限制不使用的入口，避免向预览环境提供生产私钥。打包时的公网检查只覆盖正式域名，不能证明所有别名都受到同样限制。

## 保持不变的调用约定

- 从上述页面来源向 `https://musickit.mikequ.top/api/musickit/token` 发空 POST，禁用凭据、重定向和缓存。只在允许的 Origin 返回跨域许可，允许的 OPTIONS 预检返回 204。
- 返回 `{developerToken, expiresAt}`，其中 `expiresAt` 是 Unix 秒。使用 Node.js 内置 `node:crypto` 生成 [Apple 所需的 ES256 签名](https://developer.apple.com/documentation/applemusicapi/generating-developer-tokens)，绑定配置中的单个来源。新版客户端发送 `Accept: application/vnd.rhine.musickit.v6+json, application/json` 时有效期为 72 小时。其他客户端仍取一小时令牌，服务端不接受自定义时长。新版社区版会在同一 WebKit 档案中复用有效令牌，过期前五分钟进入换新窗口。
- 只签 Developer Token。Apple 账号、密码、验证码、Music User Token 和个人资料库由客户端与 Apple 交互。开发者令牌刷新不会调用 `unauthorize()`。Android 需另行处理原生客户端鉴权和用户令牌，保留这里的 Web 来源限制。参考 [Apple 用户认证](https://developer.apple.com/documentation/applemusicapi/user-authentication-for-musickit)。

## 发布后检查

**已登录时也能运行**　从仓库根目录执行下面的[线上检查脚本](check-signer.mjs)。它不会启动 Mac 应用、占用回环端口、读取本机密钥或使用账号。检查 HTTP 跳转、HTTPS 预检、版本、跨域与缓存策略，然后连续签发两枚开发者令牌，分别用 Apple `/v1/test` 验证并比较有效期。令牌只在内存中使用，失败时只报告出错阶段。该命令需要联网，未加入默认离线测试。

```sh
node tools/musickit-js-lab/check-signer.mjs
```

**只查看响应头**　如需定位故障，执行以下 HTTPS 检查，丢弃含令牌的响应体。

```sh
curl -sS -o /dev/null -D - -X POST \
    -H 'Origin: http://127.0.0.1:18769' \
    'https://musickit.mikequ.top/api/musickit/token' \
    | grep -Ei '^(HTTP/|x-rhine-signer:|access-control-allow-origin:|cache-control:)'
```

预期 HTTP 200、`X-Rhine-Signer: node-v6`、准确的跨域来源和 `no-store`。若已在 Mac 验证窗口中登录，请先保留窗口与临时会话。确认线上签发成功后再点 **更新开发者令牌**，确认显示新的过期时间且无需再次点击登录。登录验证副本还会查询 `/v1/me/storefront`，只有返回有效商店资源才算用户接口成功。不要使用 ⌘R，它会销毁临时会话。仅当端口空闲时执行下列命令验证官方 SDK 和 Apple 公开地区 API。

```sh
"output/music-lab/Rhine Music Lab.app/Contents/MacOS/RhineMusicLab" --probe-edge
```

| 现象 | 检查项 |
| --- | --- |
| 缺少 `node-v6` | 生产域名绑定、部署版本、路由是否由旧函数或其他规则接管 |
| 400、403、404、405 | 分别检查空请求和凭据头、Origin 与站点访问策略、部署路径、请求方法。直接用地址栏打开接口不会签发令牌 |
| `EDGE_NETWORK` | 域名解析、TLS、网络和 CORS。来源配置错误时浏览器可能拦截具体报错 |
| 404 / `host_mismatch`、`untrusted_proxy` 或 `https_required` | 旧版本仍在处理请求，核对版本标记和生产环境路由 |
| 404 / `route_mismatch`、`query_not_allowed` | 分别对应 `EDGE_ROUTE`、`EDGE_QUERY`。检查请求路径与重写、附加查询参数 |
| 503 / `configuration` | 四项变量是否在当前生产部署生效，ID 和 Origin 是否准确 |
| 503 / `key_import` | 私钥正文完整性、PKCS#8 编码和 P-256 类型。勿将私钥或令牌发到聊天或日志里 |
| 503 / `signing_unavailable` | 检查版本标记和云函数运行环境。旧版用这个错误涵盖了密钥导入等多个阶段 |
| `edge=yes`、`configured=yes`、`appleApi=yes` | 取得令牌、初始化 SDK、查询 Apple 公开地区均已完成。账号授权、资料库和整曲播放仍需单独验证 |

## 本机打包

在仓库根目录使用 Node.js 20 或更高版本及系统 `zip`，无第三方依赖。测试生成临时密钥，构建只打包上述两个文件，联网核对公网入口，不读取私钥。

```sh
node --test tools/musickit-js-lab/tests/*.test.mjs
node tools/musickit-js-lab/check-ingress.mjs
node tools/musickit-js-lab/build-edgeone.mjs
unzip -l output/music-lab/Rhine-MusicKit-EdgeOne-Node-v6.zip
```

[云函数源文件](edgeone/cloud-functions/api/musickit/token.js)与[本地签发命令](token.mjs)共享签名实现。Mac 应用只含客户端资源。
