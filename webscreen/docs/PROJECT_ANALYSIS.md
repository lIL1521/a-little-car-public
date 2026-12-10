# PROJECT_ANALYSIS — webscreen

> a-little-car 项目前端展示层（登录前首屏）分析文档
> 生成日期：2026-08-14

## 1. 项目信息

| 项 | 值 |
| --- | --- |
| 项目名 | webscreen（a-little-car 展示界面） |
| 定位 | 登录前的首屏展示（星系主题着陆页），后续接入登录/控制面板 |
| 包管理器 | pnpm v10 |
| 语言 | TypeScript ~6.0 |
| 框架 | React 19.2 + Vite 8.2 |
| 路由 | react-router-dom v7（`/` → StartPage，`/login` → LoginPage） |
| 3D | three 0.185.1（`THREE.Timer`，非弃用的 `Clock`） |
| 代码检查 | oxlint |

### 脚本（package.json）

| 命令 | 说明 |
| --- | --- |
| `pnpm dev` | 启动 Vite 开发服务器 |
| `pnpm build` | `tsc -b && vite build` |
| `pnpm lint` | oxlint 检查 |
| `pnpm preview` | 预览构建产物 |

### 主要依赖

- `react` / `react-dom` ^19.2.8
- `three` ^0.185.1 + `@types/three`
- `react-router-dom` ^7.18.2

## 2. 树状文件列表

```
webscreen/
├── AGENTS.md                        # 工作流与项目约定（四阶段）
├── README.md
├── index.html                       # 入口 HTML（引用 /src/main.tsx）
├── package.json                     # 依赖与脚本
├── pnpm-lock.yaml
├── tsconfig.json / tsconfig.app.json / tsconfig.node.json
├── vite.config.ts                   # Vite 配置（@vitejs/plugin-react）
├── .oxlintrc.json                   # oxlint 规则
├── .gitignore
├── public/
│   ├── favicon.svg
│   └── icons.svg
└── src/
    ├── main.tsx                     # 入口：BrowserRouter + Routes（/、/login、/panel）+ body 类切换
    ├── index.css                    # 全局样式（reset、body cursor:none、space-mode 切换）
    ├── assets/
    │   ├── fonts/                   # 本地字体（orbitron / source-sans-3）
    │   ├── hero.png
    │   ├── react.svg
    │   └── vite.svg
    ├── login/                       # ★ 登录页（滑动切换动画）
    │   ├── LoginPage.tsx            # 登录表单（用户名+密码，应用注册格式）
    │   ├── LoginPage.css            # 流式布局 + 整体左滑入场/右滑退场
    │   └── components/
    │       └── ParticleBackground.tsx/.css   # 粒子动画背景
    ├── start/                       # ★ 登录前展示界面（独立文件夹）
    │   ├── StartPage.tsx            # 首屏组合页
    │   ├── StartPage.css            # 首屏布局（bg-gradient）
    │   └── components/
    │       ├── GalaxyBackground.tsx/.css   # Three.js 星系背景（ShaderMaterial + 140000 点）
    │       ├── TechCursor.tsx/.css         # 自定义科技光标（全屏替换默认光标）
    │       ├── Header.tsx/.css             # 顶部 logo "a-little-car" + 登录按钮（跳转 /login）
    │       ├── HeroTitle.tsx/.css          # 主标题 MAESTROM / Explorateur Cosmique
    │       ├── SocialNav.tsx/.css          # GitHub 社交入口
    │       ├── BreathingLight.tsx/.css     # 呼吸光效
    │       └── FooterCredit.tsx/.css       # 页脚署名（Three.js credit）
    └── panel/                       # ★ 后台控制面板（MUI + ApexCharts / Nivo，Argon 模板）
        ├── App.jsx                  # 面板根组件（ThemeProvider + Navbar + Outlet）
        ├── main.jsx                 # 面板独立入口
        ├── Router.jsx               # 面板路由
        ├── theme.js                 # MUI 主题 tokens（dark/light 色板）
        ├── index.css
        ├── README.md                # 模板说明
        ├── assets/images/
        │   ├── logo.png
        │   └── avatar.png
        ├── components/
        │   ├── Header.jsx           # 页面标题栏
        │   ├── GeographyChart.jsx   # 世界地图 choropleth（@nivo/geo）
        │   ├── ProgressCircle.jsx   # 进度环
        │   ├── StatBox.jsx          # 指标卡片
        │   └── index.jsx
        ├── data/
        │   ├── fleetData.js         # 车队分区汇总（公司/井区，avgEngineLoad 等）
        │   ├── allGeneratorsData.js # 单台发电机组明细
        │   ├── availableMetrics.js  # 指标趋势配置
        │   ├── mockData.js          # 模板 mock（mockGeographyData 等）
        │   └── mockGeoFeatures.js   # 世界地图 GeoJSON
        └── scenes/
            ├── index.js             # 场景导出
            ├── dashboard/           # 仪表盘
            │   ├── index.jsx
            │   ├── avgEngineLoadsChart.jsx
            │   ├── avgEngineLoadsFleetFuelLevel.jsx
            │   ├── fleetFuelLevelChart.jsx
            │   ├── feetOverviewDataBox.jsx
            │   ├── generatorStatus.jsx
            │   └── metricTrendModal.jsx     # 指标历史趋势弹窗
            ├── geography/
            │   └── index.jsx
            └── layout/
                └── navbar/
                    └── index.jsx
```

