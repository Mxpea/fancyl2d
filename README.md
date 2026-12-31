# FancyL2D

![banner](./web/FancyL2D_banner.png)

<p align="center">
  <a href="https://www.curseforge.com/minecraft/mc-mods/fancylive2d">
    <img alt="Available on CurseForge" height="56" src="https://cdn.jsdelivr.net/npm/@intergrav/devins-badges@3/assets/cozy/available/curseforge_vector.svg" />
  </a>
  <a href="https://github.com/Mxpea/fancyl2d/releases">
  <img alt="github" height="56" src="https://cdn.jsdelivr.net/npm/@intergrav/devins-badges@3/assets/cozy/available/github_vector.svg">
  </a>
</p>

为 FancyMenu 添加一个客户端 **Live2D 模型**元素。MC版本：26.1.2 neoforge

原生实现Live2D模型渲染：**OpenGL 3.3 Core Profile 离屏 FBO + Native C++ 封装库（Cubism Framework `5-r.6`）+ Java 25 FFM (`java.lang.foreign`)**，支持 Windows x64、Linux x86_64 与 macOS Universal（x86_64 + arm64）。

## 安装与使用

1. 将 `fancyl2d-2.0.0.jar` 放进客户端的 `mods`；先移除原有的 FancyL2D JAR。安装 FancyMenu 3.11.0 及其前置 Konkrete 和 Melody。**不再需要 Rinku 或 Chromium**。
2. 第一次显示 Live2D 模型时，如果当前实例缺少原生 `Live2DCubismCore` 动态库（`.dll` / `.so` / `.dylib`），模组会在后台下载官方 `CubismSdkForNative-5-r.6.zip`，校验 zip SHA-256 后仅解压当前平台所需的动态库并二次校验 SHA-256，保存至 `config/fancyl2d/natives/core/<platform>/`（随后删除临时 zip）。以后直接使用本地文件。如果下载失败，也可从 [Live2D Cubism SDK for Native](https://www.live2d.com/en/sdk/download/native/) 手动取出对应平台的同名动态库，放入 `config/fancyl2d/`（或 `config/fancyl2d/natives/core/<platform>/`）。
3. 新建元素默认使用随模组分发的 **Aurelith**，首次加载会自动解压到 `config/fancyl2d/cache/builtin-aurelith/`。要换成其他模型，将其完整目录放进 `config/fancyl2d/models/`，保留 `.model3.json`、`.moc3`、贴图及其他引用文件的相对结构。
4. 在 FancyMenu 布局编辑器添加 **Live2D 模型**，用 FancyMenu 自带的拖拽、尺寸和锚点布置元素。右击选「选择 Live2D 模型…」可按模型名或路径搜索。名称优先取自 `.model3.json` 或同名 `.vtube.json`，都没有则显示文件名；悬停可查看完整路径。也可以手填相对路径。内置标识为 `builtin:aurelith`，旧标识 `builtin:dragon_balanced` 仍可读取。右击元素选择「开启实时预览」，一个编辑器同时预览一个 Live2D 元素；退出编辑器会释放预览，重新进入时默认关闭。

| 选项 | 行为 |
| --- | --- |
| 模型缩放 | 以元素中点为中心，在适配元素尺寸的基础上缩放（0.1–5）。 |
| 鼠标跟随强度 | 0 关闭，1 为完整跟随；不拦截菜单输入。 |
| 摇摆幅度 | 0 关闭，1 为最大 ±4°；仅旋转渲染矩阵，不改变模型大小或自身动作曲线。 |
| 待机动画 | 关闭后停用 `Idle` 动作组及自动呼吸；保留模型物理和鼠标跟随。 |
| 眨眼频率 | `0–60` 次/分钟，默认约 `15` 次，设为 `0` 关闭。不受待机开关控制。优先使用模型声明的 `EyeBlink` 参数。 |
| 点击互动 | 默认关闭。启用后，左击模型元素范围，优先执行 `HitAreas` 对应的 `Tap*` 动作/表情；若无匹配区域则以模型底部为支点向下压缩并闭眼，约 350 ms 后恢复。不拦截菜单按钮。 |
| 入场动画 | 在元素右键菜单的「入场动画」子菜单选择：无动画、淡入（默认）、从上、下、左或右滑入。滑入先快后慢，内置模型的头和四肢略微滞后后跟上躯干，不回弹。「滑入时长」可设置 150–5000 毫秒，默认 1000。开启实时预览后，选择动画或确认时长可重播。 |
| 目标帧率 | 15–120，默认 60；作为单个模型实例的离屏渲染节流间隔，未到下一帧时直接复用上一帧 FBO 纹理。 |

等待下载 Core 或加载模型时，元素不绘制文字和底色；仅在失败或平台不支持时显示提示。关闭实时预览时仍保留编辑器静态占位。

进世界前，同一个布局元素在菜单之间复用原生模型实例，离开画面时暂停更新，返回时恢复（恢复时自动截断 `delta_seconds` 防止跳帧）。切换语言和普通游戏资源重载不会主动清空模型。进入世界、退出世界或关闭客户端时清理会话；更改模型或渲染配置也会替换旧会话。

加载失败可检查 `logs/latest.log`。

## 构建与开发测试

需要完整 **JDK 25**（以及构建原生库所需的 **CMake >= 3.20** 与 C++17 编译器；Windows 为 MSVC）。把以下原始 JAR 放入项目的 `libs/`，不要解包或修改：

- `fancymenu_neoforge_3.11.0_MC_26.1.2.jar`
- `melody_neoforge_1.0.16_MC_26.1.1.jar`
- `konkrete_neoforge_1.10.1_MC_26.1.1.jar`

Windows 构建原生库并打包 Mod：

```powershell
cmake -S native -B native/build -A x64
cmake --build native/build --config Release --parallel
New-Item -ItemType Directory -Force native/dist/windows-x64 | Out-Null
Copy-Item native/build/Release/fancyl2d_native.dll native/dist/windows-x64/fancyl2d_native.dll -Force

.\gradlew.bat build
.\gradlew.bat runClient
```

构建产物：`build/libs/fancyl2d-2.0.0.jar`。Gradle 会把 `native/dist/` 打包进 `META-INF/natives/`；仓库与产物中均不包含闭源的 `Live2DCubismCore` 二进制文件。开发客户端的游戏目录是 `run/`。

逐项操作、预期结果和故障排查见 [手动验收说明](TESTING.md)。

## 鸣谢与协议 / Credits & License

- 本项目代码采用 [MIT License](./LICENSE) 开源。
- 项目横幅（Banner）的 Logo 风格参考自 [Aikoyori/ProgrammingVTuberLogos](https://github.com/Aikoyori/ProgrammingVTuberLogos)（by [Aikoyori](https://github.com/Aikoyori)），该横幅图片遵循 [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/) 协议（署名-非商业性使用-相同方式共享），**不适用**于代码部分的 MIT 协议。