## 3. 组件职责

| 组件 | 文件 | 职责 |
| --- | --- | --- |
| `StartPage` | `start/StartPage.tsx` | 组合首屏全部模块，路由 `/` 入口 |
| `LoginPage` | `login/LoginPage.tsx` | 登录表单（用户名+密码，注册格式）；整体界面左滑入场 / 点击返回首页右滑退场；顶部「返回首页」常显、底部 "powered by me" |
| `GalaxyBackground` | `start/components/GalaxyBackground.tsx` | Three.js 星系：140000 点、ShaderMaterial、FPS 自适应（运动速率 + 像素比分档）、`prefers-reduced-motion`；入场 5s 缓亮、WebGL 延迟到首帧后初始化 |
| `TechCursor` | `start/components/TechCursor.tsx` | 自定义光标（外环/拖尾/中心点），全屏替换默认光标，hover 交互元素放大 |
| `Header` | `start/components/Header.tsx` | 左上 logo + 登录按钮（`handleLogin` 跳转 `/login`） |
| `HeroTitle` | `start/components/HeroTitle.tsx` | 主标题 MAESTROM / Explorateur Cosmique |
| `SocialNav` | `start/components/SocialNav.tsx` | 仅 GitHub 入口 |
| `BreathingLight` | `start/components/BreathingLight.tsx` | 背景呼吸光效（CSS 动画） |
| `FooterCredit` | `start/components/FooterCredit.tsx` | 页脚 "powered by Three.js" |

## 4. 关键实现要点

- **路由骨架**：`main.tsx` 已建立 `BrowserRouter`，`/` → `StartPage`、`/login` → `LoginPage`；控制面板后续在 `Routes` 中追加。
- **登录页动画**：`LoginPage` 进入时整体界面左滑入场（0.75s）、「返回首页」延迟 0.8s 从左侧右滑入；点击「返回首页」先整体右滑退场（0.7s）再 `navigate('/')`。
- **星系入场防卡顿**：粒子 `uFade` 入场 5s 缓亮（绝对时钟，帧率无关）；WebGL 初始化延迟到首帧绘制完成后执行，避免刷新时主线程被阻塞。
- **性能自适应**：`GalaxyBackground` 按实测 FPS 每秒调整——帧率不足时放慢运动速率并下调渲染像素比（`[2x, 1.5x, 1x]`），恢复后回升；尊重 `prefers-reduced-motion`。
- **光标方案**：全局 `cursor: none`，`TechCursor` 全屏显示自定义光标（canvas 不再强制默认光标）。
- **three 版本坑**：r183+ 使用 `THREE.Timer`（`update()`/`getDelta()`/`dispose()`）替代已弃用的 `THREE.Clock`。

## 5. 后续规划（未实现）

- 首屏大 chunk 警告（three 打包 >500KB），后续可按需 `dynamic import()` 拆分
