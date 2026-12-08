# 2026-12-08 已使用的显式二维深度附件

固定版 three.js `11738a9d55e50` 的 8 组 WebGPU 对照覆盖初始化、首次清除或绘制、从渲染或采样入口更新深度纹理，以及销毁目标或改尺寸后的恢复。现代 Vulkan 在单层、单采样和单 mip 的显式二维深度附件上复现了版本更新。新纹理可以直接采样，旧附件视图失效后提交会保留目标内容。重建视图后可以再次写入深度。深度重新分配保留上传回调和更新范围的状态。

固定版 Edge WebGPU 另有 4 组对照，覆盖 `samples` 在 `0` 和 `1` 间双向切换后调用 `clear()` 或 `render()`。两者共用单采样图像。切换后刷新视图，颜色和深度纹理的 `version` 与 `source.version` 保持原值，深度 `.875` 的 RGBA8 读回为 `223/255`。Windows MSVC RelWithDebInfo 的现代 Vulkan 在 Khronos 同步验证下通过初始化深度、未使用的深度和未使用的颜色目标专项。

# 2026-12-08 LUTCubeLoader 与现代 Vulkan 的三维 LUT

按固定版 three.js `11738a9d55e50` 修正 `.cube` 解析。`UnsignedByteType` 使用 `Uint8Array` 的取整和回绕规则，其余类型使用 `Float32Array`。32 组解析差分通过，覆盖默认值、域、行分隔符、特殊数值和异常。合并后的 Windows C++ 加载器测试通过 5 个用例、113 条断言。

`texture3D()` 可以直接采样加载器返回的类型化 `Data3DTexture`。Vulkan 像素回归核对字节和浮点 LUT、插值强度、更新及 `dispose()` 后重传。合并构建在 Khronos 同步验证下通过 `--display-addons`、`--data-3d-texture` 和 `--data-array-texture`。前一阶段的二维数组节点绘制全套也已通过同步验证。

# 2026-12-08 现代 Vulkan 的普通二维数组数据纹理

固定版 three.js `11738a9d55e50` 在 Edge WebGPU 返回 23 组对照结果，覆盖 `DataArrayTexture` 的版本零占位图、按层更新、偏移的 `ArrayBufferView`、数据未就绪、同版本缓存、释放重传、过滤、局部 `flipY`、手动 mip 分配和逐层自动 mipmap。Vulkan 保留已分配的图像，更新选中的层。更新成功后先清空 `layerUpdates` 和 `updateRanges`，再读取自动 mipmap 设置，最后调用 `onUpdate`。多层局部翻转另测不相邻的两层，确认中间层保留原像素。

Windows MSVC RelWithDebInfo 开启 Khronos 同步验证通过二维数组、普通三维数据和手动 mipmap 局部翻转三个专项。二维数组覆盖公开构造器的 RGBA8 路径。类型化 C++ 纹理的原生数据接入还需验收。固定上游 1,251 个模块审计通过。

# 2026-12-08 原生 PointerLockControls

`PointerLockControls` 按固定版 three.js `11738a9d55e50` 接入 `threecpp::addons`。托管相机与类型化 C++ 相机各通过 5 个场景、95 个动作的差分，覆盖锁定事件、鼠标旋转、俯仰范围、水平位移、断开和释放监听器。

Windows MSVC RelWithDebInfo 的 13 个控制器和宿主测试全部通过。Win32 隐藏窗口用例验证锁定请求、拒绝、相对移动和解锁事件。前台窗口的物理鼠标输入和 Linux、macOS 窗口仍待实测。固定上游 1,251 个模块审计通过，自有扩展还缺 232 个对应文件。

# 2026-12-08 现代 Vulkan 的普通三维数据纹理

现代 Vulkan 可上传、更新和采样普通 `Data3DTexture`。Windows RelWithDebInfo 在 Khronos 同步验证下通过定向测试和节点绘制套件。和固定版 three.js `11738a9d55e50` 的 WebGPU 像素对照覆盖 RGBA8、RGBA32F、带偏移的 `ArrayBufferView`、三维线性过滤、数据未就绪、版本更新、`onUpdate` 读取的更新范围，以及 `dispose()` 后的同版本重传。手动 mipmap 数组只决定分配层数，普通三维上传仍将 `image` 写到第零级，高级保持零。二维部分 mipmap 翻转和 TSL 显示扩展回归通过。

固定版 WebGPU 对版本零的二维占位图、三维 `flipY` 和自动生成多级 mipmap 报告纹理视图验证错误。C++ 同步抛出异常，版本零的纹理在 `needsUpdate` 后仍可上传。加载器返回的类型化 C++ 纹理还需接入此路径。

# 2026-12-08 原生 FirstPersonControls

`FirstPersonControls` 按固定版 three.js `11738a9d55e50` 接入 `threecpp::addons`。托管相机和类型化 C++ 相机各通过 6 个场景、112 个操作的差分。覆盖初始默认值、鼠标与触摸、键盘移动、大小变化、俯仰限制、`lookAt()`、重新连接与释放。两种相机的差分结果均为空。

Windows MSVC RelWithDebInfo 构建中，11 个控制器和宿主测试全部通过。隐藏 Win32 窗口验证了按下指针时请求焦点、捕获以及释放捕获。Linux 和 macOS 尚未复跑原生窗口用例。固定上游 1,251 个模块审计通过，自有扩展仍缺 233 个对应文件。

# 2026-12-08 现代 Vulkan 显式二维深度纹理首用

固定版 three.js `11738a9d55e50` 的 WebGPU 对照覆盖独立和渲染目标持有的 `DepthTexture`。首次采样以纹理自身尺寸创建清零的深度图像。独立纹理同版本沿用图像，版本递增或释放后重建。持有该纹理的渲染目标完成深度写入后，原纹理对象可读到写入值。创建时保留 `updateRanges`，且不调用 `onUpdate`。

Windows RelWithDebInfo 在 Khronos 同步验证下通过显式深度纹理、未写入的颜色纹理、`onUpdate` 重入和 TSL 显示扩展像素测试。深度测试覆盖非比较采样、`GreaterCompare`、版本、释放、附件写入、颜色输出尺寸和无效层数。首用实现限于单层、单采样、单 mip 的显式二维深度纹理。已初始化附件的版本更新和提交时序仍待对齐。

# 2026-12-08 TSL Lut3DNode

`Lut3DNode` 已接入 `threecpp::addons`，按固定版 three.js `11738a9d55e50` 的坐标换算和插值逻辑实现。91 个 TSL 扩展差分场景通过，其中新增四个场景覆盖构造与工厂、节点和值参数、运行时修改及采样调用顺序。

Windows RelWithDebInfo 构建通过。现代 Vulkan 的 TSL 显示扩展在 Khronos 同步验证下通过。四组 WebGPU 与 Vulkan 像素对照使用 `RenderTarget3D` 的三维线性采样，覆盖零、半、全强度和体积角点。RGB 每通道相差不超过 1，alpha 完全一致。现代 Vulkan 普通 `Data3DTexture` 的上传另行验收。固定上游的 1,251 个模块审计通过。

# 2026-12-08 现代 Vulkan 首次纹理绑定的回调顺序

固定版 three.js `11738a9d55e50` 的 WebGPU 读回显示，首次创建绑定时，纹理的 `onUpdate` 与嵌套绘制先于 uniform 取值。已有绑定先读取 uniform，再处理本轮纹理更新。首次上传回调抛错后，同一个纹理版本可以重试。

现代 Vulkan 在可缓存的普通绘制中按该顺序准备绑定。首次 uniform getter 可以切换公开目标或完成嵌套绘制，外层绘制仍使用原目标。getter 抛错时保留原异常、外层上一帧与内层已完成的像素。同版本重试复用已上传纹理，递增版本后重试会再次上传。分层绘制、跨对象共享绑定与读取多个 uniform 期间抛错仍待专项验收。

Windows MSVC RelWithDebInfo 构建通过。开启 Khronos 同步验证的完整现代节点绘制、纹理回调重入、二维附件首用、共享纹理和共享顶点回归通过。纳入自定义 getter 四种情形后，纹理回调重入专项重新通过。固定上游的 1,251 个模块审计通过。

# 2026-12-08 现代 Vulkan 的二维渲染目标颜色纹理首用

固定版 three.js `11738a9d55e50` 的 WebGPU 读回显示，尚未绘制的二维颜色附件首次采样为零，纹理版本保持不变，`onUpdate` 调用次数为 0。第一次绘制后，同一个纹理对象可以读到新像素。绘制前调用 `setSize()` 保留已采样图像的 7×5 尺寸。设置 `needsUpdate` 后，采样读取新的 11×3。回归还覆盖了颜色纹理自身的 `dispose()`、第二个颜色附件和带 mipmap 的四倍 MSAA 目标。

尺寸 getter 设置 `needsUpdate` 时提交读取后的版本。getter 初始化同一个渲染目标时，外层采样抛出重复初始化错误，下一次采样复用内层发布的附件。Vulkan 在分配前检查 mip 数是否超过尺寸允许的上限，修正后可以重试。

Windows Vulkan 在开启 Khronos 同步验证的条件下通过首用、纹理回调重入、完整现代节点绘制和 TSL 显示扩展测试。固定上游的 1,251 个模块审计通过。深度、数组、立方体、3D 和 XR 目标的首用仍需验证和移植。

# 2026-12-08 现代 Vulkan 嵌套渲染中的顶点缓冲

固定版 three.js `11738a9d55e50` 的 WebGPU 读回显示，外层已经准备一笔绘制后，内层渲染上传共享顶点缓冲的绿色数据。外层先前准备的绘制以及后续绘制都使用绿色。外层回调随后写入的蓝色数据保留到下一次渲染上传。普通顶点属性和共享交错缓冲的两个视图都符合该时序。

Vulkan 在提交已准备的绘制时按缓冲版本重新解析顶点绑定。按主构建的对象与依赖重新链接的 Windows 测试打开 Khronos 同步验证，普通和交错属性的嵌套像素回归通过。共享顶点属性、共享纹理更新、纹理回调重入和显示扩展四组回归也通过。固定上游的模块审计已核对。

# 2026-12-08 TSL CRT

固定版 three.js `11738a9d55e50` 的 TSL 扩展探针通过 87 个差分场景，其中 18 个覆盖 `barrelUV`、`barrelMask`、`colorBleeding`、`scanlines` 和 `vignette`。差分包括默认值、显式参数、节点构造和采样顺序。

Windows Vulkan 在 Khronos 同步验证下通过显示扩展像素测试。固定版 Edge WebGPU 的 84 组 RGBA 采样覆盖镜头边缘遮罩、向左串色、同一材质上的扫描线动画、暗角和完整 CRT 效果。RGB 每通道相差不超过 1，alpha 完全一致。固定上游的 1,251 个模块审计也通过。

# 2026-12-08 TSL FilmNode

固定版 three.js `11738a9d55e50` 的扩展探针通过 69 个差分场景，其中 5 个覆盖胶片颗粒节点。场景覆盖节点导出、默认和显式参数、颗粒与基色叠加、输入透明度和默认 UV。所选核心后处理差分与审计自测也通过。

Windows MSVC RelWithDebInfo 构建通过。开启 Khronos 同步验证后，16 组 RGBA 采样与固定版 Edge WebGPU 的 8 帧读回相符。RGB 每通道相差不超过 1，alpha 逐通道相同。固定 UV 核对了默认强度、零强度、连续帧的时间更新和 UV 环绕。默认顶点 UV 使用精确可表示的坐标，以免颗粒函数放大两个后端的插值误差。

# 2026-12-08 现代 Vulkan 共享纹理与顶点上传

固定版 three.js `11738a9d55e50` WebGPU 和 Windows Vulkan 的像素对照显示，同一张纹理在第二笔绘制准备期间更新时，该轮的两笔绘制都采到新的纹理内容。Vulkan 在图像配置兼容时沿用已绑定的 `VkImage` 并更新像素。现有局部 mip 翻转和纹理回调重入的回归也通过。

普通共享顶点属性以及同一 `InterleavedBuffer` 的两个视图每次渲染只安排一次上传。第二个对象的回调设置新版本后，该轮仍使用旧顶点内容，下一次渲染上传后两笔绘制一起使用新内容。嵌套调用的缓冲重绑定另行验证。

Windows MSVC RelWithDebInfo 构建通过。开启 Khronos 同步验证的共享纹理、共享顶点、纹理回调重入、局部 mip 翻转、节点绘制、显示扩展和节点计算测试通过。固定上游的 1,251 个模块审计通过。

# 2026-12-08 现代 Vulkan 回调与绘制提交时机

固定版 three.js `11738a9d55e50` 的 WebGPU 回读显示，外层渲染已准备第一笔绘制时，第二笔绘制的纹理上传回调可以切换目标并完成嵌套渲染。回调抛错后，外层目标保留上一帧蓝色，内层目标保留黄色。同一纹理版本可以重试。

现代 Vulkan 在 `finish()` 按顺序提交已准备的绘制和帧缓冲复制。绘制准备阶段保留描述符、纹理、缓冲区与视口状态。回调抛错会丢弃外层尚未提交的命令，保留已完成的嵌套渲染。`finish()` 仍逐笔同步提交，提交阶段失败时已经完成的命令可能保留。

Windows MSVC RelWithDebInfo 下，开启 Khronos 同步验证的纹理回调重入、局部 mip 翻转、节点绘制、显示扩展、节点计算、传统纹理复制、渲染目标及托管纹理八组回归均通过。渲染目标套件通过 293 条断言，托管纹理通过 256 条断言。固定上游的 1,251 个模块审计通过。

# 2026-12-08 TSL TransitionNode

固定版 three.js `11738a9d55e50` 的 TSL 扩展探针通过 64 个场景，其中 5 个覆盖转场节点。差分核对导出和参数、自定义 UV、纹理转换、遮罩与无贴图分支、节点属性替换。核心 PostProcessingUtils 差分和 1,251 个模块的源码审计也通过。

Windows MSVC RelWithDebInfo 的 Vulkan 显示扩展套件通过 Khronos 同步验证。转场测试按固定版 Edge WebGPU 的线性 RGBA8 读回核对 9 组像素，覆盖 `useTexture` 为 1、0 和 2 时的颜色与 alpha 插值。每通道允许相差 1 个字节。遮罩半混合点的读回为 `(126, 0, 128, 134)`，无贴图分支为 `(64, 0, 191, 91)`。

# 2026-12-08 TSL ChromaticAberrationNode

固定版 three.js `11738a9d55e50` 的扩展探针通过 59 个差分场景，其中 7 个覆盖色差节点。探针核对默认值、纹理转换、节点求值、采样顺序及自定义 UV。固定版省略 `center` 时传入 `null`，延迟求值会抛出 `TypeError`。

Windows MSVC RelWithDebInfo 的 Vulkan 显示扩展套件通过 Khronos 同步验证。12 组 RGBA8 像素逐通道等于固定版 Edge WebGPU 的读回结果，覆盖零强度、红蓝分量偏移、自定义 UV 和原 UV 的 alpha。

# 2026-12-08 现代 Vulkan 手动 mipmap 翻转

固定版 three.js 11738a9d55e50 的 Edge WebGPU 回读覆盖上传矩形缩短宽度、高度及两者，缩短 mip 数组后保留高层，以及偶数次写入。每写入一个手动 mip 都会翻转整张第 0 级。奇数次写入翻转第 0 级的已有像素和本次上传数据，偶数次抵消。新写入的高层 mip 保持输入方向。

Windows MSVC RelWithDebInfo 运行 VulkanNodeDrawTests --texture-partial-mip-flip-y --validation，通过全部五组像素比较。每组也确认上传与回调各执行一次，更新范围在原数组上清空。 同一构建的现代 Vulkan 绘制全套也通过 Khronos 同步验证。

# 2026-12-08 TSL radialBlur

用固定版 three.js 11738a9d55e50 核对 TSL 径向模糊。扩展探针通过 52 个差分场景，其中 5 个覆盖径向模糊。核心 PostProcessingUtils 差分与 1,251 个模块的移植审计也通过。

Windows MSVC RelWithDebInfo 的 Vulkan 显示扩展套件通过 Khronos 同步验证。径向模糊的 12 组像素比较覆盖默认参数、自定义中心及权重、透明像素的预乘处理。参考输出来自固定版 three.js 在 Edge WebGPU 上的 RGBA8 读回，允许每通道相差 1 个字节。

# 2026-12-08 现代 Vulkan 纹理上传回调重入

固定版 three.js `11738a9d55e50` 的 Edge WebGPU 像素回读覆盖首次绘制前的跨目标回调。外层目标 A 的纹理 `onUpdate` 可以切换到目标 B 并绘制或清屏。回调返回后，外层仍按 A 原有的附件、视口和裁剪矩形绘制，公开目标保留回调所选的值。回调执行 B 的清屏后抛错时，A 保留上一帧，B 保留已清除的颜色。修复回调后可以用相同的纹理版本重试上传。

Windows MSVC RelWithDebInfo 启用 Khronos 同步验证，纹理重入专项、现代绘制全套和反向深度回归均通过。传统套件通过 1,565 条断言，目标纹理 110 条，立方体 83 条，托管纹理 256 条。固定版 `DataTextureLoader`、`WebGLTextures` 差分及来源审计通过。外层已记录更早绘制时的重入仍需把整次渲染的提交推迟到 `finish()`。

# 2026-12-08 现代 Vulkan 纹理的图像就绪与版本

现代 Vulkan 按固定版 three.js `11738a9d55e50` 的顺序先读取尺寸，再判断当前版本与图像状态。旧纹理遇到缺图或未完成图时，保留旧像素和更新范围。首次缺图会警告，随后在显存估算时抛出 `width` 错误。首次未完成图会记录版本，图像恢复后须递增版本才能上传。`null` 图像在读取 `complete` 时抛错，零版本缺图先创建占位纹理，再抛出 `width` 错误。

Windows MSVC RelWithDebInfo 启用 Khronos 同步验证，通过图像就绪、共享加载器纹理、过滤切换、延迟自动清屏和反向深度专项。像素测试验证 `width` getter 抛出的原异常会传播，恢复图像后可在同一版本重试。若尺寸读取将纹理标为需要更新，首帧上传新像素，下一帧命中缓存。补入最后一项尺寸读取用例前，现代和传统渲染全套、传统目标纹理和立方体、托管纹理及 MaterialX 像素回归均已通过。固定版 `DataTextureLoader`、`WebGLTextures` 差分与源码审计共 3 项 CTest 通过。审计覆盖 1,251 个模块，AST 解析错误为 0。

# 2026-12-08 现代 Vulkan 加载器纹理与清屏顺序

公开 `DataTexture` 与 `MaterialLoader` 生成的类型化适配器共用现代纹理上传缓存。原生释放会使这个缓存失效，允许通过任一入口重建。现代入口按 `source.dataReady` 决定是否整图上传，成功上传后清空公开更新范围，再执行 `onUpdate`。自动清屏随首次绘制提交，空通道在结束时清屏。显式 `clearColor()` 单独提交，无效的帧缓冲复制在清屏或 MSAA 解析前拒绝。

固定版 three.js `11738a9d55e50` 的 Edge WebGPU 回读与 Vulkan 都保留首次 `onUpdate` 中释放的纹理供当前绘制使用。后续上传时释放导致错误，目标保留上一帧。以同一版本重试时，Vulkan 重建并绘制成功，Edge 重建纹理后报告绑定索引重复。

Windows MSVC RelWithDebInfo 启用 Khronos 同步验证，现代渲染全套、共享加载器纹理、延迟清屏、过滤切换和反向深度回归均通过。传统全套通过 1,565 条断言，目标纹理通过 110 条，立方体通过 83 条，托管纹理通过 256 条。MaterialX 像素回归通过。固定版 `DataTextureLoader` 和 `WebGLTextures` 差分及源码审计共 3 项 CTest 通过，审计覆盖 1,251 个模块，AST 解析错误为 0。

# 2026-12-08 传统 Vulkan 纹理在上传回调中释放

固定版 three.js `11738a9d55e50` 的 Edge WebGL2 回读覆盖普通纹理、共享来源、回调中重新初始化、手动 mipmap 和等距柱状图转立方体。回调释放最后一个绑定时，当前绘制采样不透明黑，已经记录的绘制保留原像素。共享来源仍有其他绑定时继续采样该来源。立方体第一面为不透明黑，其余五面读取重新上传的像素。同一个纹理版本在第 0、1 面各调用一次上传回调。

Windows Vulkan 启用 Khronos 同步验证，常规渲染套件通过 1,565 条断言，托管纹理通过 256 条，目标纹理专项通过 110 条，立方体专项通过 83 条。MaterialX 像素回归也通过。新增检查覆盖 `image=undefined` 引发 `JSTypeError` 后保留更新范围，以及恢复图像后以同一版本完成上传。加载器适配器仍可能在上传前的同步阶段访问有副作用的 `image.data` getter。

# 2026-12-08 传统 Vulkan 纹理的部分上传与图像就绪

固定版 three.js `11738a9d55e50` 在 Edge WebGL2 回读了 3×2 RGBA8 纹理。8 字节行对齐、4 字节视图偏移及 24 字节视图长度下，范围 `{start:16,count:4}` 只更新 `(1,1)`，并按 `premultiplyAlpha` 预乘该像素。命令探针确认空图像和 `complete=false` 时跳过上传，保留范围与旧绑定，图像恢复后继续处理同一版本。

Windows Vulkan 开启 Khronos 同步验证，通过 223 条传统纹理断言和 110 条目标纹理断言。两入口共用 Vulkan 后端、现代纹理过滤和 MaterialX 像素回归也通过。固定版的 `WebGLTextures` 差分通过 148 个 CPU 记录用例，`DataTextureLoader` 差分通过 9 组输入。源码清单通过核对，包含 1,251 个模块和 0 个 AST 解析错误。

# 2026-12-08 类型化材质的纹理更新范围与回调

传统 Vulkan 入口使用 DataTextureLoader 返回的公开纹理。范围按上游的单行算法合并，部分上传通过公开的 `clearUpdateRanges()` 清空原数组。完成上传后先记录来源版本，再以公开纹理作为 `this` 和唯一参数执行 `onUpdate`，正常返回后记录回调可能修改过的纹理版本。缓存命中保留范围和回调状态。传统和现代入口共用 Vulkan 后端时，加载器纹理的上传缓存和来源缓存各自跟踪版本，两种绘制顺序均验证了传统入口的局部更新和现代入口的整图更新。

固定版 three.js `11738a9d` 的 WebGL 命令探针记录了 15 个场景、44 步。Windows MSVC RelWithDebInfo 的 Khronos 同步验证通过 189 条传统纹理断言和 110 条目标纹理断言，现代纹理过滤、两入口共用后端、MaterialX 像素检查均通过。DataTextureLoader 的 9 组差分输入、核心纹理与材质的 17 个用例（512 条断言）、扩展加载器的 256 个用例（2,304 条断言）均通过。源文件审计为 1,251 个模块、0 个 AST 解析错误。

# 2026-12-08 DataTextureLoader 与类型化材质

`DataTextureLoader` 保留公开 `DataTexture` 的图像、mipmap 数组和像素视图。`MaterialLoader` 可把加载的纹理及其克隆绑定到类型化 C++ 材质。每份纹理保留独立身份，共享 `source` 的纹理复用同一份原生来源。Vulkan 上传时读取当前图像和 mipmap，覆盖设置 `needsUpdate` 后的数据替换、切换到相同版本的另一来源，以及切回原来源。`dispose()` 和直接派发 `dispose` 事件都释放 Vulkan 缓存，重新渲染时使用公开事件监听器修改后的像素。

Windows MSVC RelWithDebInfo 构建通过固定版 three.js `11738a9d` 的 9 组 `DataTextureLoader` 差分输入，加载器和材质专项通过 13 个用例、417 条断言，HDR、RGBE、EXR 和 MaterialX 加载器专项通过 256 个用例、2,304 条断言。`VulkanManagedTexturesTests` 在启用 Khronos 同步验证时通过 154 条断言，`MaterialXLoaderPixelsTests` 在相同设置下通过节点颜色、HDR、PNG、JPEG、方向法线贴图、不透明度和环境光的像素回归。

# 2026-12-08 原生相机与 OrbitControls、MapControls

`nativeObject(camera)` 现在把控制器用到的相机类型、投影参数和矩阵更新接到同一个原生透视或正交相机上。差分同时运行托管相机和原生相机，并核对位置、四元数和缩放是否写回原生对象。与固定版 three.js `11738a9d` 对照，MapControls 的 6 个场景、74 步操作和 OrbitControls 的 17 个场景、284 步操作均通过。

Windows MSVC RelWithDebInfo 构建中的 10 项 CTest 全部通过，覆盖上述控制器、FlyControls、Win32 输入宿主、282 个类型桥接场景、桥接与宿主的生命周期，以及固定版源码审计。生命周期用例同时检查原生相机及其托管包装可回收。

# 2026-12-08 MapControls

固定版 three.js `11738a9d` 和原生 C++ 在 6 个场景、74 步操作中一致。覆盖透视与正交相机、倾斜的 `camera.up`、指针坐标换算、平移模式切换、射线未命中、触控和断开连接。Windows MSVC RelWithDebInfo 构建通过 10 项 CTest，覆盖 MapControls、OrbitControls、FlyControls、原生输入宿主、类型桥接、生命周期和固定版源码审计。OrbitControls 仍通过 17 个场景、284 步操作。

差分使用 C++ 实现的托管相机。直接通过 `nativeObject()` 包装类型化 C++ 相机时，控制器所需的 `lookAt()`、相机类型标记及 `zoom` 仍需补齐。

# 2026-12-08 ArrayBuffer 所有权回归

`ArrayBuffer` 引入可分离的存储后，一条所有权回归仍用裸字节向量冒充原生存储，构造视图时可能抛出 `ArrayBuffer is detached`。测试改用真实 `ArrayBuffer` 存储，并为同一地址创建独立控制块，继续验证重建、视图包装和回收时无法取得被动回收权限。两个相邻用例的删除器都改用共享计数和弱引用，避免在断言提前失败后引用已销毁的栈变量。

Windows MSVC RelWithDebInfo 专项验证中，原先相继失败的两个用例通过 19 条断言。这份核心测试文件的 21 个用例通过 3,271 条断言，其中被动回收组的 8 个用例通过 3,204 条断言。在 `6957353c` 构建的完整 `threecpp.unit` 套件通过 1,799 个用例和 219,555 条断言，耗时 739.55 秒。

# 2026-12-08 OrbitControls 与原生输入

固定版 three.js `11738a9d` 与原生 C++ 的 OrbitControls 在 17 个场景、284 步操作中逐项一致，覆盖鼠标、键盘、触控、阻尼、自动旋转、光标缩放和连接清理。Windows MSVC RelWithDebInfo 最终构建通过 OrbitControls、FlyControls、TypedControlsBridge 和宿主所有权相关的 8 项 CTest，涵盖行为差分、生命周期和原生输入宿主。

输入宿主测试覆盖事件捕获和冒泡、指针捕获、滚轮修饰键、触控取消及断开连接。Win32 用隐藏窗口转发模拟消息，验证多键拖动保留鼠标捕获和 `KeyI` 的物理键映射。触控通过宿主接口注入。物理设备及 Linux、macOS 仍待实测。

OrbitControls 使用模块内的球坐标实现。初次集成构建的完整扩展单测通过 1,481 个用例和 40,362 条断言。固定版源码审计和 5 项审计自测通过。

# 2026-12-08 现代 Vulkan 图形着色器缓存

Windows Vulkan 在开启 Khronos 同步验证时通过 `VulkanDynamicLightingTests --validation`、`VulkanNodeDrawTests --validation --texture-filter-change` 和完整的 `VulkanNodeDrawTests --validation`。测试覆盖变更灯光数量和颜色时复用着色器，新灯型和材质释放触发重建，相同和不同类型的顶点属性替换，MRT 附件重排，以及同一纹理节点在最近邻、线性和最近邻之间切换时的像素结果。

缓存随 RenderObject 和节点管理器释放。带纹理绑定的绘制重新生成 WGSL 和绑定，两个阶段的 WGSL 完全一致时复用 SPIR-V。ArrayCamera 和场景覆盖材质继续逐次构建。Linux 和 macOS 的 GPU 结果待实测。

# 2026-12-08 SimplifyModifier

固定版 three.js 差分覆盖 39 个场景，每个场景都核对原生 C++ 和托管入口，共 78 次。用例覆盖索引与非索引几何、属性和顶点重映射、交错缓冲的共享、morph target 焊接，以及自定义 `map()` 抛出的异常。完整扩展单测通过 1,481 个用例和 40,362 条断言。固定版审计核对 1,251 个模块，审计自测 5 项均通过。

# 2026-12-08 STL 导出

固定版 STLExporter 的 24 次对照全部通过。ASCII 文本和二进制逐字节比较，覆盖索引与非索引几何、世界矩阵、骨骼变换、缺少位置、未成组的三角形以及超出 Float32 有限范围的数据。完整扩展单测也通过。

# 2026-12-08 深度感知模糊与三角形细分

- depthAwareBlur 对照固定版 WebGPU 的 25 个采样点，覆盖横向和纵向模糊、关闭深度抑制、改变相机近远面、原生渲染目标的 DepthTexture 和对数深度。Windows Vulkan 的 RGB 通道误差均在一个量化单位以内，测试开启 Khronos 同步验证。参考页为 test/unit/utils/parity/depth-aware-blur-pixels.html。Linux 和 macOS 仍待实测。
- TessellateModifier 的 33 组固定版差分在 C++ 对象和托管对象两个入口均通过，共 66 次对照。覆盖索引和非索引几何、最长边的选择、多轮迭代及位置、法线、颜色、uv 和 uv1 插值，并核对输入保持不变。

# 2026-12-03 动态光照、深度混合与几何压缩

固定版 three.js 的 WebGPURenderer 与 Windows Vulkan 在同一网格上对照了七帧动态光照，覆盖点光、环境光、方向光、半球光和聚光灯。已有点光源从红变蓝后，两端均在下一帧从 RGB (64,64,0) 变为 (0,64,64)。前六帧完全一致，第七帧加入聚光灯后 WebGPU 的蓝色为 128，Vulkan 为 127。前四帧复用一个场景，后三帧复用第二个场景，以适应参考设备的片元 uniform buffer 数量限制。更改点光数量后批次身份和缓存键保持稳定，现代 Renderer 的 drawObject 仍逐次生成 WGSL 并用 Tint 编译顶点与片元着色器。还需验证只改灯光数据时沿用原着色器，首次加入新灯型时重新构建。

depthAwareBlend 在真实深度边界两侧取五个样点。默认参数和显式零半径共十个样点的红、绿与透明度通道在两个后端间误差均不超过一个量化单位。动态光照与深度混合的 Vulkan 检查均开启 Khronos 同步验证。可复测的上游参考页分别为 test/unit/utils/parity/dynamic-lighting-pixels.html 和 test/unit/utils/parity/depth-aware-blend-pixels.html。Linux 和 macOS 的这两组像素仍待实测。

几何压缩的 67 个固定版差分场景通过，覆盖四种法线编码、位置与 UV 量化、缺失属性、重复压缩、字符串分量和读取过程中变化的数组长度。修正最后两类输入后重建的几何专项通过 3 个用例、24 条断言。

# 2026-12-03 SpecularHelpers 的片元输出

固定版 WebGPURenderer 的十组 RGBA8 读回来自 `test/unit/utils/parity/specular-helpers-pixels.html`。两种表面分别以金属度 0.8 和 0 取样，覆盖 GGX 结构的反射方向、RGB 权重、方向概率密度、视线夹角余弦、粗糙度参数和 Fresnel 反射率。另两组像素覆盖环境方向、环境方向概率密度、多重重要性采样和高光主方向因子。Windows 上 `VulkanNodeDrawTests --specular-helpers --validation` 通过 Khronos 同步验证，每个 RGB 通道允许 1 个量化单位的误差。

# 2026-12-03 SharpenNode 与嵌套渲染回调

- 47 个固定上游 TSL 扩展场景通过。Sharpen 的 5 组场景覆盖默认和显式参数、输入转换及重复 setup。真实渲染在独立的半浮点目标中执行后处理，再回到外层目标。参考页为 test/unit/utils/parity/sharpen-pixels.html。
- Windows Vulkan 的 10 个像素与固定版 Edge WebGPU 相符。中心像素在默认设置下为 (205,162,185)，sharpness 为 2 时为 (148,126,159)。sharpness 为 0 时，关闭降噪得到 (232,179,197)，开启得到 (168,139,168)。中心和邻近像素分别保留透明度 91 和 89。
- VulkanNodeDrawTests 的 --display-addons、--render-object-function 与 --override-material 三组均通过 Windows Vulkan。独立的回调测试覆盖跳过对象、替换材质、委托默认绘制、嵌套时切换回调和恢复外层绘制，以及透明双面透射对象的绘制顺序。场景 overrideMaterial、阴影材质替换、缓存键和资源释放路径已接入并完成本轮验证。带 `--validation` 的运行仍受本机未安装 `VK_LAYER_KHRONOS_validation` 限制。

# 2026-12-03 无切线法线贴图与纵向导数

- 固定版 MaterialX 在缺顶点切线时，Mapped 材质在五种光照下均为黑色。普通 TSL normalMap() 使用片元导数，原始 UV 的像素为 (220,189,189)，镜像 U 后变为 (35,189,189)，镜像 V 后变为 (220,66,189)。参考页为 test/unit/utils/parity/materialx-directional-pixels.html。
- Windows Vulkan 的 MaterialXLoaderPixelsTests 在同步验证下通过，对照了有无切线、两个方向的镜像、单轴缩放、重合 UV 及直接输出的有符号导数。MRT/WGSL 差分也验证了纵向导数的生成代码。

# 2026-12-03 MaterialX 方向光与法线贴图

- 测试归档有两种物理材质，共用一张 sRGB JPEG，第二种增加四象限 PNG 法线贴图。固定上游在 Edge WebGPU 中绘制正面、侧面、上方和背面光照，浏览器复测页为 test/unit/utils/parity/materialx-directional-pixels.html。
- Windows Vulkan 在默认 1 MiB 线程栈和 Khronos 同步验证下通过六组绘制、36 处颜色对照。侧光从右移到左，左下采样点从 RGB (116, 8, 19) 降为黑色，右下从黑色升至 (10, 87, 30)。几何体通过 computeTangents() 提供显式切线。
- 原实现触发 0xC00000FD。栈跟踪显示 NodeBuilder 的综合方法分发在多次嵌套时每层占约 75 KiB。将递归构建方法逐个绑定后，以原链接参数重跑 MaterialXLoaderPixelsTests，通过纹理、透明度、环境光和定向光回归。NodeBuilder 的 build、prebuild 和常规三个差分目标均通过。

# 2026-12-03 ImageBitmap 关闭后的行为

- 固定版 three.js 在 Edge 上测得原型属性、非法接收者、只读宽高、重复关闭和缓存命中行为。关闭后对 WebGL2 的 texImage2D、texSubImage2D 均返回 INVALID_VALUE。Windows Vulkan 匹配两种错误码。
- 独立图像测试通过 12 个用例、86 条断言。共享构建的图像加载、纹理加载和图像工具选定回归通过 19 个用例、107 条断言，传统 Vulkan 托管纹理通过 119 条断言，纹理命令通过 32 个用例、524 条断言。

# 2026-12-03 Sobel 节点图与跨帧采样

- 固定版 TSL 扩展差分的 42 个场景通过，其中 6 个覆盖 Sobel 的构造器、工厂、Pass、取样回调、纹理转换和延迟取值。
- 在两张宽高不同的纹理上，红色纵边、绿色横边和交点的梯度灰度分别为 68、97、119。改变源纹理的透明度时，平坦区域保持黑色，效果输出的 alpha 保持 1。Windows Vulkan 在启用 Khronos 同步验证时通过了两帧共 10 处像素检查。次帧复用同一材质与节点，在下一动画帧绘制，与固定版 Edge WebGPU 的采样位置及结果一致。
- 固定版清单共有 1,251 个模块，审计和五项自测通过。676 个普通源码和扩展模块有对应文件，仍待完整行为验收。

# 2026-12-03 原生 PNG/JPEG 解码与 Vulkan 像素

- 固定版 three.js 在 Edge WebGPU 上读取 MaterialX 归档中半透明 PNG 和不透明 JPEG 的像素。四种材质各取六个位置。Windows Vulkan 的 24 处对照覆盖方向、透明度、sRGB 转线性和中心插值，释放归档后仍可绘制。参考页为 test/unit/utils/parity/materialx-raster-pixels.html。
- 现代路径经 TextureLoader 和 ImageBitmapLoader 加载两行不同颜色的 PNG，对照 16 处输出，覆盖字节、半浮点、浮点纹理以及翻转和预乘。完整 VulkanNodeDrawTests 通过。复测页面为 test/unit/utils/parity/decoded-image-pixels.html。
- 传统路径将相同源分别交给 texImage2D 和 texSubImage2D。Windows Vulkan 的 16 次上传与 Edge WebGL2 逐字节相符，涵盖普通图片的翻转和预乘以及保留 ImageBitmap 解码选项。VulkanManagedTexturesTests 通过 117 条断言，纹理命令回归通过 32 个用例、524 条断言。参考页为 test/unit/utils/parity/webgl-decoded-image-pixels.html。
- 加载器、纹理和 ObjectLoader 的选定回归通过 58 个用例、470 条断言，MaterialX/HDR 的选定扩展回归通过 32 个用例、567 条断言。独立解码测试通过 11 个用例、48 条断言，离线依赖包配置与编译通过。TextureLoader 和 TSL 扩展差分、固定版清单审计及五项审计自测通过。
- 验证范围限于上述像素和用例。目前默认实现同步解码 PNG/JPEG，ICC 转换和位图缩放仍待实现。此阶段的 GPU 对照在 Windows 上完成。

# 2026-12-03 RGBShift 节点图和像素

- 固定版 TSL 扩展的 36 个差分场景通过。RGBShift 新增 7 个场景，比较了 279 个图对象，覆盖普通纹理、Pass、取样回调、转换成渲染纹理，以及在 setup 后替换纹理、UV、位移量或角度的结果。
- 在 3 × 3 纹理上令每个像素的四个通道各不相同，用固定版 WebGPURenderer 取得 48 × 48 参考图的采样值。Windows Vulkan 的 9 处检查覆盖水平、垂直、边界钳制、默认位移、自定义 UV、零位移及中心 alpha，并通过 Khronos 同步验证。

# 2026-12-03 DotScreen 节点图和像素对照

- TSL 扩展探针通过固定版上游的 29 个场景。DotScreen 的四个场景对照 278 个图节点，覆盖类和工厂、默认角度 1.57 和缩放 1、构造器参数，以及 setup 后改变输入、角度和缩放时两个 Fn 闭包的取值时机。
- test/unit/utils/parity/dot-screen-pixels.html 在固定版 WebGPURenderer 上以 48 × 48 目标重取基准，将输入 alpha 存入蓝通道。默认网点三个内部位置的灰度为 88、20、126。旋转 .42、缩放 .19 的三个位置为 127、0、255，零缩放为 51，所有位置蓝通道均为 89。Windows Vulkan 的七处读回通过 Khronos 同步验证。
- 固定版审计检查和五项审计自测通过。1,251 个模块中，267 个自有扩展缺对应文件，674 个普通源码和扩展模块有文件待完整行为验收，290 个渲染器模块和 20 个依赖模块单独跟踪。
- 最终共享构建的完整扩展套件通过 1,447 个用例、40,036 条断言。

# 2026-12-03 MaterialX 归档纹理、环境光和 HDR 像素

- 452 字节的 quadrants.mtlx.zip 经过公开的 loadAsync、LoadingManager 和 HDRLoader 后，在释放归档 URL 后仍能绘制。在固定版 three.js WebGPU 和 Windows Vulkan 的 32 × 32 目标中，取样的左上为蓝、右上为黄、左下为红、右下为绿，中心双线性插值为 RGB (113, 170, 28)，背景为黑。
- 固定版 standard_surface_opacity_only_test.mtlx 在黑底上的白色环境光强度为 0、π、π/2 时，RGB 读回依次为 (0, 0, 0)、(25, 98, 25)、(12, 49, 12)。改成强度 π 的绿光得到 (0, 98, 0)。同一光源跨帧更新，五个内部像素和一个外部像素分别对照。归档及环境光用例均通过 Windows Khronos 同步验证。
- 重新构建后的 HDR、HDRCube、RGBE 和 MaterialXLoader 通过 33 个用例、582 条断言。覆盖同 URL 请求合并、不同 URL 重入、浮点与半浮点六面解码及加载器副本。DataTextureLoader、灯光和节点库相关核心测试通过 23 个用例、169 条断言，包括回调前替换加载器、像素引用身份与 source.version。固定版 DataTextureLoader 和 LightsNode 差分通过。
- 本轮验收集中在 HDR 数据纹理、上述 MaterialX 归档和环境光组合。手工提供的 mipmaps 仍需接入 DataTextureLoader，其他光源、材质和平台的验收见 NEXT-STEPS.md。

# 2026-12-03 MaterialX 从公开加载器到 Vulkan 绘制

- 对固定版 three.js 运行公开加载器和文档的 21 个解析场景，比较了 305 个图节点，覆盖真实的 displacement 与 OpenPBR honey 样本、纹理缓存、UV 方向、材质筛选和错误顺序。上游测试通过 Python minidom 提供 XML 宿主，原生实现使用 Expat。
- 编译注册表在 26 个类别、185 次调用中匹配 4,315 个图节点和三个预期异常。表面映射的 43 个材质场景匹配 225 个图节点。归档差分包含 22 组输入和 99 次资源操作。
- 公开加载与销毁的 3 个用例含 9 个场景、265 条断言，覆盖等待纹理、错误传播与归档资源撤销。FileLoader 的六组传输差分通过。
- Windows Vulkan 通过 Khronos 同步验证。五处采样得到预期节点加法颜色 (64, 128, 191)。上游 standard_surface_opacity_only_test.mtlx 在红色和蓝色背景上均保留约 50% 的背景分量，与手工构造的物理材质一致。带灯光的 PBR、归档图片解码后的纹理像素及其他平台仍待验证。
- 本阶段完整扩展单测通过 1,444 个用例、39,841 条断言。最后调整属性读取和进度回调顺序后，重新链接并通过 MaterialX / XYZLoader 的 16 个用例、329 条断言，Promise / FileLoader 的 15 个用例、126 条断言，以及上述差分和 Vulkan 像素测试。
- 固定版本审计和 5 项审计自测通过。当前 268 个自有扩展缺对应文件，673 个模块有对应文件待行为验收，290 个渲染器模块和 20 个依赖模块另行跟踪。

# 2026-12-03 MaterialX 节点库、共享诊断与 Vulkan 六边形平铺

- 与固定版 three.js 核对节点库全部 105 项的顺序、参数、别名和 usesNode 标志。194 次调用涵盖 7,855 个图节点，并执行两个二维分形噪声循环体。
- 374 份文档的严格接口校验通过。校验器建立后新增的节点类别和替换的 UNKNOWN_INPUT 错误码即时生效。MaterialXLog 的差分另核对条目引用、可重写的 push/filter 与已写条目的保留。
- Windows Vulkan 的 Khronos 同步验证下，在 5 个像素上检查六边形平铺的 11 项输出，包括三组坐标、两轴导数和归一化权重。165 个 RGB8 通道比较通过，最大偏差为 1 个色阶。此用例覆盖平铺模块，其他节点及完整材质绘制仍待验收。
- 完整扩展单测通过 1,441 个用例、39,576 条断言。固定版审计 --check 和 5 项审计自测通过。

# 2026-12-03 MaterialX XML 解析、接口验证与六边形平铺

- 对照固定版 three.js 运行 16 个树遍历场景和 12 个 XML 场景，覆盖注册与挂接顺序、空路径、回调异常、命名空间、实体和混合文本。以 Edge DOMParser 再对照 14 个 XML 场景，其中两份来自上游 examples/materialx。畸形 XML 的错误文档布局因宿主而异，尚未逐项对齐。
- 严格接口验证器核对 373 份输入中的诊断文本和先后顺序。材质工具 190 项检查包括布尔与通道节点、纹理寻址和共享对象。六边形平铺在四组参数下逐节点比较坐标、导数和混合权重的输出图。

# 2026-12-03 OpenXR 设备、会话资源与双眼投影提交

- 以注入的 OpenXR 函数表创建 Vulkan 实例和设备，验证运行时指定的物理设备、版本不兼容、OpenXR 和 Vulkan 两级创建错误，以及实际 Vulkan 像素读回。会话资源测试核对队列、双眼尺寸协商、格式枚举重试、参考空间选择、存续期和八种失败清理路径。
- 公开动画回调在两张真实 Vulkan 图像上分别绘制两眼。Windows 同步验证下，独立读回确认左眼红色、右眼绿色及未获取图像保持原值。测试检查相机姿态、非对称视场、下一帧裁剪面、相对时间戳、过期帧访问与会话退出。投影调度覆盖跳帧、图像等待超时、绘制异常和释放失败后的恢复。在动画回调内请求结束或销毁适配器时，只归还图像并提交空帧，结束帧失败的错误码会传回调用方。
- 固定版 three.js 的 7 组 XR 差分通过。已有外部图像、纹理传输、双眼帧与后端回归通过。本轮 OpenXR 调度由测试替身提供，真实运行时、头显呈现和 Linux/macOS GPU 尚待验收。

# 2026-12-03 MaterialX 标准节点定义与选择

- 755 个标准节点定义、187 个类别和自定义文档定义与固定版 three.js 对照，1,716 项检查通过。覆盖注册表内容和顺序、按类别返回数组的身份、版本、输入和多输出匹配，以及返回定义的浅拷贝。

# 2026-12-03 XR 宿主颜色图像、每眼视图与像素传输

- 在 Windows 上通过公开的 WebGPU XR 会话接口提供两张宿主持有的 24 × 24 双层 VkImage。宿主用自己的命令缓冲读回像素。左右眼图层互换、切换图像、重新获取第一张图像，以及会话退出和渲染器释放后的读回均通过 Vulkan 同步验证。四倍 MSAA 在两眼均产生部分覆盖的边缘像素，换图后上帧图像仍保持原值。
- 场景的 0.25 线性分量直接写入为 64，经 sRGB 全屏转换为 137。固定版 three.js 的输出四边形使用共享正交相机。首次在活动 XR 会话中使用该相机时，顶点在裁剪空间的 z 为 −1，外部输出被清成黑色。先绘制一帧普通画面后，相机投影的 z 为 0，两个颜色层都得到转换结果。相机状态与固定版上游差分一致，两条路径均保留像素回归。
- initRenderTarget() 保留宿主图像。声明 TRANSFER_SRC 后异步读回第二层的全部像素并与独立读回逐字节比较。声明 TRANSFER_DST 后从另一张图像复制到第一层时，目标第二层的字节保持原值。缺少相应用途时读回或复制被拒绝，目标保持原值。宿主读回验证了交还时的颜色附件布局。
- 本机测试使用注入的会话帧源和真实 Vulkan 图像。尚未验证 OpenXR 运行时的交换链交接、真实头显呈现或 Linux/macOS GPU。

# 2026-12-03 现代 XR 会话进入、合成层与退出

- 对照固定版 three.js 的 setSession()，16 个场景中的 420 次宿主和事件调用、71 份异步状态快照一致。覆盖 WebGPU、投影层和基础层，初始化和参考空间请求失败，会话启动或退出抛错，以及活动时传入 null。
- 平面和圆柱合成层对照上游核对了创建参数、绘制顺序、输出颜色节点、回调抛错时的可见状态和两种深度附件的恢复。覆盖 23 条调用记录。
- Windows Vulkan 同步验证通过。测试通过公开会话接口进入基础层，用会话提供的帧回调绘制三个双眼画面，读回并核对了每眼颜色、视口和位移。end 事件恢复原回调及帧源。随后同一渲染器进入 WebGPU 会话，验证绑定收到已初始化的设备、建立双层渲染目标并正常退出。
- 后端测试验证画布上下文缓存与重配、多个渲染器共享的 Vulkan 设备身份及失效处理，外部颜色纹理替换保留 MSAA 附件，释放时由宿主持有的颜色纹理仍然有效。真实 VkImage 接入、头显提交、Linux 和 macOS GPU 验收仍待完成。

# 2026-12-03 现代 XR 控制器、逐帧更新和双眼绘制

- 固定版 three.js 差分通过 65 项管理器观测和 28 个控制器场景，覆盖输入源槽位、射线和握把空间、手部关节、速度、失去跟踪后的回退、捏合及共享 move 事件。
- 3 个活动相机场景核对了矩阵和更新顺序，17 项观测核对了 XRRenderTarget 和渲染器重置行为。24 个逐帧场景覆盖 152 次回调和提供者调用及 5 条异常路径，包括控制器更新、用户回调、平面检测及当前帧清理的顺序。
- Windows Vulkan 同步验证下，注入 XR 帧并从离屏目标读回三帧。首帧的左右眼分别为红色和绿色，交换视口后颜色随视口互换，单独平移右眼后只有右眼图像移动。
- 固定版本审计及 5 项审计自测通过。290 项 Vulkan 映射中，209 项有同路径 C++ 文件。公开会话的异步进入与退出、向真实头显提交交换链图像，以及 Linux 和 macOS GPU 验收仍待完成。

# 2026-12-03 现代 XRManager 的相机、配置与纹理绑定

- 从公开 WebGPURenderer 入口创建两个管理器，对照固定版 three.js 的 64 项观测通过。验证覆盖无会话时的默认值、独立相机与视口、参考空间身份、事件派发，以及请求 multiview 后初始状态仍为关闭。
- 注入纹理绑定接口，对照 47 条调用记录。遇到相同 GPU 纹理时复用结果，更换纹理时重新绑定。提供者抛错后仍然解绑，相同错误只发出一次警告。无会话时释放 XR 资源返回 undefined。
- Windows 原生动画循环像素回归和 Vulkan 节点绘制套件通过同步验证。真实头显呈现、会话生命周期和 Linux/macOS GPU 验收待做。固定版本审计的 290 项 Vulkan 映射中已有 207 项具备同路径 C++ 文件，5 项审计自测通过。

# 2026-12-03 现代 Renderer 动画循环与原生帧调度

- 公开的 setAnimationLoop 和 getAnimationLoop 在固定版 three.js 的 19 个事件上结果一致，覆盖首次初始化、两个待安装的回调、已初始化时的即时替换与错误传播。Animation 管理器的 27 个事件差分通过。
- Windows 原生帧调度测试验证多个上下文共享帧时间戳、同帧取消、下一帧预约及关闭单个上下文。NodeFrame 的 1,673 个行为场景与 8 个垃圾回收快照差分通过。
- Windows Vulkan 同步验证通过，连续两帧分别读回红色和绿色。清除用户回调后内部帧继续更新，等待 dispose 完成后停止。外部帧源传入的时间戳和 XR 帧原样到达回调。
- 析构回归覆盖两个外部帧源使用相同编号以及多次 start。修复前原帧源仍留着请求，修复后两个帧源上的渲染器请求均已取消，其他调用方的请求保留。节点绘制、反向深度、计算、输出目标及 5 项审计自测也已通过。

# 2026-12-03 现代 Renderer 异步释放与共享 Vulkan 设备

- 与固定版 three.js 的差分通过。Info 覆盖 161 组纹理内存估算与 40 步绘制和资源操作。Animation 在指定帧上下文下的 27 个事件与上游一致。
- CPU 生命周期回归验证初始化前同步重置、初始化或后端未完成时的目标选择、拒绝值身份、管理器和输出目标的释放顺序、重复调用以及成功后保留初始化标记。
- Windows Vulkan 同步验证通过。两个渲染器从同一目标与存储缓冲区提交四个异步读回。释放第一个后，它的两项读取被拒绝，另一方读回灰度 191 和整数 29，并可重绘为灰度 64。独占管线释放后共享管线仍可用，最后一个使用者释放后计数回到基线。
- GPU 回归验证了创建者先释放时借用方仍可渲染、最后一个借用方释放设备、C++ 包装器直接析构，以及场景回调中拒绝同步销毁正在使用的后端。节点绘制、反向深度、计算回归与 5 项审计自测通过。默认原生帧调度、Linux 和 macOS 验收待做。

# 2026-12-03 现代 Vulkan 帧缓冲复制与渲染目标初始化

- 固定版 three.js 的探针运行 `Renderer._renderScene()`、`copyFramebufferToTexture()` 和 WebGPU 后端，通过命令记录器核对了 8 次复制。相同配置的两个目标 A、B 复用上下文，进入 B 的场景回调时仍从 A 读取，渲染结束后从 B 读取。新配置的首次场景回调从屏幕读取。普通复制读取源纹理的第 0 层和 mip 0，三层 ArrayCamera 的延迟复制依次读取源层 0、1、2。
- Windows Vulkan 输出目标像素测试覆盖三处调用。场景回调临时选中半浮点目标后，复制结果为上次目标的红色，FramebufferTexture.type 取临时选中目标的 HalfFloatType。物体回调在绘制前读到当前目标的蓝色，绘制结束后复制得到绿色。首次使用双颜色附件配置的场景回调读到黄色屏幕。
- 深度复制测试在上一帧渲染 mip 1 后替换目标的公开 depthTexture。将基础 mip 的副本、场景回调复制的原隐式 mip 1 深度纹理、替换纹理分别采样至 RGB，Windows GPU 实际读回 (64, 159, 223)。以上颜色与深度用例已通过 Khronos 同步验证。
- 上游 `initRenderTarget(A)` 探针核对了初始化前的异常、成功后返回 undefined，以及 B、face 3、mip 2 的选择保持不变。C++ 公开方法与托管对象入口已接入，共用 mip 0 的颜色和深度附件更新 RenderContext 并调用后端。
- Windows 回归将目标标为 3×2，给它两个 9×5 的颜色附件。初始化后、首次绘制前，第二个附件的像素 (8, 4) 可以读回。重复初始化保留附件版本、隐式深度纹理和目标计数。物体回调中初始化 7×3 纯深度附件后，原目标第 1 层的灰度读回 191。三个测试目标释放后，计数恢复原值。

# 2026-12-03 现代 Vulkan 渲染上下文、分组裁剪与隐式深度纹理

- 与固定版 three.js 对拍 RenderContext 的默认值、28 组附件哈希、25 次缓存操作和 15 个裁剪场景。比较覆盖嵌套上下文、缓存释放、平面身份和变换后的系数。
- Windows 输出目标像素测试核对场景与物体回调读取的上下文、内外层目标及视口的恢复，并从 GPU 读回平面改变、相机移动、裁剪禁用、并集和交集后的结果。
- 两个目标和两个 mip 的隐式深度纹理采样读回 RGB (64, 128, 191)。重写基础 mip 后读回 (32, 128, 191)，调整第一个目标尺寸后读回 (128, 223, 191)。数组目标第 2 层在 mip 1 读回预期绿色。
- 输出目标、反向深度以及完整的 VulkanNodeDrawTests --validation 均在 Windows 通过 Khronos 同步验证。固定版本移植审计与 5 项审计自测通过。

# 2026-12-03 TSL boxBlur 与现代 Vulkan 数组输出

- 新增原生 boxBlur，验证采样半径、间隔、二维循环、纹理输入转换和预乘透明度。扩展差分探针对固定版 three.js 的 25 个场景全部通过，其中 5 个覆盖 boxBlur。9 个新增的 Vulkan 像素断言通过。
- ArrayCamera 绘制三个图层，首帧 sRGB 灰度读回 137、188、225，切换各子相机的可见物体后读回 188、225、137。测试同时检查输出目标身份、活动层恢复、输出四边形复用及释放。两个像素测试均在 Windows GPU 上通过 Khronos 同步验证。
- 固定版本审计和 5 项审计自测通过。1,251 项中有 279 个自有扩展缺文件，662 项已有实现待完整行为验收，290 项 Vulkan 映射待补齐或验收，20 项第三方依赖待验收。Linux 和 macOS 尚待验证。下一步对齐现代渲染上下文的缓存与回调重入行为。

# 2026-12-03 现代 Vulkan 二维输出目标

- 实现原生 CanvasTarget、输出目标选择以及内部线性 RGBA16F 目标的缓存、调整尺寸与释放。先在线性目标绘制，再用输出四边形执行色调映射和色彩空间转换。
- Windows Vulkan 像素回读覆盖线性灰 0.25 在普通目标的 64 和 sRGB 输出的 137、四象限方向、自定义输出、清屏、连续两帧透明混合，以及曝光从 2 调到 3 后的 188 和 225。画布像素比变化、视口、裁剪和缓存释放通过状态检查。输出像素、原有节点绘制及反向深度回归均通过 Khronos 同步验证。
- 数组输出、XR、全部色调映射模式及其他操作系统仍需验收。移植清单包含 1,251 项，缺文件的自有扩展 280 个。

# 2026-12-03 TSL hashBlur

- 新增原生 hashBlur，移植默认采样、循环偏移和预乘透明度处理。WGSL 为浮点取模生成与固定上游一致的 floor 公式。
- 新增 5 个差分场景和 4 个 Vulkan 像素断言。20 个扩展差分场景全部通过，Windows GPU 像素回读通过同步验证。固定版审计剩余 280 个自有扩展缺少文件。

# 2026-12-03 三个 TSL 显示扩展

- 15 个场景的 C++ 输出与固定版 three.js 一致，其中 8 个覆盖 circle、motionBlur 和 lensDirt 的默认值、显式参数、运动模糊的循环及纹理输入转换。
- Vulkan 绘制通过 8 个像素断言，覆盖圆的中心、过渡和外缘，运动模糊的采样位置和累加归一化，以及 4:1 污渍纹理的裁切、逐通道强度和暗区遮罩。Windows GPU 上的 Khronos 同步验证通过。

# 2026-12-03 现代 Vulkan 反向深度

- Windows RTX 3070 Laptop GPU 像素覆盖普通相机与 ArrayCamera、八种比较、关闭深度测试时写入深度、正负多边形偏移，以及默认和离屏目标的深度与深度模板复制。模式切换后比较已有和新建材质，分别从绘制回调内与回调外复制，检查 mip 选择、格式不匹配时保留目标内容、调整尺寸后的重新分配。独立的排序测试比较不透明和透明物体的最终像素。
- 启用原生 ESSL 和 Tint 的构建通过。9 项 Vulkan 定向 CTest 全部通过，反向深度和常规节点绘制均通过 Khronos 同步验证。固定版移植清单检查与 5 项审计自测通过。

# 2026-12-01 默认帧缓冲模板附件

- Windows Vulkan 节点绘制通过 Khronos 同步验证。GPU 像素覆盖引用值、读写掩码、手动和自动模板清除、保留颜色和深度，以及分别读取打包复制后的深度和模板。首次绘制前和改变默认帧缓冲尺寸后，复制都将目的纹理中预填的深度和模板覆盖为零。
- 传统渲染目标回归通过 293 个断言，共执行 82 次绘制。模板掩码清除和打包纹理上传均通过同步验证。纹理复制、目标生命周期和固定版移植审计通过。D32S8 回退取决于设备格式能力，尚无强制选择这一格式的运行记录。

# 2026-12-01 现代 Vulkan 首次离屏深度初始化

- Windows GPU 像素覆盖关闭 autoClear 或 autoClearDepth 后的首绘，验证自定义清除深度、后续绘制保存深度、手动颜色清除、dispose 和 resize。节点绘制通过 Khronos 同步验证。
- 固定版移植审计通过。

# 2026-12-01 现代 Vulkan 清除接口

- Windows Vulkan 节点绘制通过 Khronos 同步验证。GPU 像素检查覆盖默认帧缓冲、颜色和深度的独立保留、MRT 次级附件的清除值、MSAA 清除解析到指定数组层。验证了异步初始化、初始化前拒绝及反向深度的清除值。
- 固定版移植审计通过。现代路径的模板清除仍待像素验收。

# 2026-12-01 现代 Vulkan 首次深度复制

- Vulkan GPU 像素验证首次渲染前复制默认颜色和两次默认深度。两张深度纹理均采样为零。关闭自动清除时零深度遮挡绘制，恢复自动清除后绘制可见。
- 节点绘制通过 Khronos 同步验证。传统 Vulkan 绘制、托管纹理复制、渲染目标生命周期和固定版移植审计通过。

# 2026-12-01 现代 Vulkan 默认深度格式

- Windows GPU 像素验证默认帧缓冲、隐式离屏附件和显式默认 DepthTexture 复用同一个复制目标。分别从默认帧缓冲和显式离屏目标开始分配。depth32float 格式不匹配时保留目的纹理内容。
- 节点绘制和计算通过 Khronos 同步验证。传统 Vulkan 绘制、目标纹理、托管深度纹理、渲染目标生命周期及固定版移植审计通过。

# 2026-12-01 现代 Vulkan 分层 MSAA 深度复制

- Windows GPU 像素验证四倍 MSAA 目标的深度测试与主单采样数组独立。写入主数组第 0 层后，普通复制读取第 0 层，ArrayCamera 回放读取当前层。覆盖 WGSL 采样、隐式深度的 24 位格式和采样数不匹配。
- 节点绘制与计算通过 Khronos 同步验证。渲染目标生命周期回归和固定版移植审计通过。

# 2026-12-01 现代 Vulkan 分层 MSAA 颜色保留

- Windows Vulkan GPU 像素验证四倍 MSAA 的数组层 1、2 和立方体面 3、5。关闭颜色解析写入各层，更新深度纹理后关闭自动清除，再恢复解析并读回原来的颜色。
- 节点绘制通过 Khronos 同步验证，渲染目标生命周期回归通过。

# 2026-12-01 现代 Vulkan 跨目标深度复制

- Windows GPU 像素覆盖单采样和四倍 MSAA 的跨目标深度复制。复制后关闭自动清除，验证已写深度遮挡、清除区域通过深度测试、源深度不受影响，以及同一附件拒绝自复制。
- 验证首次渲染前采样目标深度纹理，以及四倍深度纹理更新后新附件仍保留复制的深度和原有颜色。通过 Khronos 同步验证、节点绘制与计算、传统纹理复制和定向回归。

# 2026-12-01 现代 Vulkan 四倍深度复制

- Windows GPU 验证四倍 MSAA 的二维深度附件整幅复制，以及切换到单采样输出后通过 WGSL 读取指定样本。像素检查覆盖已写深度、清除深度和未被覆盖的单采样副本。
- 采样数不匹配或只复制部分区域时拒绝请求，之后的整幅复制成功。Khronos 同步验证、Vulkan 绘制和计算、传统纹理复制、相机节点和渲染目标的定向回归通过。

# 2026-12-01 Octree 和 TSL 扩展

- 固定版差分覆盖 Octree 的递归分割、候选顺序、球体和胶囊碰撞、射线、图层过滤及世界变换。
- 固定版差分覆盖 curlNoise、voronoiNoise、Sepia、BleachBypass、GroundedSkybox、Raymarching 和 SoftParticles 的 18 个节点图与控制流场景。Vulkan 像素待验收。
- 三项定向 CTest 和 1,251 项移植审计通过。

# 2026-12-01 现代 Vulkan 帧缓冲复制

- Windows GPU 像素覆盖默认帧缓冲的颜色与深度复制、矩形取整、分层 ArrayCamera 的复制顺序，以及四倍 MSAA 颜色解析和复制后的 mip 采样。
- Khronos 同步验证、节点计算、传统纹理复制、渲染目标生命周期和 MRT 节点差分通过。

# 2026-12-01 现代 Vulkan RenderTarget3D

- Windows Vulkan GPU 验证不同 mip 和 Z 切片的绘制、多个颜色附件、mip 0 的异步切片读回，以及通过 WGSL 采样已绘制的非零 mip。覆盖切片越界、默认共享深度及调整目标尺寸。
- 固定版差分覆盖构造默认值、选项、颜色附件类型与归属，以及克隆后的独立缩放。节点绘制和计算通过 Khronos 同步验证。MRT 节点差分、传统渲染目标生命周期和 1,251 项移植审计通过。

# 2026-12-01 现代 Vulkan ArrayCamera 分层深度

- Windows Vulkan GPU 像素覆盖隐式和显式深度数组的单采样及四倍 MSAA。验证逐层颜色、图层过滤、cameraIndex、目标视口、空视图清除、关闭自动清除时逐层保留深度，以及原来所选层和未寻址层的内容。
- 单采样显式深度数组支持按层读取和比较采样。验证自动生成的颜色 mip 包含两个已绘制层的结果。
- 节点绘制和计算通过 Khronos 同步验证。相机节点差分与生命周期、MRT 节点差分、传统渲染目标生命周期及 1,251 项移植审计通过。

# 2026-12-01 现代 Vulkan ArrayCamera 同目标绘制

- Windows GPU 像素覆盖两个子相机的独立视口、视图矩阵、TSL 相机索引、位置和视口 uniform 数组。验证同次渲染中第二个对象重新构建程序后的相机位置、相机移动后的更新，以及下一次普通渲染的视口。
- 验证主相机传入对象回调且每个对象只调用一次、子相机图层过滤、视锥并集裁剪和逐视图绘制统计。
- Vulkan 节点绘制和计算通过 Khronos 同步验证。相机节点差分与生命周期、MRT 节点差分、传统渲染目标生命周期和 1,251 项移植审计通过。

# 2026-12-01 现代 Vulkan 分层 MSAA 与显式深度 mip

- Windows GPU 验证四倍 MSAA 数组层及立方体面的颜色解析、按层读回、节点采样、MRT 逐附件输出和关闭解析后的内容保留。验证各层共享深度及独立深度。
- 显式深度纹理与固定版行为对照。16×12 目标的 mip 1 首次分配 8×6 深度。切回不匹配的 mip 0 会被拒绝。调整为 32×20 后在 mip 2 分配 8×5 深度，原纹理对象保留。像素测试读取了写入值和清除值，并核对两次分配的 version 增量。
- 节点绘制和计算通过 Khronos 同步验证。传统渲染目标、传统 MRT、固定版 MRT 节点差分和 1,251 项移植审计通过。

# 2026-12-01 现代 Vulkan 数组与立方体目标及 MSAA 附件丢弃

- Windows GPU 验证数组层和立方体面的独立颜色、数组 mip 1 采样、按层读取 mip 0 和 WebGPU 立方体方向。关闭自动清除时验证同 mip 的隐式深度共享与按层独立深度。
- 验证关闭自动清除后的四倍 MSAA 颜色和深度保留、强制清除、空场景及丢弃前颜色解析。单采样不受存储标志影响。模板丢弃通过同步验证，尚无单独的模板像素断言。
- Vulkan 节点绘制、计算及 Khronos 同步验证通过。传统多渲染目标、传统渲染目标和固定版 MRT 节点差分通过。1,251 项移植审计通过。

# 2026-12-01 现代 Vulkan 纹理 gather

- Windows GPU 绘制和计算验证最近邻 RGBA8 的绿色通道及单采样深度比较的四个分量。节点绘制还验证四倍 MSAA 深度的分量顺序及边界钳制。
- 固定版 WGSL 探针的 10 个 Tint 编译用例通过。重建后的节点绘制和计算通过 Khronos Vulkan 同步验证，MRT 节点差分、传统渲染目标回归及 1,251 项移植审计通过。

# 2026-12-01 现代 Vulkan 四倍 MSAA 深度纹理

- 二维目标直接将四倍多采样深度图像绑定为 Vulkan 深度附件和 WGSL 纹理。Windows 像素测试覆盖普通 TSL 采样、整数坐标读取、图元深度和清除值，关闭颜色解析时仍可读取深度。
- Khronos Vulkan 同步验证、4 项定向 CTest 和移植审计通过。数组、立方体、非零 mip 和丢弃多采样附件仍待实现。

# 2026-12-01 现代 Vulkan 二维渲染目标深度纹理

- Windows Vulkan 像素验证单采样二维目标在 mip 0 写入显式 DepthTexture，TSL 普通采样和 LessEqualCompare 的通过、失败、等值比较均与预期相符。
- 验证目标调整尺寸后使用新深度，并在关闭自动清除时更换深度附件后保留已有颜色。Khronos Vulkan 同步验证、另外 5 项定向 CTest 和 1,251 项移植审计通过。

# 2026-12-01 现代 Vulkan 二维渲染目标 mip

- Windows GPU 像素验证单采样非零 mip 绘制、视口缩放、深度遮挡和 TSL 采样。异步像素读回固定使用 mip 0。
- 关闭自动生成时保留指定 mip 的绘制结果。开启时从 mip 0 重新生成下级 mip。6 项定向 CTest、Khronos Vulkan 同步验证和 1,251 项移植审计通过。

# 2026-12-01 现代 Vulkan MRT 混合常量

- Windows GPU 像素验证附件使用同一渲染通道内之前绘制设置的 RGB 和 Alpha 混合常量。覆盖零顶点绘制更新常量以及下一次 render 重置。
- 5 项定向 CTest、Khronos Vulkan 同步验证和 1,251 项移植审计通过。现代 framebuffer 复制重开渲染通道仍待移植。

# 2026-12-01 现代 Vulkan MRT 逐附件混合

- Windows GPU 像素验证主附件继承材质混合、辅助附件默认关闭混合，并验证显式修改辅助附件混合后更新管线。
- 固定版差分覆盖 BlendMode 的默认值、复制、克隆以及 MRT 默认模式共享。5 项定向 CTest、Khronos Vulkan 同步验证和 1,251 项移植审计通过。
- 同一渲染通道内的混合常量跨绘制继承待实现。

# 2026-12-01 现代 Vulkan 多渲染目标

- Windows GPU 验证单采样和四倍 MSAA 的两个具名颜色附件。按索引异步读回各附件，验证纹理名称映射、非对称区域坐标、具名清除色和切回默认帧缓冲。
- 固定版差分验证 WGSL 输出位置、忽略未匹配名称和合并时右侧覆盖。5 项定向 CTest、Khronos Vulkan 同步验证和 1,251 项审计通过。


# 2026-12-01 Vulkan 图形着色器读取存储纹理

- Windows GPU 像素验证顶点和片元从存储纹理的 mip 1 读取同一计算结果。重新计算后，网格位置和片元颜色随之更新。片元写入存储纹理被拒绝。
- 固定版差分检查两个图形阶段的只读 WGSL 存储绑定与 textureLoad。五项定向 CTest、Khronos Vulkan 同步验证和 1,251 项移植审计通过。


# 2026-12-01 Vulkan 三维和数组存储纹理

- Windows GPU 验证 5×3×4 的三维纹理和二维数组纹理在不同切片及层上的计算写入、存储读取和片元采样。显式 mip 1 缩小三维深度并保留数组层数，越界 mip 绑定被拒绝。数组自动 mip 更新对各层独立执行，覆盖只读存储访问触发更新。
- 固定版差分验证 Storage3DTexture 和 StorageArrayTexture 的默认属性、尺寸变更、dispose 事件、克隆及 StorageTexture3DNode 的行为。五项定向 CTest、Khronos 同步验证和 1,251 项移植审计通过。


# 2026-12-01 Vulkan 32 位整数存储纹理

- Windows GPU 验证 r32sint、rg32sint、rgba32sint、r32uint、rg32uint、rgba32uint 的计算写入、存储读取和普通采样。整数读回逐分量匹配，覆盖负值和超过 2²⁴ 的值。采样会拒绝与纹理声明分量类型不符的 internalFormat。
- 固定版差分对照 12 种 format 与 type 组合的节点类型和 WGSL 存储绑定。四项定向 CTest、Khronos 同步验证和 1,251 项移植审计通过。


# 2026-12-01 Vulkan 浮点和有符号归一化存储纹理

- Windows GPU 测试覆盖 rgba8snorm、rgba16float、rgba32float、rg32float 和 r32float 的计算写入与读回，验证负值、超出 1 的浮点值和单通道到 vec4 的转换。另验证 rgba32float 的片元采样，以及 internalFormat 与着色器格式不匹配时拒绝绑定。
- 六种格式与固定版 WebGPUTextureUtils.getFormat() 对照一致。四项定向 CTest、节点绘制的 Khronos 同步验证和 1,251 项审计通过。

# 2026-12-01 Vulkan 存储纹理的显式 mip 绑定

- Windows Vulkan 像素检查验证二维线性 RGBA8 StorageTexture 的 mip 0 与 mip 1 分别写入及绘制采样。关闭自动更新时，两级内容独立。一次 TSL dispatch 通过两个绑定读取同一纹理的两个 mip，并拒绝未分配的级别。
- 三项 Vulkan CTest、固定版 StorageTextureNode 对照和 Khronos 同步验证通过。固定版 1,251 项审计通过。

# 2026-12-01 Vulkan 计算缓冲区异步读回

- Windows 三项 Vulkan CTest 和 Khronos 同步验证通过，覆盖 TSL 计算、底层计算和节点绘制。GPU 测试验证两次计算写入之间各自的读回结果、偏移和长度、目标复用、重复映射拒绝、释放和销毁取消、释放重入及失败后重试。
- 验证了 ReadbackBuffer 释放后分离既有 ArrayBuffer 和视图，分离的直接目标拒绝为 TypeError。原生数组生命周期及 9 个 TypedArray 用例共 97 条断言通过。固定版 1,251 项审计通过。

# 2026-12-01 Vulkan 存储纹理计算与绘制

- Windows 通过 WebGPURenderer.compute() 写入二维线性 RGBA8 StorageTexture，再由 WebGPURenderer.render() 采样并验证像素。覆盖重复写入、toReadOnly() 后读回存储缓冲、相同尺寸保留内容、改尺寸触发 dispose 后重建。
- GPU 验证覆盖计算线性采样、自动生成 mip 1 及再次写入后更新 mip 1。六项定向 CTest、固定版 three.js 的 WGSL 对照、Khronos Vulkan 同步验证及 1,251 项审计通过。

# 2026-12-01 Vulkan 节点纹理采样

- Windows 像素测试覆盖二维 RGBA8 DataTexture 的 map UV、行方向、flipY、按版本上传、onUpdate、dispose 后重建、显式 textureLoad 坐标、纹理替换和 sRGB 线性解码。
- 现代绘制、两项计算、传统绘制、采样器和 MRT 共六项定向 CTest 通过。节点纹理绘制通过 Khronos Vulkan 同步验证。固定版 1,251 项审计通过。

# 2026-12-01 Vulkan 节点材质绘制

- Windows 通过 WebGPURenderer.render() 绘制两个 MeshBasicNodeMaterial 网格。像素验证覆盖 fragmentNode 颜色、背景、相机与物体矩阵、深度遮挡，以及 positionNode 的 uniform 改值后移动网格。
- 原生绘制、TSL 计算、底层 Vulkan 计算、Win32 呈现、传统绘制及 MRT 六项定向 CTest 通过。节点绘制通过 Khronos Vulkan 同步验证。
- 固定版审计仍为 1,251 项，扩展缺失 292 项。现代路径目前按对象提交绘制，节点纹理、输出转换、MRT 和完整材质仍待接入。

# 2026-12-01 TSL 执行 Vulkan 存储缓冲计算

- 测试从 WebGPURenderer.compute() 执行原生 TSL Fn，经过 WGSL 生成、Tint 编译、Vulkan 调度和异步读回。修改同一节点的 count（10→5）后，只更新前五项，复用 Vulkan 管线，onInit 仅调用一次。还覆盖部分读回到已有 ArrayBuffer。
- 固定版 three.js 对照验证了节点生成的边界判断、动态 count uniform 和 NodeBuilder 状态复用。四项定向 CTest 通过。原生 TSL、底层 Vulkan 计算和 Win32 呈现均通过 Khronos Vulkan 同步验证。
- 固定版审计通过，共 1,251 项，扩展缺失 292 项，AST 解析错误为 0。节点纹理计算、subgroup、ReadbackBuffer 映射生命周期及现代绘制待验收。

# 2026-12-01 Vulkan 存储缓冲计算

- 3 项定向 CTest 通过。Vulkan 计算和 Win32 呈现均通过 Khronos Vulkan 同步验证。
- GPU 验证覆盖直接调度、按调用数调度、尾部保护、重复写入、局部上传、部分读回、释放后重新绑定，以及 GPU 生成动态间接参数后直接调度。
- 测试使用 glslang 编译手写 GLSL。现代 Renderer 和 TSL 的端到端验证待接入。固定版审计通过，共 1,251 项，扩展缺失 292 项，AST 解析错误为 0。

# 2026-12-01 Win32 Vulkan 窗口呈现

- CTest 的 Win32 窗口测试通过。Win32 窗口和 EffectComposer 两项测试均通过 Khronos Vulkan 同步验证。日志位于 D:/Temp/surui/threecpp-win32-presentation-vvl.log 和 D:/Temp/surui/threecpp-win32-effect-composer-vvl.log。
- 窗口测试覆盖连续呈现、大小变化、最小化与恢复、离屏目标绑定和窗口所有权。读取的是渲染器帧缓冲，未采样桌面合成后的像素。
- 当前要求交换链支持 TRANSFER_DST。Linux 和 macOS 的窗口呈现待实现。固定版审计通过，共 1,251 项，扩展缺失 292 项，AST 解析错误为 0。

# 2026-12-01 传统 Vulkan 的环境遮蔽、轮廓和屏幕空间反射

- 固定版后处理差分共 1,169 条，本轮新增 751 条。覆盖 GTAO、Outline、SAO、SSAO、SSR 的渲染顺序、选项、目标切换、状态恢复及资源释放。
- Windows Vulkan 像素检查通过 Khronos 验证层。覆盖三个遮蔽 Pass 的深度和法线绘制、GTAO 从外部深度重建法线、Outline 两种相机的可见与遮挡边、SSR 选择性遮罩及两块倾斜平面之间的绿色反射。
- 10 项定向 CTest 通过，包括 8,029 条着色器差分。固定版审计共 1,251 项，扩展缺失 292 项，AST 解析错误为 0。日志位于 D:/Temp/surui/threecpp-five-passes-ctest.log 和 D:/Temp/surui/threecpp-ao-final-vvl.log。

# 2026-12-01 传统 Vulkan 的 SMAA、SSAA、TAA 和 UnrealBloom

- 418 条后处理差分记录与固定版 three.js 一致，本轮新增 188 条，覆盖相机抖动、采样权重、材质和目标顺序、清屏状态及资源释放。
- Windows Vulkan 像素检查通过 Khronos 验证层。覆盖 SMAA 斜边混合、SSAA 部分像素覆盖、TAA 跨帧混色及累积上限、UnrealBloom 亮度阈值。SMAA 的 RGBA8 查找表与独立解码的参考散列一致。
- Vulkan 的普通图片上传支持原生 RGBA8 图片记录的 6 参数 texImage2D 和 7 参数 texSubImage2D。命令测试覆盖尺寸、字节范围和翻转、预乘标记的传递。
- 12 项 CTest 通过。审计共 1,251 项，扩展缺失 297 项，AST 解析错误为 0。日志位于 D:/Temp/surui/threecpp-four-passes-ctest.log 和 threecpp-four-passes-vvl.log。

# 2026-12-01 传统 Vulkan 的景深、立方体贴图、故障、LUT 和像素化

- 230 条后处理差分记录与固定版 three.js 一致，本轮新增 93 条。覆盖深度和法线覆盖材质、LUT 的纹理身份缓存、故障随机数顺序、立方体贴图的相机朝向、目标尺寸及资源释放。
- Windows Vulkan 像素检查覆盖 Bokeh 合焦和离焦、旋转相机选择相反的立方体面、Glitch 强效果和旁路、3D LUT 插值和透明度保留、低分辨率块及深度边缘。Bokeh 测试把近裁剪面放在更靠近焦平面的位置，以减小上游半浮点深度附件的量化误差。
- 9 项 CTest 和 Khronos Vulkan 验证层检查通过。审计共 1,251 项，扩展缺失 301 项，AST 解析错误为 0。日志位于 D:/Temp/surui/threecpp-postprocessing-depth-ctest.log 和 threecpp-postprocessing-depth-vvl-final.log。

# 2026-12-01 传统 Vulkan 的叠加、残影、半色调与过渡

- 137 条后处理差分记录与固定版 three.js 一致，本轮新增 56 条。
- Windows Vulkan 像素检查覆盖模板内 Bloom 叠加、Afterimage 三帧衰减与缓冲交换、Halftone 灰阶与透传、双场景过渡的纹理与无纹理混合。Khronos 验证层检查通过。
- 8 项 CTest 通过。审计共 1,251 项，扩展缺失 306 项，AST 解析错误为 0。日志位于 D:/Temp/surui/threecpp-postprocessing-temporal-ctest.log 和 threecpp-postprocessing-temporal-vvl.log。

# 2026-12-01 传统 Vulkan 后处理的输出与效果验证

- 相对于固定版 three.js 的 81 条差分记录通过。覆盖七个 Pass 的初始属性、选项和着色器 uniform、目标尺寸与切换、命令顺序和资源释放。
- Windows Vulkan 验证层检查通过。新增像素检查覆盖 HDR 曝光、线性和 sRGB 输出切换，以及 SavePass、ClearPass、TexturePass、FilmPass、FXAAPass 和 DotScreenPass 组合。
- 6 项 CTest 通过，包括传统 MRT 和 ESSL 输入输出接口回归。日志位于 D:/Temp/surui/threecpp-postprocessing-passes-ctest.log 和 threecpp-postprocessing-passes-vvl.log。

# 2026-12-01 传统 Vulkan 后处理验证

- EffectComposer 与固定版 three.js 的 37 条行为记录一致，覆盖 Pass 顺序、尺寸、缓冲交换、定时、目标恢复和资源释放。
- Windows GPU 验证覆盖无遮挡、普通和反向模板遮罩，三个场景均通过 Khronos Vulkan 验证层检查。额外的 ESSL 测试确认仅声明的用户输入不会出现在 Vulkan 顶点与片段接口。
- 7 项定向 CTest 通过。固定版审计共 1,251 项，AST 解析错误为 0。日志位于 D:/Temp/surui/threecpp-effect-composer-ctest-final.log、threecpp-effect-composer-validation.log 和 threecpp-effect-composer-essl.log。

# 2026-12-01 传统 Vulkan 直接绘制 3D 纹理切片验证

- Windows 构建及纹理复制、异步读回、渲染目标和 MRT 四项 GPU CTest 通过。WebGL3DRenderTarget 测试验证非零 mip 和切片、裁剪清除与绘制、绑定 FBO 读回、同一 mip 的两个独立 MRT 输出，以及相邻切片和基础 mip 保留。
- 在进程内指定 Khronos Vulkan 验证层 1.4.369 的路径，并隔离机器上的隐式层。纹理复制整组和 3D 绘制同步验证通过。固定上游审计为 1,251 项，AST 解析错误为 0。
- 日志位于 D:/Temp/surui/threecpp-volume-draw-ctest-final.log、threecpp-volume-draw-validation-suite.log 和 threecpp-volume-draw-sync-validation.log。

# 2026-12-01 传统 Vulkan 的 3D 与数组纹理复制验证

- Windows 构建通过。纹理复制、异步读回、渲染目标及 MRT 四项 GPU CTest 通过。GPU 像素检查覆盖非零 mip、双向 RG8/RGBA8 转换和缩放、水平翻转及 CopyTexSubImage3D。相邻层、基础 mip 和目标矩形外的像素均保留。当前环境未启用 Vulkan 验证层。
- 固定上游渲染器场景、纹理差分和纹理命令测试通过。固定版审计通过，共 1,251 项，AST 解析错误为 0。
- 日志位于 D:/Temp/surui/threecpp-volume-array-build.log、threecpp-volume-array-regression.log、threecpp-volume-array-textures-parity.log 和 threecpp-volume-array-texture-final.log。

# 2026-12-01 传统 Vulkan 帧缓冲复制格式验证

- Windows 构建通过，8 项定向 CTest 通过，其中 4 项使用 GPU。纹理命令共 31 个用例和 507 条断言。
- GPU 检查 2D 与 3D 的合法分量裁减、错误格式保留像素、默认帧缓冲两种 alpha 模式。命令测试另检查位宽、整数符号、浮点位宽、所选附件、反馈和多采样拒绝。
- 固定上游渲染器与纹理差分通过。审计仍为 1,251 项，解析错误为 0。当前环境缺少 Vulkan 验证层。
- 日志位于 D:/Temp/surui/threecpp-copy-formats-build.log、threecpp-copy-formats-regression.log、threecpp-copy-formats-unit.log 和 threecpp-copy-formats-targets.log。

# 2026-12-01 传统 Vulkan 3D 纹理的 mip 切片验证

- Windows 构建通过，纹理复制和异步读回两组 GPU CTest 均通过。新增像素检查覆盖 mip 1 多切片复制、同一 mip 跨切片、未覆盖 texel 和基础 mip 保留。
- 审计仍为 1,251 项，0 项 AST 解析错误。尝试启用 Vulkan 验证层时，当前环境未安装该层。
- 日志位于 D:/Temp/surui/threecpp-volume-blit-build.log 和 threecpp-volume-blit-regression.log。

# 2026-12-01 传统 Vulkan 异步像素读回

- Windows 构建和 16 项定向 CTest 通过，其中 10 项使用 GPU。新增像素测试覆盖 MRT 附件选择、Promise 返回原始数组、并发传输、源目标销毁、默认帧缓冲首次绘制、像素打包和越界字节保留。
- 固定版本的渲染器场景及缓冲命令差分均通过。重新生成的 C++ 文件逐字节一致。审计维持 1,251 项和 0 项 AST 解析错误。GPU 测试未启用 Vulkan 验证层。
- 完整核心测试通过 1,784 个用例和 219,361 条断言。日志位于 D:/Temp/surui/threecpp-async-readback-core.log。
- 构建及回归日志位于 D:/Temp/surui/threecpp-async-readback-build-final.log 和 threecpp-async-readback-regression.log。

# 2026-12-01 传统 Vulkan 纹理复制和整数同步读回

- Windows 构建及 14 项定向 CTest 通过，其中 11 项使用 GPU。另单独通过渲染目标回归的 285 条断言和 82 次渲染。
- 新 GPU 像素测试覆盖默认或独立读取帧缓冲、渲染纹理子区、未上传的 DataTexture、D16 深度子区、整数原生读回和 RGBA 整数扩展。跨格式、压缩纹理和多维纹理复制仍需专门验收。已知差异包括 3D 纹理非零 mip 复制、跨分量复制的格式校验、越界读回时保留目标值，以及像素打包行长与偏移检查。GPU 测试未启用 Vulkan 验证层。
- 固定版 WebGLRendererScene 的 76 项差分回归通过。重新生成的 C++ 文件逐字节一致。移植审计维持 1,251 项和 0 项 AST 解析错误。
- 构建及回归日志保存在 D:/Temp/surui/threecpp-texture-copy-build-final.log、threecpp-texture-copy-regression.log 和 threecpp-texture-copy-target-regression.log。

# 2026-12-01 传统 Vulkan 的多渲染目标与同步读回

- Windows 构建及 14 项 CTest 通过，其中 10 项使用 GPU。新增 MRT 测试验证双颜色输出、禁用输出槽、颜色 blit 至多个附件、四倍 MSAA 逐附件解析、采样和按索引读回。命令层通过 30 项用例和 468 条断言。GPU 测试未启用 Vulkan 验证层。
- 固定版源码场景差分重新构建后通过 76 项，包含 11 项预期错误。源码生成结果逐字节一致。审计维持 1,251 项及 0 项 AST 解析错误。
- 构建、回归与场景差分日志分别保存在 D:/Temp/surui/threecpp-mrt-build-final.log、threecpp-mrt-regression-final.log 和 threecpp-mrt-scene-parity.log。

# 2026-12-01 Vulkan 打包深度模板纹理和模板掩码清除

- Windows CMake 构建通过。四倍 MSAA 打包纹理解析、D24S8 分区上传与模板比较、D32FS8 分配与深度采样、部分模板写掩码清除均有 GPU 像素验证。完整深度纹理组通过，覆盖 423 条断言及 65 次渲染。
- 其他八组 CTest 通过，包括命令层错误与存储保留、透射、阴影、环境和渲染目标。固定上游审计维持 1,251 个模块，0 个 AST 解析错误。Windows GPU 测试未启用 Vulkan 验证层。
- 日志位于 D:/Temp/surui/threecpp-packed-depth-{build-final,textures-final,regression}.log。regression 日志中的旧测试失败已由 textures-final 日志中的重跑覆盖。

# 2026-12-01 传统 Vulkan 多采样深度和模板解析

- Windows CMake 构建通过。新增 GPU 测试覆盖四倍 MSAA 目标的深度纹理采样、单采样模板清除和比较，以及打包深度和模板 renderbuffer 的四倍解析后模板比较。八组已有回归通过。此次 GPU 测试未启用 Vulkan 验证层。
- 上一轮透射提交的完整核心 CTest 已通过。固定上游审计及五项审计测试通过，清单维持 1,251 个模块。
- 构建和回归日志位于 D:/Temp/surui/threecpp-depthresolve-{build-c,gpu-final,regression}.log。

# 2026-12-01 传统 Vulkan 多重采样与透射

- Windows CMake 构建通过。七组 GPU CTest 通过，覆盖单面和双面透射、两次解析间的纹理采样、四倍颜色解析、默认帧缓冲像素读回，以及光照、渲染目标、深度纹理、VSM、环境背景和 PMREM 回归。
- Vulkan 命令层 29 项测试、454 条断言通过，覆盖采样数查询和取整、READ/DRAW 绑定、错误与失败后的存储保留。固定上游审计及 5 项审计测试通过，模块计数不变。
- 完整核心 CTest 已启动。GPU 测试未启用 Vulkan 验证层。深度和模板解析、MRT 及通用读回仍待实现。
- 证据保存在 D:/Temp/surui/threecpp-transmission-{targets-build,ctest,command-final}.log。

# 2026-12-01 传统环境贴图和 PMREM

- 全景背景 Vulkan 读回 5 次通过。覆盖两个相机方向、源版本变更后的缓存复用和源销毁后的重建。
- 传统 PMREM 与固定上游差分 6 场景通过。验证预编译、目标与面和 mip 顺序、GGX 与积分参数、模糊、资源释放及异常状态。
- 传统 PMREM Vulkan 覆盖全景输入 42 次源码渲染与 36 个样本，场景捕获与立方体输入合计 72 个样本，并读取模糊背景与金属环境照明的屏幕像素各 2 次。
- WebGLRendererScene 的 76 个源码差分场景通过。审计维持 1,251 个模块，0 个 AST 解析错误。
- Windows 定向验证使用当前改动对象和已有静态库的快照。完整核心重建仍在运行，Vulkan 验证层未启用。

# 2026-11-06: canonical render targets and native Vulkan framebuffer execution

Pinned source `11738a9d55e502fb484cefffcea3a66dc44e9fe9`; parent commit `c2c23698`.

- Canonical target/class differential: 7931 comparisons, including all original metadata/defaults, shared target switching/sizing cells, dynamic super/newTarget and setter throws, copy/clone ownership and aliases, disposal/resize listener changes and callback reentry. Independent original-source recording oracle: 7 lifecycle/state scenarios / 66 assertions; this oracle does not rasterize.
- Actual target GPU test: 18 groups / 285 assertions / 82 renders. Covers default RGBA8, R8/RG8 clear/draw/sampling and missing-channel defaults, optional real depth renderbuffer occlusion, viewport/scissor and four-quadrant orientation, nonzero mip scratch FBOs, base-vs-mip writes, per-native-image feedback intervals, framebuffer completeness/error no-ops, independent READ/DRAW and default status, drawBuffers NONE, target and screen restoration, nested callback switching, old descriptor generations through dispose/rebuild, typed/raw guards and screen-size separation.
- Shader adapter checks: actual SPIR-V and reflected ABI for signed private height, scalar/vec2/vec3/vec4 dFdy with single operand evaluation, derivative-only UBO injection and unchanged dFdx/fwidth/textureGrad paths. Screen and offscreen raw shaders have actual coordinate/derivative pixel goldens. Native uniform storage preserves positive and negative backend heights.
- Seven CPU CTests pass: shader compiler, program commands, texture commands, native ESSL program compiler/interface/frontend and program uniforms. Texture commands: 401 assertions / 27 cases; program commands: 370 / 15; uniforms: 54 / 7.
- Fourteen existing actual GPU CTests pass: typed renderer/cube/target textures; managed draw, program, textures, integer inputs, lighting, sampler shapes and deformation; source program draw; native source-program GPU; OpenGL-versus-Vulkan builtin and uniform oracles. New render-target test is counted separately above. The OpenGL oracle is test-only.
- Complete core suite: 1784 cases / 219362 assertions. Complete addon suite: 1441 / 39577. No GC/performance optimization is claimed. Source generators reproduce three identical C++ files; final selected Ninja dry run has no work.
- Audit --check and all 5 audit tests pass. Counts: partial 619 / renderer pending 290 / missing 322 / dependency unverified 20. These are inventory classifications, not a completion percentage.
- Windows / NVIDIA GeForce RTX 3070 Laptop GPU. Target validation_requested=0, validation_enabled=0, collected validation_messages=0; this is not a validation-layer run. Prior explicit attempts established the layer is unavailable. Other platforms, complete public renderer behavior, depth textures/shadows, MRT/MSAA/stencil, compressed/integer textures, complete readback/copy/presentation and modern GPU execution remain unfinished or unverified.
- Logs and JSON: D:/Temp/surui/threecpp-native-target-{class-parity-final,source-trace-final,gpu-final-a,compiler-units-final-a,compiler-unit-details-final,gpu-regressions-final-a,gpu-regression-details-final,addons-all-a,core-all-a,audit-final,audit-tests-final,final-dryrun}.log; generator-final-proof.json, phase-proof.json and document-tail-proof.json. Earlier failed builds are not passing evidence.

# 2026-11-06: light/material, sampler, integer vertex and deformation execution

Fixed upstream `11738a9d55e502fb484cefffcea3a66dc44e9fe9`; phase parent `a96368d2`.

- Full core: 1784 cases / 219362 assertions, passed. Original scene/program/texture differential CTests: 3/3 passed against the pinned source. The subsequent changes affect only the Vulkan command/context integration and its standalone tests.
- Final integration: 19/19 CTests passed after the shared-context fix. Eleven are actual Vulkan GPU groups, two are native command groups, and six are CPU class/loader differential groups. Existing renderer/cube/target-texture/source-program/managed-program/managed-texture/managed-draw regressions are included.
- Native integer GPU tests: 159 assertions, 39 readback images. Cover exact uint32 values beyond float precision, signed byte/short extension, padding, normalized integer pointers, disabled constants, category errors/recovery, interleaved stride/offset, divisors 2/3, version/range updates, same-recording nested upload COW, public bufferData growth, null pointer definition/draw timing, and public GL method identity/getter/call ordering/cache/replacement.
- Source lighting GPU tests: 290 assertions, 64 numeric pixel comparisons across eight original material shaders and five light types. Include matrix/normal transforms, arrays, distance/decay/cones, Blinn-Phong, GGX/DFG/Schlick/energy compensation, metalness, IOR/specular intensity, clearcoat, toon and depth/distance. Distance is a shader/uniform test; no shadow-pass proof is claimed.
- Sampler tests: 107 assertions over canonical Data3D defaults plus real cube faces, 3D/array texture and texelFetch, layer updates, disposal, same-frame image generations, upload reentry and the original morph array shader. Deformation GPU tests: 117 assertions, 17 readback images, covering actual skeleton and morph/instance execution.
- Canonical light-class parity: 2110 comparisons, including metadata/defaults, 28 constructor/setter-throw traces, dynamic super.copy, recursive clone behavior, loader identities, primitive newTarget prototype fallback and disposal reentry. Data3D parity checks original source metadata, Source/image aliases, copy/clone and nine constructor traces. Native binding commands: 163 checks, including actual typed-view/iterator conversion and public binding identities.
- Generator checks are byte-identical; all five audit tests pass with THREEJS_SOURCE_DIR set to the pinned checkout. Audit --check passes and the final selected Ninja dry run has no work. Audit counts stay partial 619 / renderer pending 290 / missing 322 / dependency unverified 20; this is not a measured completion percentage.
- Platform: Windows, NVIDIA GeForce RTX 3070 Laptop GPU. Successful runs have validation disabled. Explicit --validation attempts for lighting/samplers fail initialization because VK_LAYER_KHRONOS_validation is unavailable. Linux/macOS, the full addon suite, complete public renderer/target/shadow/environment/presentation behavior and modern node/draw/compute/storage execution are unverified or unfinished. Four affected loader parity groups were run; addon sources were unchanged.
- Logs: D:/Temp/surui/threecpp-native-lit-deform-{core-all,source-parity,final-context-regressions,light-classes-parity,data3d-parity,audit-tests-pinned,final-audit-check,final-dryrun}.log. Generator and document-tail proof JSON files use the same prefix. Earlier failures remain as diagnostic records, not successful evidence.

# 2026-11-06: native source programs/textures connected to production Vulkan draws

Parent commit `75621ac7`; fixed upstream `11738a9d55e502fb484cefffcea3a66dc44e9fe9`. Final verification is recorded below.

- Production scope: VulkanRenderer.render on canonical raw Scene/Camera objects now runs the original twenty-one-function WebGLRenderer scene/program lexical environment, including full renderBufferDirect, and actual WebGLState/Capabilities/Programs/Materials/Textures/BufferRenderer/IndexedBufferRenderer/UniformsGroups services. Real native ESSL/SPIR-V/reflection, program uniform storage, descriptors, vertex input, fixed state and Vulkan commands execute the tested scenes. The tests use the production renderer entry, not the preceding independent program GPU harness.
- Source CPU protocol: threecpp.threejs-webgl-renderer-scene-parity, renderer-program-parity and textures-parity pass 3/3 in threecpp-native-managed-source-parity.log. These compare dynamic source behavior and recorder protocols; they are not GPU evidence. Dependency units for canonical DFG LUT, environments and morph targets pass 5 cases / 597 assertions (units-b.log). Reflection units pass 5 cases / 136 assertions (reflection-unit.log). Texture command units pass 19 cases / 238 assertions (final-texture-units.log), including INT_MAX limits and one-million-unit GC ownership. The first dependency failure and the first GPU Component-default failures remain in units-a.log and gpu-a.log.
- Final actual production GPU evidence: final-gpu-command-check.log passes 7/7 CTests, including three prior typed renderer/cube/target-texture groups. SourceProgramDraw passes 142 assertions / 33 readback images; ManagedProgram passes 51 assertions; ManagedTextures passes 84 assertions; the existing ManagedDraw regression passes 190 assertions. Coverage includes source shared-material/camera and uniform-cache behavior, material version/program-key/compile/dispose effects, shader changes in pixels, texture/source identity sharing, partial updates and ranges, alpha sampling, upload callbacks, nested rendering, and retained native resources. No validation-layer pass is claimed: these tests ran without requesting layers. The result is bounded by the actual cases and currently supported native GPU operations.
- Reflected Component defaults are now zero when the SPIR-V decoration is absent. This removes a false native vertex-input rejection; it does not add integer or packed shader inputs. Texture GPU storage implements device-supported normalized/sRGB/half/float formats and mip operations with copied prior image contents and retained generations. Ordinary floating 2D sampling is the current draw boundary; explicit UBOs, other sampler kinds, compressed/DOM uploads and unimplemented GPU branches remain explicit errors. Missing default environment PMREM/cube-target imports throw rather than substituting an approximation.
- Performance investigation used an existing external read-only stack sampler on the two running GPU test processes. Four samples, each with suspend_ms=0 and resumed=true, show initial ShaderLib/UniformsUtils work repeatedly entering JSWeakValue::lock -> heap native-root audits -> dense texture-unit ownership scans. These samples precede ESSL compilation and GPU queue waits. Sparse bindings and their high-limit/ownership tests now pass. Before and after this change, the same four production GPU CTests passed with observed wall times of 454.01 s and 25.32 s. This comparison includes concurrent machine workloads and is not an isolated benchmark; the older whole-core GC cost remains separate and unoptimized.
- Complete core: 1784 cases / 219362 assertions pass (core-all.log). Ten selected command/reflection/layout/UBO and prior GPU CTests pass (final-regressions.log); some overlap the final seven GPU tests. Native GLintptr conversions and real clearDepth behavior have additional production checks. Full addons were unchanged and not rerun. Linux/macOS and validation-layer execution remain unverified. The source generators reproduce identical bytes (threecpp-native-managed-generator-hashes.json). Audit status counts remain partial-unverified 619 / vulkan-port-pending 290 / missing 322 / dependency-unverified 20, total 1251; those categories do not measure completion. Complete traditional materials/lights/shadows/targets/postprocessing and modern node/TSL/draw/compute/storage execution remain unverified. No CEF or production JavaScript engine/interpreter is introduced.
- Evidence root: D:/Temp/surui/threecpp-native-managed-*. The final GPU and sparse-unit logs supersede the earlier gpu-a/gpu-b and 17-case texture result; earlier failed logs are retained and are not passing evidence. The README documents default native ESSL compilation and the explicit feature-off boundary.

# 2026-11-06: native source program and texture command pipelines

Parent commit `25977281`; fixed upstream `11738a9d55e502fb484cefffcea3a66dc44e9fe9`.

- Expand the original WebGLRenderer lexical environment to nineteen statically compiled functions. Add actual getProgram/getProgramVariant/getUniformList/setProgram, common material properties, light refresh and material disposal/release logic. Preserve the source's consecutive material/program/camera uniform cache, program-key/version behavior, onBeforeCompile ordering, aliases, callbacks, reentry and unfinished state on exceptions. This remains an internal source pipeline, not a complete WebGLRenderer public module.
- Add the complete seven-argument WebGLTextures factory and all fifty-one function/arrow bodies, including sixteen installed methods. Keep original Texture/Source identities, WeakMap sharing, cache keys/usedTimes, versions/dataReady, updateRanges aliases, upload/onUpdate ordering, target branches and disposal. Expose canonical WeakRef/FinalizationRegistry globals and native createElementNS host forwarding. Correct generated typeof for unresolvable identifiers without suppressing lexical initialization errors; the first compiled texture tests exposed the navigator case. Browser image/paint/resize branches and missing canonical texture types are not fully validated.
- Add VulkanProgramCommands over the unchanged ESSL native compiler: real shader/program creation, compilation/linking, SPIR-V and active reflection, native uniform storage, exact setter type/shape checks, bool conversion, matrix strides, basic/structured array locations and clipped array uploads. Program generations invalidate old locations. Source WebGLPrograms/WebGLProgram/WebGLUniforms now exercise this actual compiler/storage chain in independent tests. Deletion releases unused programs immediately, keeps the current executable until a successful switch/unbind, and shutdown clears context-owned generations while captured draw generations may remain alive.
- Add VulkanTextureCommands with opaque texture/framebuffer identities, native bindings, immutable/mutable allocation, 2D/cube/3D/array upload commands, actual typed-view bytes/offsets, unpack state, sampler/mipmap commands, revisions/generations, attachments and shutdown. Canonical WebGLTextures/WebGLState/WebGLUtils drive the command layer directly in tests. Low-level Storage is an injected device boundary; these texture tests use an explicit CPU recorder. Managed references and native ownership edges remain visible to heap collection. Renderbuffers, compressed/DOM uploads, copies/readback and other unsupported device operations fail explicitly.
- Reuse the scene pipeline's actual _emptyScene in the existing managed renderer and synchronize _height on size/viewport updates. Existing managed GPU rendering remains on its earlier Basic adapter: it does not yet call the new source setProgram or WebGLTextures, and the consecutive shared-material sampling difference documented in the preceding phase remains open. A production generic shader/descriptor draw path and concrete managed GPU texture storage still need to be connected.
- New actual Vulkan proof is isolated from VulkanRenderer: original Programs/Program -> real native ESSL compiler -> original Uniforms -> reflected bytes -> Vulkan pipelines and readback. Thirteen images / 16640 RGBA32F channel checks passed, including native uniform/source cache effects, changed GLSL, program switching, foreign locations and deferred deletion. This proves the tested single-UBO fixture, not generic layouts, full materials/textures or modern renderer execution. NVIDIA GeForce RTX 3070 Laptop GPU; validationRequested=false / validationEnabled=false. No validation-layer pass is claimed.
- Validation: 91 renderer-program source scenarios (7 expected exceptions) and 148 texture scenarios (18 expected exceptions) passed against the pinned source; the prior 76 scene pipeline scenarios also pass. Eleven new core units / 147 assertions pass. Program/source command units pass 15 cases / 370 assertions; texture commands pass 16 cases / 165 assertions. Weak lifetime/global constructor, existing ESSL compiler and uniform storage checks pass. Five current actual GPU CTests pass: renderer, cube, target textures, managed draw (192 assertions) and the new source program proof. The complete core suite passed 1779 cases / 218765 assertions. The existing slow full-core/GC workload remains unoptimized; no performance improvement is claimed.
- Both source generators reproduce identical bytes. Audit check and all five audit tests pass: 1251 = partial 619 + renderer pending 290 + missing 322 + dependency unverified 20; no verifiedComplete status is inferred. Addon sources and tests were not changed; the full addon suite was not rerun in this phase. Linux/macOS, host adapters, complete traditional rendering and modern node/draw/compute/storage execution remain open. No CEF, JavaScript engine/bridge or production source/AST interpreter is added.
- Evidence: D:/Temp/surui/threecpp-program-textures-{final-source-parity,source-units-passing-build,final-command-units,final-gpu,core-all,final-baseline,final-audit-check,audit-tests-pinned}.log; threecpp-program-textures-generator-hashes-final.json and final-gpu-build.log. Earlier failed build/test logs are retained and are not passing evidence.

# 2026-11-06: managed scene/render pipeline and Vulkan resource execution

Fixed upstream `11738a9d55e502fb484cefffcea3a66dc44e9fe9`; parent `74b6a2e`.

- New strict CPU comparisons: WebGLRendererScene 76 scenarios, WebGLBackground/Color.getRGB 82; both pass against the actual pinned source. CPU service traces do not prove GPU execution of their unsupported branches.
- New units: 9 cases / 152 assertions pass. Selected CPU CTests: 7/7 pass, including existing color and native object/array lifetime checks.
- Actual managed Vulkan execution: 192 assertions pass, including native ObjectLoader.parse JSON with shared geometry/material, unchanged raw identities, version/updateRanges/onUpload/disposal, raw indices/colors/instancing/clipping/wireframe, mirror/side, original callback order/arguments, nested rendering and direct draw reentry, index callback uniform timing, clear alpha/depth and typed depth-state isolation, unsupported resource recovery, target isolation and escaped service lifetime.
- Existing GPU regression groups: 3/3 pass. Existing render-target-texture pinned CPU comparison: 1/1 pass. Validation layers are absent: --validation reports VK_LAYER_KHRONOS_validation unavailable before any scene executes. Zero collected messages in ordinary runs are not validation-layer evidence.
- Full core: 1768 cases / 218618 assertions passed. Full addons: 1441 cases / 39577 assertions passed. Both native generators are byte reproducible. Port audit/check and 5/5 audit tests pass; classifications remain 619 partial, 290 renderer pending, 322 missing, 20 dependency unverified.
- Logs and hash evidence are under D:/Temp/surui/threecpp-managed-render-*. See the current HANDOFF entry for remaining implementation boundaries. No full renderer, addon set, platform set or whole-project semantic completion is asserted.

# 2026-11-06: canonical native curve algorithms and reusable Vulkan draw state

Parent commit `eca46469`; fixed upstream `11738a9d55e502fb484cefffcea3a66dc44e9fe9`.

- Added all own source methods and real constructors for Curve, CurvePath, Path, Shape and the ten Curves exports under canonical extras/core and extras/curves. Native lexical cells, dynamic vector/matrix calls, raw fields, strict writes, cache aliases, getter/coercion order, superclass home objects and module-private CatmullRom coefficients execute as C++ statements. The development generators do not introduce a production source/AST interpreter or JavaScript engine.
- Exposed stable constructor/module/binding APIs in all fourteen canonical headers and the precise ten-export Curves module. The lexical class table is separate from public module facades and mutable prototype.constructor fields. Removed the obsolete loader-local numeric snapshot adapters and source metadata; the two compatibility loader names now return the canonical identities. ShapeGeometry, ExtrudeGeometry and TubeGeometry import canonical modules directly.
- Completed source Curve length caches/invalidation, arc mapping, tangent/Frenet frames and clone/copy/JSON; CurvePath cumulative lengths, 2D/3D closure and sampling; every Path drawing command; Shape hole extraction/copy/JSON; and all analytic/CatmullRom subclass methods. This records implemented source bodies and the selected validation below, rather than declaring every dependency/input or the older typed facades fully verified.
- Added immutable Number.MAX_VALUE, MIN_VALUE, NaN, both infinities and both safe-integer limits. MIN_VALUE is denorm_min, not the minimum normal. The missing MAX_VALUE caused the first Frenet comparisons to choose no initial normal and return zero frames; the dependency is fixed without replacing the consumer algorithm with a numeric shortcut. All eight constants including existing EPSILON have exact value/descriptor/strict-write checks.
- Decoupled Vulkan pipeline creation from MeshBasicMaterial using explicit PipelineState values, moved Prepared and recordDraw into Impl, and retained per-frame GPU resources until completed commands. Managed binding release callbacks now perform native bookkeeping only for actual typed host objects. Three actual Vulkan regression groups passed. This is a GPU boundary refactor: managed loaded scenes are not yet rendered by a new dynamic render entry, and the existing typed path still has its prior material/object/target limitations.
- New strict source differentials passed 3/3: Curve 89, subclasses 335, paths/shapes 148, totaling 572 scenarios (497 successful results and 75 expected source exceptions). They compare all own methods and constructor metadata, defaults, cache/parameter identities, numeric branches, dynamic getters/targets/super, exception state, reentry and copy/JSON behavior. The Number constants scenario uses exact comparisons for subnormal values. New unit selection passed 14 cases / 977 assertions, including three separate heap lifetimes and canonical import identity.
- Complete core passed 1759 cases / 218466 assertions in 607.591 seconds. Complete addons passed 1441 cases / 39577 assertions in 237.624 seconds. All 24 unique selected CTests passed: 3 new curve differentials, 17 existing loader/geometry/lifetime checks, 3 actual Vulkan execution groups and 1 CPU pinned-source target-texture boundary check. Five development generators reproduced identical output bytes; all 29 watched C++/metadata files retained their hashes. Final build dry run reported no work to do.
- Performance remains open: the same BufferAttribute GC case used 463.339 seconds in the full suite, while a cold isolated run used 0.006 seconds / 562 records / four stableMark passes. A read-only external x64 stack sample of the live test captured BufferAttributeRuntime.tests.cpp:45 -> JSHeap::collect:1548 -> stableMark:1478 -> mark:1350 (whole-record root scanning after payload finalization). The target resumed successfully, with 0 ms measured suspension. This confirms the current execution location; accumulated root/owner counts and the underlying performance cause still require measurement. No GC/ownership algorithm was changed in this phase.
- A source-backed unit correction retains actual getPoint return identities in CurvePath.closePath: LineCurve3's default getPoint creates new targets, so closing endpoints alias the sampled results rather than the original control points. The strict source comparator was not weakened. Earlier failed compile/first-oracle artifacts remain under D:/Temp/surui; the old canonical-first artifacts produced during an unfinished link are not current verification evidence.
- Audit check and 5/5 audit tests passed: 1251 modules = partial-unverified 619, missing 322, vulkan-port-pending 290, dependency-unverified 20. No module was newly marked verifiedComplete. Remaining work includes the raw dynamic scene/resource/draw connection, full traditional and modern Vulkan pipelines, Earcut dynamic coercion fidelity, URL image/native hosts, old typed facade alignment, the remaining addons and Linux/macOS validation.
- Current evidence: D:/Temp/surui/threecpp-curves-{new-differentials,selected-units-fixed,affected-regressions,additional-geometry-regressions,core-all,addon-all}.log; threecpp-curve-vulkan-regressions.log; threecpp-curves-target-texture-source.log; threecpp-curves-audit-tests.log; threecpp-curves-gc-{isolated,live-stack-a}.log; threecpp-curves-final-targets-build-fixed-d.log; threecpp-curves-unit-fix-build.log; threecpp-curves-final-dryrun.log. Fresh differential outputs: curve-runtime-parity-1793905252282, curve-subclasses-1793905252713, curve-paths-1793905253266.

# 2026-11-06: native object loading, geometry algorithms and JSON chains

Parent commit `6d0b6a9`; fixed upstream `11738a9d55e502fb484cefffcea3a66dc44e9fe9`.

- Added the managed ObjectLoader constructor/prototype and original parse/load pipeline, including three intrinsic async state machines, dynamic virtual calls, cache identities, callbacks, original thrown values and temporal dead zones. Added NodeObjectLoader with its actual ObjectLoader inheritance, registries and cache lifetime across rejection/reentry/concurrent awaits. Existing typed ObjectLoader::Result parsing remains a separate compatibility facade.
- Replaced BufferGeometryLoader's managed typed-JSON shortcut with original JSValue parsing: local array/interleaved caches, inherited attributes, repeated getters, instanced geometry/attributes, morph resources, shared buffers and load callback closures. Keep the existing typed parseGeometry API. MaterialLoader now uses real FileLoader and material constructors/fromJSON; NodeLoader preserves iterator/IteratorClose semantics and NodeMaterialLoader preserves inherited for-in behavior.
- Added stable imported constructor APIs for Loader, FileLoader, ImageLoader, LoadingManager and BufferGeometryLoader. Public prototype.constructor replacement/deletion/getters do not replace lexical imports. Native object bindings retain raw pending target/skeleton UUIDs and ordinary morph arrays/dictionaries through tracing without eagerly invoking numeric getters.
- Added native constructors/modules for 20 geometry algorithms and the canonical 21-export Geometries module (BoxGeometry already existed). Development-time AST translation emits C++ statements with native lexical cells, real imports, arithmetic, loops, closures, copy, fromJSON and toJSON. No source/AST interpreter or production JS engine is used. The differential compares exact typed vertex/index data, parameter identities/coercion order, metadata, shallow copy aliases, holes, serialization and returned key order. Geometry parameters returned by toJSON retain explicit reference-identity markers rather than recursively normalizing their identities away.
- Added original Curve/CurvePath/Path/Shape JSON chains and all 13 own toJSON methods (ArcCurve inherits EllipseCurve), retaining dynamic super/home objects and raw fields. ShapeUtils calls the existing real Earcut numerical implementation. Added generic Array.prototype.forEach/reverse with sparse/inherited arrays, proxy access order, callback receivers, reentry and abrupt completion.
- Corrected a false early-throw assumption using the actual source oracle: simple assignment evaluates its RHS before PutValue rejects a null base; computed assignment retains a raw key until RHS finishes. Unknown geometry/material UUID fixtures and five geometry copy.call(null) scenarios now check this order. Static method Function.toString omits the static keyword; generated metadata follows the real functions. Preserve the original typed compare-object-loader.mjs; the new managed comparator is compare-object-loader-native.mjs.
- New strict source differentials passed **7/7**, **403 scenarios**: GeometryRuntime 177; ObjectLoader 57; Shapes JSON 46; BufferGeometryLoader 12; LoaderSemantics 45; NodeObjectLoader 39; ShapeUtils 27. The ObjectLoader/BufferGeometryLoader/Shapes sets separately assert 96 successful source results and 19 expected source exceptions. Geometry copyNull scenarios additionally retain their expected TypeError and full RHS trace. Old loaders/geometries and native object/array lifetime regressions passed **10/10**.
- Complete core passed **1745 cases / 217489 assertions**, about **649.715 seconds**; complete addons passed **1441 cases / 39577 assertions**, about **245.882 seconds**. A selected loader/native/runtime group passed **77 cases / 1038 assertions**. Vulkan regression checks passed **4/4** (3 Vulkan execution groups plus 1 pinned-source boundary check), 41.51 seconds; these do not establish GPU rendering of managed loaded scenes.
- Performance evidence isolates **499.403 seconds** in `A managed BufferAttribute does not keep the native handle alive and reconstructs exact storage`. A fresh isolated run used 0.006 seconds / 562 records / four stableMark passes. Selected preceding MaterialX/Line2/Shape cases did not reproduce the accumulated state. GC and native ownership/trace algorithms were unchanged in this phase. Full-run cumulative roots and per-owner finalization cost require investigation; do not infer a deadlock or attribute the slowdown to a specific new module without a reproducer.
- Audit: **1251 = partial-unverified 619, missing 322, vulkan-port-pending 290, dependency-unverified 20**. Ordinary src missing is now zero (465 partial plus 290 renderer classifications); addons retain 322 missing, 154 partial and 20 dependency classifications. File presence and this selected validation do not mean every module is complete. Audit check/tests use the fixed source directory; 5/5 tests passed after correcting an initial invocation that selected the unrelated default ../three.js checkout.
- Remaining fidelity boundaries: full Curve numeric/Frenet dynamic semantics still use existing numerical adapters; Earcut currently converts dynamic coordinate objects before its numerical core; URL images and native async/DOM-equivalent host lifetimes remain open. Tests use real inline pixel arrays and a test host image constructor for instanceof branches. The old typed facade and the managed scene graph to Vulkan resource/draw bridge, full renderer/node shader execution, addons and Linux/macOS validation remain open. No CEF or JS bridge was introduced.
- Final verification after restoring original LF source endings: all affected targets rebuilt (110 steps); **84 cases / 1226 assertions** passed; all **21 selected CTests** passed in 38.44 seconds, including the seven new source comparisons, ten existing regressions and four Vulkan/source checks. The geometry generator reproduced identical source bytes. Fresh output paths and final binary hashes are retained in D:/Temp/surui/threecpp-object-loader-final-affected-checks.log; final audit tests passed 5/5. A controlled fresh GC run passed in **0.007 seconds / 562 records / four stableMark passes**, logged in threecpp-object-loader-gc-isolated.log.
- Evidence: D:/Temp/surui/threecpp-object-loader-{core-all,addon-all,new-differentials,legacy-regressions,vulkan-regressions}.log; D:/Temp/surui/threecpp-geometry-runtime-parity/{input,expected,actual,failures,guards,summary}.json; D:/Temp/surui/object-loader-native-final-a-20261106; buffer-geometry-loader-native-final-a-20261106; object-loader-shapes-json-native-first-20261106; threecpp-loader-phase-audit-tests-pinned.log. Original failed build/oracle logs remain in D:/Temp/surui. After the full suites, original LF source endings were restored for a reviewable diff; rebuilt targets and final affected checks are recorded below.

# 2026-11-06: Vulkan target texture sampling, Line2 and MaterialX

Parent commit `07608175`; fixed upstream `11738a9d55e502fb484cefffcea3a66dc44e9fe9`.

- Vulkan samplers now reference actual RenderTarget GPU color attachments. Preserve allocation/version/disposal boundaries, sampler state at allocation, user UV transforms and render-target orientation. Added linear/sRGB/HalfFloat storage and explicit internal-format selection; ordinary targets keep working-linear shading. No CPU image upload or onUpdate callback is substituted for target sampling.
- Retain physical GPU targets through submitted commands. Suspend/resume render passes around sampled-image barriers, restore layouts at submission, and re-resolve attachments after upload callbacks that read back, dispose or resize targets. Preserve already-recorded draws and distinguish a deleted currently-bound sampler from an explicit later empty binding. Incomplete float sampling alpha follows the OpenGL ES 3.0 texture completeness rule; the source boundary trace separately verifies actual pinned WebGLTextures/WebGLState allocation, deletion, binding and output-color selection.
- Added Line2NodeMaterial with its helpers, raw constructor flags, invalidation, vertex/fragment graphs, all deferred branches and canonical NodeMaterials export (19 constructors). Its differential executes **209** metadata/default/alias/exception/TSL scenarios. Three.TSL now includes the available nodes/TSL header surface.
- Added MaterialXNoise (74 exports) and MaterialXNodes (49 exports), including private helpers, typed overloads, integer mixing, Perlin/Worley/fractal/cell noise, UV and height transforms. Corrected existing MaterialXColor/ColorTransform callback names/source metadata and real branch bodies. Added immutable Number.EPSILON and preserved place2d observable Math.abs/Number.EPSILON lookup/coercion/throw/reentry order.
- MaterialX strict differential passed **233** scenarios: Noise 106; Nodes 127, including 5 expected throws. Actual and expected JSON are byte-equal, source/binary hashes stayed stable. All 58 Noise Fn bodies, 3 private plain helpers, 41 overload candidates, 48 Nodes body definitions, color reexports, defaults and boundaries execute; deferred If/Loop bodies execute with original conditions/bounds retained. Four real NodeBuilder base setup/analyze/generate cases cover fade, bit conversion, smoothstep and height-to-normal.
- The repeatable comparator execution audit excludes metadata and accounts for **188** function/callback source locations: 112 top-level bodies, 23 Loop callbacks and 53 Shader callbacks. Text presence coverage alone is not treated as execution coverage. Graph comparison excludes id, uuid, stackTrace, _cacheKey and _cacheKeyVersion; shared shader definitions use binding identity and all parameter/reference aliases remain compared. Each module Fn is expanded independently; this does not prove a complete recursively-expanded noise shader or Vulkan numerical output.
- Fixed a test initialization-order defect: enable StackScope only after loading the same modules imported before the source oracle's withStack. Previously lazy NodeBuilder/PBR module initialization polluted the algorithm stack. Kept actual builder instance construction inside the stack and did not discard graph nodes to obtain a match. Loop receiver/arguments now match the source oracle. Initial failure logs remain under D:/Temp/surui.
- Final complete core suite passed **1696 cases / 216547 assertions**; addon suite passed **1441 cases / 39577 assertions**. Affected selection passed **18 cases / 942 assertions**. The final header-only Three.TSL inclusion was then recompiled and its aggregate/NodeMaterials selection passed **3 cases / 26 assertions**. Full core took approximately 616 seconds while addon/differential tests also ran; the performance increase needs measurement, not an assumed cause.
- MaterialX Core/Color dependency CTests passed **6/6** in 48.64 seconds. Vulkan/full cube/target texture plus pinned-source boundary checks passed **4/4** in 37.76 seconds (3 actual GPU groups, 1 CPU source check). The target texture group passed **110** GPU assertions, including callback readback/disposal, alpha behavior, owner expiry, resizing, ping-pong, UVs and formats. Khronos validation layer was unavailable; Linux/macOS and full PBR/node GPU execution remain unverified.
- Audit check and **5/5** audit tests passed: 1251 modules = partial-unverified 618, missing 323, vulkan-port-pending 290, dependency-unverified 20. Src: 1 ordinary missing / 464 partial / 290 renderer pending. Addons: 322 missing / 154 partial / 20 dependencies. These are coverage categories, not a completion percentage.
- Next ordinary src item is NodeObjectLoader. Its ObjectLoader base still needs a managed constructor/prototype, dynamic parseMaterials and async load/parse pipeline; a thin subclass cannot replace them. NodeLoader iterator behavior and NodeMaterialLoader inherited-property enumeration also require alignment. Full traditional Vulkan rendering, modern shader/draw/compute/storage execution, addons, host adapters and cross-platform parity remain open. No CEF or production JavaScript engine/bridge is introduced.
- Evidence: D:/Temp/surui/materialx-{noise,nodes}-parity-20261106-final-b/{input,expected,actual,processes,guards,summary,callback-execution-coverage}.json; callback-native-execution-audit.json; threecpp-target-materialx-{core,addon}-all-final.log; threecpp-materialx-dependencies-final.log; threecpp-target-texture-reentry-final-gpu.log; threecpp-target-texture-storage-gpu.log; threecpp-line2-first-parity.log; threecpp-tsl-aggregate-final-{build,unit}.log; threecpp-target-materialx-audit-final-tests-corrected.log. The mistyped audit-test invocation failed; the corrected command is node --test utils/port-audit.tests.mjs and passed 5/5.

# 2026-11-05: Physical lighting and Standard/Physical/SSS node materials

Parent commit `7aacaadd2c4d44e1b8a92492721edb3a07b4878f`; fixed upstream `11738a9d55e502fb484cefffcea3a66dc44e9fe9`.

- Added the canonical native LightingModel constructor/base and all PhysicalLightingModel hooks/helpers. Preserved raw feature flags, getter/evaluation order, deferred If/Loop callbacks, source metadata and destructuring/IteratorClose behavior. Fifty iterator scenarios exercise all five array-pattern helpers; iteration stops permanently once done.
- Added MeshStandardNodeMaterial, MeshPhysicalNodeMaterial and MeshSSSNodeMaterial with inherited native prototypes, defaults, feature getters, environment/specular/anisotropy/subsurface graphs, copy/setup behavior and canonical NodeMaterials exports. Eighteen node-material constructor mappings now exist; Line2 remains pending.
- Corrected EON named directional albedo and FON quartic evaluation, LTC typed layouts/object arguments, inline DFGLUT/EnvironmentBRDF layout and property order, and module-owned LUT reuse. Actual comparisons include all 512 LUT entries plus object/data aliases; no GPU PBR completion is inferred.
- Final build completed successfully. Selected CTests passed **15/15** in 39.72 seconds, including PhysicalLightingModel **110** behavior/graph scenarios, Standard **157**, Physical material **64**, the SSS/base models and EON/LTC/LUT comparisons. Final core affected tests passed **33 cases / 586 assertions**; final complete addon suite passed **1441 cases / 39576 assertions**. The earlier full core run passed **1675 cases / 215535 assertions** before the final iterator-done guard; only the affected core selection and full addon suite were rerun afterward.
- Earlier in this phase, existing Vulkan renderer/cube regression passed **2/2** in 38.70 seconds. These exercise the existing rendering path, not the new PBR material GPU execution. Khronos validation layer was unavailable; Linux/macOS and full PBR GPU parity remain unverified.
- Initial addon spectral assertions expected an unwrapped OperatorNode; the real source has a VarNode wrapper. Initial LUT comparators compared a null-prototype output envelope against parsed JSON; only the envelope was corrected to ordinary records. Original failed logs and mismatch artifacts remain in `D:/Temp/surui`. Actual source graphs, LUT contents and comparison fields were not removed to obtain passing results.
- Audit check and **5/5** audit tests passed. Inventory: **1251** modules = partial-unverified **615**, missing **326**, vulkan-port-pending **290**, dependency-unverified **20**. Src: 4 ordinary missing / 461 partial / 290 renderer pending. Addons: 322 missing / 154 partial / 20 dependency pending. These are coverage categories, not a completion percentage.
- Remaining main work: full traditional Vulkan materials/lights/shadows/postprocessing/targets/object types/window presentation; modern renderer/NodeBuilder/shader compilation/draw/compute/storage closure; NodeObjectLoader, Line2NodeMaterial and MaterialX; remaining addons/native host and cross-platform behavior validation. No CEF or production JavaScript engine/bridge is introduced.
- Logs: `D:/Temp/surui/threecpp-pbr-iterator-final-build.log`, `threecpp-pbr-iterator-final-parity.log`, `threecpp-pbr-addon-all-final.log`, `threecpp-bsdf-core-final.log`, `threecpp-pbr-core-all-first.log`, `threecpp-pbr-vulkan-final.log`, `threecpp-pbr-port-audit-final.log`. Earlier records below retain their own historical scope.

# 2026-11-02: current Vulkan DoubleSide pass/callback validation

Parent commit c42d13e89172d47198edb8e4dc6c603e32d63df9; pinned upstream 11738a9d55e502fb484cefffcea3a66dc44e9fe9. Current source snapshot: 3123 files. Apply changes only VulkanRenderer.cpp and the test CMake prefix extension, with 11 new test/support files. Renderer header, root CMake, the complete old VulkanRenderer.tests.cpp and all old 19 test definitions remain unchanged.

Actual GPU build: 16 targets / 19 steps / 23.48257 seconds. Selected current checks passed 22/22 in 56.92 seconds, no skips; all 3123 source hashes and 1580 dependency hashes remained unchanged. The original 19 tests retain their names and order. The 22 include three source-only checks and compiler/unit checks; they are not 22 hardware-rendering tests. Khronos validation-layer success is not claimed.

Current unified-library callback comparisons passed the original eight cases / 59 assertions and four additional cases / 41 assertions on NVIDIA GeForce RTX 3070 Laptop GPU. They exercise two frames each, actual pixels, first-pass visibility in the second upload callback, index replacement, partial side/version state, original exception identity and subsequent-frame behavior. Inputs and source outputs remain byte-identical to the private successful 04 run. All four physical checks remain strict.

The independent binding-state source test imports actual pinned WebGL source modules and executes extracted renderObject/renderBufferDirect with command-recording GL/shader-link boundaries. Two fresh processes produce exactly the original expected bytes. It proves disabled position state after the second upload throws; it does not execute source WebGL GPU. Failed 02/03 blue-pixel assertions remain retained, and only the unsupported next-frame-blue premise is corrected to exact black. No production fix or comparator is weakened to match that false premise.

CPU selected targets rebuild as a no-op (0.65535 seconds), and the new source-only test passes 1/1 in 1.03 seconds without Vulkan. Its 3123 source hashes and 1471 dependency hashes remain unchanged. CPU library SHA256 remains 812380b5c747da0d85e8d430c6a3281142837d68482819e0c9a255150f0e5b5c. GPU core remains cd8f2401e9f83339a4ce17e91038a326bd30f9a81de96ca41f0f562c4b93a559; the changed Vulkan library is a8f34fd50b7c65dcc31fea330d2f7d3480f0faa721fca667183f0293addc609a. Audit check and all five audit tests pass. Old gpu19 JUnit is guarded unchanged; the new result uses a fresh gpu22 JUnit path.

Proof, complete current comparisons, JUnit/LastTest, library and executable copies: D:/Temp/surui/threecpp-node-trace-blends-20261102/vulkan04-final-proof01. Coverage remains 668 present / 583 absent / 1251 total; no all-module completion is inferred.

Separate pending work: the complete private MaterialXNoise run attempted all 39 checks, with 37 passing and two original inline batches timing out at their unchanged 180-second limits. The 444 lifetime observations, three heap rounds and original 115 source-byte guards passed. A separate timing probe confirms explicit per-case GC dominates the failing batches; production Noise/runtime changes are not integrated or approved by these passing Vulkan tests. All historical records below remain intact.

# 2026-11-02: current-library BlendModes / FunctionOverloading trace validation

Parent commit: 4580e9fff79f716b301f5831cdb57496c2b136a8. Fixed upstream: 11738a9d55e502fb484cefffcea3a66dc44e9fe9. Source snapshot: 3112 files, unchanged throughout both builds, selected regressions and audit commands.

CPU: eight targets, 14 build steps, 31.8907 seconds. Selected CTests passed 15/15 in 167.45 seconds, with no failures or skips; 1471 dependency hashes remained unchanged. The selected unit executable passed 1402 cases / 213461 assertions. There are 414 registered CPU checks; this phase does not claim a complete rerun of those 414.

Vulkan: 15 targets, 18 build steps, 17.7808 seconds. All 19 selected Vulkan-related checks passed in 57.17 seconds with no skips; 1478 dependency hashes remained unchanged. Two checks only execute Node source traces. This is not a claim of 19 hardware-rendering tests or a successful Khronos validation-layer run.

The current FunctionOverloading extra executable passed 30 strict source-location cases, 11 construction/newTarget cases and three independent heap rounds, and reran the unchanged original 170-case / eight-metadata / 15-lifetime suite. Comparison covers nine selected source-position fields; full receiver branding, method naming, Unicode and exotic generic CallSite behavior remain unproven. No identity or RNG normalization was added.

Current BlendModes passed 178 strict cases including five metadata rows, 120 source/native lifetime observations, three independent native heap checks and actual module initialization of ten Nodes and five layouts. All five source Fn implementations and canonical exports are present. The relocated typed tests preserve their four original cases and 19 assertions.

Fifteen original input/expected/source-output files from the independently validated FunctionOverloading and BlendModes runs were compared byte-for-byte with the current-library outputs. Original comparator policies remain unchanged. Port-audit write/check and its five tests passed. Final source tables, JUnit checks, LastTest logs, comparison artifacts and current CPU library/new probe copies are retained in D:/Temp/surui/threecpp-node-trace-blends-20261102/combined-final-proof01.

CPU library SHA256: 812380b5c747da0d85e8d430c6a3281142837d68482819e0c9a255150f0e5b5c. GPU core library SHA256: cd8f2401e9f83339a4ce17e91038a326bd30f9a81de96ca41f0f562c4b93a559. Separate Vulkan library SHA256: 3df154e8a7b906945348de55d7655654c8b88421d7402f806f43ec73e7baed79.

Current path inventory is 668 present / 583 absent / 1251 total. No module-wide completion is inferred from path presence or selected test passes. The private MaterialXNoise and further Vulkan double-pass candidates are not integrated here; their independent results must not be substituted for unified-library validation. All earlier records below are retained as historical evidence.

# 2026-11-02: MaterialXCore current build validation

- Current CPU/GPU configure and builds passed with 3098 guarded source/test/build files. CPU: five targets, eight build steps, 15.53 seconds. GPU: 15 targets, 17 steps, 15.91 seconds. Actual receipts and library SHAs are in `D:/Temp/surui/threecpp-materialx-20261102/current-build-receipt01.json`.
- Selected CPU CTest checks passed 8/8 in 41.02 seconds: the three Core registrations, existing NodeBuilder/TSLBase parity and lifetime, callback interop and heap retirement. 410 tests are registered; no full-suite rerun is claimed. Core original81 strict cases, 12 source/native lifetime observations and three native-only heap checks passed. Absolute IDs, UUID/random consumption, original inputs/source outputs and original timeout policies are unchanged.
- Vulkan-related checks passed 19/19 in 56.80 seconds. Two are Node-source traces; this is not 19 hardware tests. Khronos validation-layer and Linux/macOS success remain unproven. Source3098 and CPU1321/GPU1331 dependency guards stayed unchanged during all execution.
- Audit regeneration, check and five audit tests passed. File-path coverage is 667 present /584 absent among 1251 modules; zero modules are globally marked verifiedComplete. API inventory bytes are unchanged. Proof, fresh comparisons and raw LastTest logs: `D:/Temp/surui/threecpp-materialx-20261102/core-final-proof01/proof.json`.
- Core01 actual44-difference failure is retained; Core02 private and current-library gates passed after adding actual oracle host scopes only. Separate FunctionOverloading trace candidate passed original170/metadata8/lifetime15 plus new30 position cases, 11 newTarget cases and three heap checks; full receiver/method-name protocol is not claimed. Separate BlendModes candidate passed main178/lifetime120/heap3 and actual source module initialization10. Both are private candidates, not changes to current production in this entry.

# 2026-11-02: current canonical node functions validation

- Actual CPU/GPU configure and builds passed with the same 3090 guarded source/test/build files. CPU: eight targets, 15 build steps, 37.98 seconds. GPU: 15 targets, 18 steps, 17.90 seconds. Current library SHAs and receipts are recorded in `D:/Temp/surui/threecpp-node-functions-20261102/functions-current-build-receipt01.json`.
- Selected CPU CTest checks passed 10/10 in 188.95 seconds; 407 tests are registered, not all rerun. The unit executable passed 1402 cases and 213461 assertions, including all ten relocated typed-helper cases. Existing NodeBuilder, TSLBase, callback/heap and strict Hash/Fn/TSL checks passed.
- Current unified-library FunctionOverloadingNode passed the original 170 cases, eight metadata entries and 15 lifetime observations; ColorAdjustment passed the original 132 cases, 42 lifetime observations and three independent native heap checks. Original inputs and source output bytes match the successful frozen private runs. Absolute IDs, UUIDs, random consumption, source comparisons and original timeout policies were preserved.
- Vulkan-related checks passed 19/19 in 58.13 seconds. Two are Node-source traces, not GPU execution. Khronos validation-layer success and Linux/macOS success are not established. All 3090 source guards, CPU 1393 dependency guards and GPU 1400 dependency guards stayed unchanged during execution.
- Audit regeneration, `port-audit --check` and all five audit tests passed. Coverage: 666 file paths present / 585 absent among 1251 source modules; no module is globally marked verifiedComplete. The API inventory bytes are unchanged.
- Authoritative proof: `D:/Temp/surui/threecpp-node-functions-20261102/final-functions-proof01/proof.json`; current JUnit and raw LastTest/comparison logs are retained in the same phase. Original Function private01 compile failure remains preserved. Separate MaterialXCore private01 compiled/executed but failed 44 differences in main81; lifetime12 and heap3 passed. It is not included in this change.

# 2026-11-02 当前验收追加：common 模块与对象完整性

当前来源为 3080 个源码/测试/构建描述文件。CPU 构建回执 common-build-cpu02：22 目标、35 步、72.63 秒；Vulkan 构建回执 common-build-gpu02：15 目标、23 步、45.12 秒，均 exit 0，构建期间源码未变。前一轮两构建的真实头文件解析失败保留；上述成功步骤复用此前已成功且源码未变的对象，不是全库重新编译的数量。

CPU 当前 28/28 通过，CTest 123.69 秒；包含原 core Catch 1402 cases / 213461 assertions、Object/primitive/Proxy/Symbol、Promise/Async/realm、NodeFrame/Array.sort/Light、PMREM 异步消费者以及四个新增对照组。源码 3080 项及 1357 项依赖前后 SHA 均一致。Vulkan 19/19 通过，CTest 60.69 秒，源码与 1331 项依赖前后 SHA 一致；其中两项只执行源端 trace，validation layer 未在本轮证明。

当前库直接链接的新对照：freeze 76 + GC9 + heap3；isFrozen 76 + GC9 + heap3；RenderList/RenderLists 36 主场景 + 8 accessor/Proxy/重入场景 + GC9 + 导入失败缓存 + heap3；QuadMesh 25 + 元数据4入口 + GC15 + 导入失败缓存。原输入与真实源端输出全部逐字节不变，当前进程 PID、原始 stdout/stderr、严格比较结果和二进制 SHA 已保留。没有改编号、预消费随机数、归一化比较或延长原 180 秒子进程超时。Object 内建仅按测试协议核对错误构造器与任意抛值身份，未宣称 V8 引擎错误文案一致。

全部证明与本轮当前比较原件：`D:/Temp/surui/threecpp-node-manager-20261102/common-final-proof01/proof.json`。本轮是所选范围验收，未将 404 项 CPU 注册组、全库模块或完整现代 GPU 标为完成。固定上游、无 CEF/生产 JS 引擎约束及下方全部历史原件保持。

# 当前验收：Hash/节点数学与内部 payload，2026-11-02

- 基线 d0976bf9410ab3583e69307c0c11cb2ddecc3857，固定上游 11738a9d55e502fb484cefffcea3a66dc44e9fe9。冻结包15文件（9生产、4测试、2CMake）在56项 before/after 守卫通过后应用，实际CMake当前库构建，未使用私有override对象代替当前库。
- CPU25目标33步/53.58秒，GPU15目标22步/26.20秒均exit0。受影响CPU35/35通过（CTest 200.89秒），Vulkan相关19/19通过（58.61秒），无跳过。CPU注册总数399；未据本轮选择推断其他364项均已重跑。核心Catch实际1402 cases/213461 assertions；原生字符串/正则、heap退出、回调互操作及Node/Builder/TSL等受影响检查通过。
- 新注册的shader-math-functions检查实际69.204秒，原134场景严格绝对身份对照无差异，并执行source/native30GC和三heap。134输入、Node场景预期、Node30GC三原件SHA逐字节一致，无身份或错误消息归一化。独立native lifetime PID6464、heap PID50668各exit0，两个严格比较exit0，未重复134主场景。
- CPU3049源码+1341二进制/配置/固定源/候选依赖、GPU3049源码+1331依赖前后SHA不变；独立GC守卫3049源码+1342依赖不变。GPU19含两项Node源trace；其余范围限既有实际Vulkan路径，没有新增Khronos validation层通过证明。
- 源码审计写入及--check通过，审计单测5/5；固定1251模块中661有路径、590无路径，均不据文件存在标记完整。API清单保持原SHA。完整传统材质/光影/后处理、现代Nodes/TSL/节点材质/计算存储、宿主与三平台仍待实现及验收；NodeManager不计入本提交。
- 权威证据：`D:/Temp/surui/threecpp-shader-math-20261102/final-phase-proof01/proof.json`；两个JUnit在同phase的`current-regression-native01`；实际Hash当前库及probe快照在`final-phase-proof01/current-hash-native`。原134超时、14错误文本差异和旧阶段证据全部保留。下方记录不覆盖。

## 当前阶段验收与后续范围，2026-11-02

- 固定上游 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`；旧阶段基线提交 `bf7e49e3ba0e7166453c70b882fcd22545d9f90f`。新证据根目录 `D:/Temp/surui/threecpp-native-alignment-20261102`。下文历史记录只说明各自当时的执行快照。
- `integration01/proof.json` 证实 19 包已应用、770 个操作、758 个最终路径及全部最终 SHA 匹配。目录迁移、Object/基本类型、Interleaved/Lights、Fly/typed/host ownership、Vulkan 生命周期/HalfFloat、通用 TSL 元数据、默认对照修正和两个私有 unsigned token 声明已进入当前源码；完整 Hash/节点数学候选明确排除。包的私有验证不能自动充当当前统一链接后的结果。
- 旧基线 `post-build-cpu01/result.json` 已终态：414 项、405 过、9 失败、0 跳过；307 个 CPU 目标已构建。`post-build-vulkan01/result.json` 为 13/13、12 个 GPU 目标。2831 文件、旧二进制及构建配置前后不变。GPU 未启用 Khronos validation，机器缺验证层；不能称验证层通过。
- 旧阶段完整证据已归档到 `D:/Temp/surui/threecpp-foundations-final-20261102/archive02`，`COMPLETION.json` 的 archiveComplete/hashVerified 均为 true，FINAL-MANIFEST SHA 为 `ab5c7056b8ff302ad77c762857fc87cf35e74999e25a7e81284332972c5f31fb`。9 项原失败、全部原 fixture/expected/actual/GC、307+12 个旧 exe 均保留；失败的 archive01 也未覆盖。旧测试结果不能转移给当前新源码。
- 当前 `current-regression-plan01` 选择 CPU 94 目标、141 项注册检查与原 27 项默认绝对对照，共 168 项；原 relative 检查保留。GPU 15 目标、19 项注册检查：旧 13、两项新检查及四项额外既有注册，其中 binding-delete/instanced-index-bounds 为 Node 源 trace。当前构建终态：CPU 94 目标、420 步、694.09 秒及 GPU 15 目标均 exit 0；各自守卫 3041 项源码前后不变。GPU 19/19、0 跳过、56.52 秒，JUnit 为 `current-regression-native01/gpu19-junit.xml`；生命周期与 HalfFloat 各 9 组、106/701 断言实际运行于 RTX 3070 Laptop GPU。27 项默认绝对对照已终态 27/27、0 跳过、1162.09 秒，3041 源码及 1353 个二进制/配置/上游依赖前后未变；141 项注册回归也已终态 141/141、0 跳过、1515.86 秒，两组共 168 项 CPU 检查通过；不称 19 项均为独立硬件测试。
- 验证需保留 loader 迁移前后 core/addon 单测名称 multiset、所有原 argv/默认绝对模式、固定上游路径、source/binary/config 前后守卫，以及每项真实 PID、退出码、原始日志、JUnit 和 GC 输出。缺少 terminal/result 的命令只能记作待验。Interleaved 原比较器仍有原有 1e-11 容差，不能把该整组称为严格浮点一致。
- 当前实际 Catch 注册名称核对：旧 core/addons 为 2535/155，新构建为 1402/1288；按 248 个迁移 TU 的 1133 个名称 Counter 验证 core 移出、addons 移入和合计守恒。Catch 列表模式返回匹配数量，不是功能测试退出码；见 `unit-case-inventory01/migration-groups-proof.json`。关闭 addons 的独立 CMake 配置与 Ninja 依赖图核对通过；未据此声称该配置已原生构建。固定源审计单测 5/5、`port-audit --check` 通过；前两次使用错误 Node CLI 的原日志保留在 `test-port-audit01/02`。
- Hash 原两次 134 例在原 180000ms 限制下超时，原失败记录保持不变。`shader-tsl-private-native02` 与 `native-generator-passive-private-native01` 保留超时；独立 30 GC/三 heap、metadata48 及前缀严格通过各有独立范围。两个 unsigned token 声明没有解决主要 GC 耗时，不提高 timeout、不删输入、不以原理猜测代替实际性能证据。
- 后续三类纯装箱载荷 passive 实验 `boxed-primitives-passive-private-native01` 使用归档库与明确对象覆盖，未改共享源码、collector、RegExp 或原 134 输入/180 秒限制。整项对照在 86.64 秒结束，但仍有 14 处 TypeError.message 严格差异，故全套未通过；独立 30 GC 观察与三 heap 的实际输出严格通过。此结果只支持继续修复真实调用/IteratorClose 错误文本，不能冒充当前统一库或完整 Hash 验收。
- 后续 `shader-source-errors-private-native01` 已实际通过原 134 项完整严格对照（96.17 秒，绝对身份值、不归一化）及独立 30 GC/三 heap 严格检查；1701 守卫和私有二进制前后不变。修复为真实源 AST callee 诊断及通用 IteratorClose primitive 消息，未改 collector、RegExp、原输入或 180 秒上限。仍是归档库加明确覆盖对象的独立验证，尚未合入当前统一库。
- NodeManager 完整包及 host-turn 修正仍是独立候选；当前审计明确完整 Nodes.js/TSL.js re-export 初始化图未闭合，不能据直接依赖、129+21 场景草稿或源码结果声称已集成原生通过。其候选未进入上述 19 包。
- 659/1251（src 523/755、addons 136/496）是对应文件路径数，592 缺对应路径，不是实现完成率或完整模块验收数。传统完整纹理/材质/光照/阴影/后处理、现代计算/存储/编译链、剩余扩展和原生宿主仍待实现或验收。
- 所列原生结果为 Windows 快照。Linux/macOS、实体窗口输入及交互 Vulkan 联动须另验；无 CEF、嵌入浏览器或生产 JS 运行时桥，Node 仅作开发对照。

- 全部原生检查终态后，仅删除无引用、791 字节的重复 `fixtures/vulkan-half-float-clear.json`；被引用的 `expected-half-float-target.json` 保留且 SHA 不变。清理记录另存 `cleanup-overlay01`，不覆盖原 758 状态证明。清理后 CPU94 再构建为 no-op/exit 0，3040 源码前后不变；再核对原 1353 项二进制/配置/固定源依赖全部 SHA 不变。该删除不改执行逻辑，无需扩大或重复上述回归。

# 本轮验收：原生对象模型与 JavaScript 协议，2026-11-01

- 基线提交 `1e52494f`，固定 three.js `11738a9d55e502fb484cefffcea3a66dc44e9fe9`。Object3D/EventDispatcher/Layers、BufferGeometry 与三种派生 attribute、Quaternion/Euler、Mesh/Ray/Triangle、Material/MeshBasicMaterial 的管理对象逻辑已接入本轮 C++ 入口；另补 Function/apply、Generator、JSON、数值全局和所需 Math 运算。部分依赖仍是已明示的增量，不能将本轮通过外推为全模块、全运行时或全渲染一致。
- 最终 CPU 构建 111 个目标。所选回归 **159 项中 158 过、1 项失败**；本轮新增 13 组对照和 13 组生命周期检查全部通过。13 组当前语料共 **11955 cases**，包含保留的旧案例；严格比较特殊数值、类型、键、顺序及身份，未用 epsilon 放宽 Quaternion/Object3D。测试注册总数 339，本轮未执行其余 180 项。
- 唯一失败仍是 DataTexture/Morph：166 cases 中 17 例、546 个字段不同；529 个 Node.id 差 194，17 个 Texture.id 差 3，其他值/类型/键/长度差异零。完整导入初始化未闭合；保留原断言，不补编号、不扩大相对化范围。逐字段审计见 `data-morph-final03-allocation-audit.json`。
- 原生执行揭示并修复 Generator 抛值经 Promise 被误包 Error、Mesh/Triangle 所需真实 Vector2.addScaledVector 缺失、JSON callable revoked replacer 的 Node 26 行为，以及 JSONSyntaxError 未接入公共 SyntaxError 基类。Generator 原 389 例保留，新增 120 个 Promise 互操作例有修复前 120 失败/修复后通过的真实原生证据。JSON revoked replacer 明确是固定 Node/V8 兼容行为，不冒称规范算法顺序。
- Euler 首轮失败来自探针调用/快照/传输错误，修复测试后保留原 616 输入并增加 5 例；Object3D 的 -0 在 JSON 传输中丢失，双方真实计算结果均加特殊数值标签后严格对照。原失败、旧脚本及更正审计保留，未将这些改动冒充生产算法修复。11955 不等于新增测试数或完整覆盖证明。
- 最终 Vulkan **5/5 通过**：glslang 27、buffer 103、binding 46、RTX 3070 Laptop 1400、cube 60 检查。实际 validation=0，未启用验证层。这五项仅证明已有路径；完整传统材质/光照/阴影/后处理，以及现代 NodeMaterial/Nodes/TSL/计算/存储 GPU 路径仍待完成。
- 恢复时，用户 three.js 主目录已更新到 `fa01dd6ad164c48554f1bb9456f6500db052ec4f`。本轮不重置该目录，改用真实独立 worktree `D:/Temp/surui/threejs-pinned-11738a9-20261101`。Object3D 比较器新增显式 `--upstream` 并核验固定提交，输入/预期与二进制未改。测试前后 111 CPU + 4 Vulkan 二进制 SHA 一致；2892 个源码/测试/配置文件中仅这次参照路径修复涉及的 2 个测试文件改变，生产文件均与构建快照一致。
- 首轮 CPU 157/159（JSON 语法异常分类和既有编号差异），第二轮因暂停中断且有子进程异常，原件均保留；最终第三轮使用新输出目录，不覆盖历史。审计测试 5/5、port-audit --check、Euler/Material/MeshBasicMaterial 三项生成器 --check 和 diff --check 通过。文件覆盖仍为 595/1251，656 尚无对应文件；有文件不能当完成。
- 权威工作证据：[validation-final-summary.json](D:/Temp/surui/threecpp-object-model-20261030/validation-final-summary.json)、[CPU JUnit](D:/Temp/surui/threecpp-object-model-20261030/cpu-ctest03/junit.xml)、[Vulkan JUnit](D:/Temp/surui/threecpp-object-model-20261030/vulkan-validation02/junit.xml)、[源码与二进制复核](D:/Temp/surui/threecpp-object-model-20261030/resume-20261101/post-run-proof.json)。阶段提交后归档到 `D:/Temp/surui/threecpp-object-model-final-20261101`；仅 `freeze-final.json` 存在且 hashesVerified=true 才表示归档完成。
- 边界：无 CEF、浏览器或生产 JS 解释桥。动态字符串编译、BigInt、跨 realm、V8 深层递归资源限制与精确 GC 时机未完成；原 typed 接口及 Vulkan 桥继续保留。MathUtils/完整 Vectors/Matrices、相机、完整传统材质、Skeleton、变形网格、NodeMaterial 与 renderer lifecycle 后续候选尚未共同编译及原生验收，不计入本轮完成。全目标与三平台验收均未完成。

# 验证记录

## 当前追加验证：管理数学边界类、内建与数值存储回收，2026-10-31

- 固定上游 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`，基线 `2afb061`。Box3、Plane、Sphere、Frustum、FrustumArray 接入对应完整管理构造器/方法，共 **96 项类入口**；另补 19 个 Vector 依赖方法、clamp 与 Matrix4.getMaxScaleOnAxis 的真实动态 Math。旧 PlaneRuntime/SphereRuntime 合并回上游同名文件。完整 Vector/Matrix 和对象/几何体体系仍待补。
- 原生 Boolean 使用真实内部品牌、装箱、构造/newTarget、反射与 JSON 协议；安装真实 Boolean/Error。补 Math.min/abs，以及九种 Number TypedArray 的原始字节 fill/copyWithin。TypedArray 的 detached/resizable/length-tracking/shared/BigInt/Float16 **48 例**、Boolean 跨 realm/BigInt/Symbol 包装依赖 **10 例**仅有 Node oracle，未计原生通过。无 CEF、浏览器或生产 JS 执行桥。
- 本轮八组差分 **12842 场景全部通过**：Box3 1140、Plane 782、Sphere/Vector 1068、Frustum/FrustumArray 1190、保留的原 typed Frustum 14、Math 541、TypedArray 7412、Boolean 695；六项独立 lifetime 各三轮通过。数字描述本轮覆盖，含旧用例，不能换算整体完成率。原 typed Frustum 两文件保留 HEAD 原字节并单独注册；Plane 旧 690 输入/期望前缀保持。
- Sphere 首轮 5 项动态 Math 差异、Boolean 首轮 10 字段装箱/固定 V8 标签接收者差异、Plane façade 替换后私有构造器被 GC 的真实错误均已修复，原失败保留。Boolean 对齐固定 Node26.5 可观察行为，不宣称完整 ECMAScript 验收。
- 首轮完整 CTest01 在 132 项结束（131 过/1 编号失败）后主动停止自有进程树：TypedArray 在第7188个首 GC 前积累大量数值包装，整图按原生 owner 逐个重扫。旧 run 明确未完成；98 CPU+4 GPU 旧二进制和相关源快照、原始 LastTest.tmp 全保存。独立原样预期的 32/64/128/256 前缀诊断分别重扫125/253/509/1021次，不能把未完成原运行写成成功。
- GC 仅对**所有不可达 control block 的全部 aliases 都可信被动析构**时批量释放；任何活动或不可信组仍按原顺序逐 owner 重扫，保留原有 eligibility/外部 owner/子孙规则。正常 make_shared 数值存储和 View 使用私有来源标志；外部 shared_ptr/custom deleter 往返不自动升级。退休前准备 HostKey/容量，按精确原身份和 id 清缓存；最终审计后复核声明，批次后立即重扫。新增 **8 项**回归覆盖512组 aliases、外部保活、custom deleter、活动子孙复活、hooks改写、重入和同 owner 混合 aliases；原13项源字节前缀保持。专项 **23 cases / 3276 assertions** 通过。相同256前缀诊断由 **1021次/7.6867秒**变为 **3次/0.1510秒**；这是该诊断的实测，不外推完整程序加速比例。[诊断](D:/Temp/surui/threecpp-batched-mesh-20261028/typed-gc-scaling02/summary.json)。
- 私有存储布局变化后清除1691个旧 CPU .obj，**98 目标完整1445步**重新构建；最终所选 **133项：132过/1失败，625.65秒**，注册总数313。unit **2535 cases/220595 assertions**、geometry **35/403**全过；测试前后98实际二进制 SHA一致。[最终 JUnit](D:/Temp/surui/threecpp-batched-mesh-20261028/ctest-final-02.xml)、[完整输出](D:/Temp/surui/threecpp-batched-mesh-20261028/ctest-final-02-last-test.log)、[范围与二进制](D:/Temp/surui/threecpp-batched-mesh-20261028/validation-final-summary.json)。
- 唯一失败仍为 DataTexture/Morph：166例中的**17例失败**，共529个真实Node.id差194、17个Texture.id差3；非ID/类型/键/长度差零。未补分配、未扩大relative范围、未移除字段或标expected-failure；此前其他默认绝对分配缺口仍见历史阶段。[本轮逐字段审计](D:/Temp/surui/threecpp-batched-mesh-20261028/data-morph-final02-allocation-audit.json)。
- Vulkan01因实测95%内存中断自有构建，无测试结果；恢复02和最终Plane修复后的03分别5/5通过。GC布局变化后04同样清旧对象并完整重编，最终 **5/5通过，35.80秒**；glslang27/buffer103/binding46、RTX3070 1400/cube60。validation=0、验证层未启用，仅证明现有五项覆盖，现代 GPU 全链仍待补。[最终 GPU JUnit](D:/Temp/surui/threecpp-batched-mesh-20261028/vulkan-validation-04/junit.xml)、[完整输出](D:/Temp/surui/threecpp-batched-mesh-20261028/vulkan-validation-04/last-test.log)。
- 五新源码元数据生成器、审计单测5/5、port-audit --check与diff共八组检查通过；文档更新后另作最终diff检查。清单1251=partial424/missing517/Vulkan290/dependency20，595有文件不等于完整实现，renderers统一Vulkan标签不表示每个都无代码。后续完整Object3D/Mesh/BufferGeometry/Skeleton/BatchedMesh、NodeMaterial及现代Vulkan、传统完整材质光影后处理、addons/宿主/三平台仍未完成。
- 下一阶段 `D:/Temp/surui/threecpp-object-model-20261030` 的 Generator/Function、Quaternion、Euler、Math与全局数字候选尚未原生验收；Object3D/Geometry/JSON候选也不计本阶段完成。Function启动私有intrinsic、apply与固定V8 legacy访问器需显式合并当前GC改动，不能整文件覆盖。阶段提交后 freeze-phase.py 冻结源码、固定上游、98 CPU+4 GPU最终二进制及全部证据；旧快照只读。

## 当前追加验证：网格变形与管理资源，2026-10-28

- 固定上游仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`。13 个模块新增或升级真实管理入口：BufferAttribute、InstancedBufferAttribute、InstancedInterleavedBuffer、DataTexture、DataArrayTexture、StorageBufferAttribute、StorageInstancedBufferAttribute、StorageArrayElementNode、StorageBufferNode、Instance、Skinning、Morph、Batch。StorageArrayElementNode 及测试由旧 core 迁到源 utils 路径；保留 C++ typed 入口，并明确其桥接边界。没有 CEF、浏览器或 JS 执行桥。
- 最终 **90 个 CPU 目标**统一重链 **89 步**。所选 119 项首轮 **117 通过 / 2 失败，1042.69 秒**；实际 morph 属性表把普通扩展字段当成原生数组的错误已修复，定向 **35 cases / 403 assertions** 通过。随后全部目标重链，第二轮结果见下段；首轮原始 JUnit/日志保留，未标记 expected-failure 或移除失败用例。[首轮 JUnit](D:/Temp/surui/threecpp-mesh-deformation-20261028/ctest-final-01.xml)、[首轮完整输出](D:/Temp/surui/threecpp-mesh-deformation-20261028/ctest-final-01-last-test.log)、[定向修复](D:/Temp/surui/threecpp-mesh-deformation-20261028/morph-map-repair01.log)。
- 第二轮完整 **119 项：118 通过 / 1 失败，461.32 秒**。主 unit **2527 cases / 217393 assertions** 全部通过，geometry suite **35 cases / 403 assertions** 全部通过；唯一失败为下面列出的 DataTexture/Morph 分配编号。90 CPU / 4 GPU 二进制 SHA 与实际验证一致，生产/测试源码指纹未变。[最终 JUnit](D:/Temp/surui/threecpp-mesh-deformation-20261028/ctest-final-02.xml)、[完整输出](D:/Temp/surui/threecpp-mesh-deformation-20261028/ctest-final-02-last-test.log)、[范围与二进制摘要](D:/Temp/surui/threecpp-mesh-deformation-20261028/validation-final-summary.json)。
- 缓冲属性 **806/806**、基础依赖 **313/313** 为实际固定源差分；Instance **299/299**、StorageNodes **432/432** 使用明确 per-case actual Node.id 基线，Skinning **177/177 + 5 fresh** 另有显式 Texture/Source UUID 图位置 fixture，Batch **93/93 + 6 fresh** 使用实际 Builder 导入后的局部编号基线和非空宿主栈 fixture。所有其他字段、回调/转换/属性读取顺序及异常仍比较；这些范围不等于默认绝对编号或 GPU 一致。原缓冲 551/626/663/755、Instance251/299及 DataMorph/Batch 原始输入/期望前缀审计保留。
- DataTexture/Morph **166** 场景完整执行，fresh **3/3**、GC **3/3**；第二轮仍有 **17 场景失败**，逐字段只有 **529 个真实 Node.id**（source−native=194）与 **17 个真实 Texture.id**（差3），其他字段差零。初始4个 UUID fixture、后续旧探针中止157及 completeBuilder 证据均保留；没有扩大相对编号范围来让新增的实际 geometry/cache 用例通过。[最终逐字段审计](D:/Temp/surui/threecpp-mesh-deformation-20261028/data-texture-morph-relative02-allocation-audit.json)。完整 NodeBuilder/NodeMaterial 导入初始化及绝对资源编号仍待实现。
- 额外绝对模式不归一化：Instance **138/299 场景、2431 Node.id** 差193；Storage **37/432、82 Node.id** 分别差33/356；Skinning **136/177、20310 Node.id** 分别差116/−6/33/11，另 Texture UUID23/Source UUID72；Batch **12/93 Builder 场景、1488 Node.id** 差129，其余81场景和6fresh完全一致；DataMorph **29/166、769 Node.id** 差194、17 Texture.id差3，3fresh完全一致。各组非 ID/UUID 叶值差零，结构与原始失败结果全保留。Instance 默认快照本身略去随机 UUID，不能据此声称 UUID 全一致。DataMorph/Batch 的补充绝对运行使用 CPU03、属性表扩展字段修复前的二进制；主套第二轮验证 CPU04 最终二进制。[Instance](D:/Temp/surui/threecpp-mesh-deformation-20261028/instance-absolute01/field-audit-summary.json)、[Storage](D:/Temp/surui/threecpp-mesh-deformation-20261028/storage-nodes-absolute01/absolute-field-audit.json)、[Skinning](D:/Temp/surui/threecpp-mesh-deformation-20261028/skinning-node-absolute01/absolute-field-audit.json)、[Batch](D:/Temp/surui/threecpp-mesh-deformation-20261028/batch-host-absolute02/field-audit-summary.json)、[DataMorph](D:/Temp/surui/threecpp-mesh-deformation-20261028/data-texture-morph-host-absolute02-validation.json)。
- 真正修复了动态 Math.max 调用顺序、generateUUID 的四次动态 Math.random、InterleavedBuffer 序列化动态 Array.from/Uint32Array 与对象字面量 own data、Symbol 缓存键，以及 Float16 私有桥接类型判断受公开 @@hasInstance 改写的问题。新增内部槽以保留管理对象外观与惰性 typed 桥；morphAttributes 的 map/array 共享存储与原生所有权独立于 geometry，copy 替换 map 并保留空列表。相关 descriptor、异常、别名、独立保留和循环回收测试进入实际 suite。Native Skeleton.computeBoneTexture 仍是 typed 桥；完整 managed Skeleton/BufferGeometry/BatchedMesh 并未因此完成。
- Vulkan 最终验证02按同一最终源码增量 **6 步**，**5/5 通过，48.71 秒**：glslang27、buffer103、binding46、RTX3070 1400 assertions、cube60。`validation=0`，验证层未启用。范围仅为现有传统路径，未证明新增节点的完整现代 GPU、存储/计算或全部材质渲染。[JUnit](D:/Temp/surui/threecpp-mesh-deformation-20261028/vulkan-validation-02/junit.xml)、[完整日志](D:/Temp/surui/threecpp-mesh-deformation-20261028/vulkan-validation-02/last-test.log)。
- 审计 **1251**：partial **424**、missing **517**、Vulkan pending **290**、dependency **20**，解析错误零。src **511/755**、addons **84/496**，**595 有文件 / 656 无文件**，其中587成对、8仅头文件；不能当功能完成率。审计单测 **5/5**、最终 `--check`、**13 个源码元数据生成器**检查通过。NodeMaterial **26/26 直接依赖已有实际入口定义**，本体、完整递归导入/资源/宿主行为仍未闭合。[剩余范围](D:/Temp/surui/threecpp-mesh-deformation-20261028/remaining-scope-audit.json)。
- 下一阶段按真实源码补齐 BatchedMesh 的管理构造、纹理/多绘制资源与剔除排序，再闭合 NodeMaterial/节点材质与现代 Vulkan。Math、TypedArray、Box3 候选及 oracle 位于独立下一阶段目录，尚未应用或编译，不能计入本阶段完成。传统完整材质/光照/阴影/后处理、addons、原生宿主、三平台及完整绝对一致性仍待完成。

## 当前追加验证：材质引用、切线与裁剪前置，2026-10-28

- 固定上游仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`。实现 19 个真实模块：ReferenceNode、MaterialReferenceNode、MaterialNode；ModelViewProjectionNode、VertexColorNode、ClippingNode、LoopNode；LightingNode、LightingContextNode、AONode、IrradianceNode、EventNode；TangentUtils、Tangent、Bitangent、AccessorsUtils、Packing、NormalMapNode、BumpMapNode。七个旧 core helper 及测试合并迁到对应 accessors/display/utils，没有空占位或旧路径转发。BumpMap 导出键顺序按实际 namespace 差分修正为 bumpMap→default。
- **69 个 CPU 目标完成统一构建**，最终源码统一重链 74 步；之后仅修复宿主栈探针并定向重编 2 步。所选 **93 项 CTest 首轮 92 通过 / 1 失败，356 秒**；失败是测试宿主回调提前失去 heap keeper，修复后该项 **1/1 通过，26.88 秒**。其余 68 个目标二进制 SHA 与首轮完全相同，保留原始失败 JUnit，不能写成单轮 93/93。CPU unit **2523 cases / 217356 assertions**。[原始 JUnit](D:/Temp/surui/threecpp-material-node-20261028/ctest-final-01.xml)、[原始完整输出](D:/Temp/surui/threecpp-material-node-20261028/ctest-final-01-last-test.log)、[定向修复](D:/Temp/surui/threecpp-material-node-20261028/ctest-tangent-repair-01.xml)、[组合与二进制审计](D:/Temp/surui/threecpp-material-node-20261028/validation-final-summary.json)。所有初次声明/缺头/const 编译失败均保留。
- Reference/MaterialReference **402/402** 在显式相对 Node.id 范围通过，另 **3 heap/GC**；原 362 输入/预期前缀不变。新增 8 个具备真实宿主协议的 Builder 用例全部完成三阶段，原 8 个抽象宿主异常用例仍保留。Array 整对象替换、getter、缺失与异常顺序也已比较。默认绝对仍 **259 cases / 453 个真实 Node.id** 差 **181**，其余字段差零。首轮快照错误使用可替换 global.Array 的 fixture 修正与原始结果全保留。[审计](D:/Temp/surui/threecpp-material-node-20261028/reference-material-final-validation-audit.json)。
- MaterialNode **477/477** 显式相对范围、**5 个独立 Map 导入协议**及 **3 heap/GC** 通过；原 468 输入/预期前缀不变，新增 9 个 Builder 三阶段成功。缓存、全部 scope/工厂、真实 Reference/NormalMap/BumpMap 图及两个普通回调接入实际实现；纹理成功例验证资源属性/声明路径，不声称完整采样着色器或 GPU。默认绝对 **316 cases / 666 个 Node.id** 差 **39**，非 id 差零。[审计](D:/Temp/surui/threecpp-material-node-20261028/material-node-final-validation-audit.json)。
- MVP/VertexColor/Clipping/Loop **1019/1019** 显式相对范围通过；**3 heap/GC**、额外 **18 UTF-16**、主套 **30 UTF-16** 及真实 Fn 回调元数据通过。原 1019 输入/预期逐字节保留，原 979 前缀不变。默认绝对 **127 cases / 257 Node.id**，native−source **−249**，非 id 差零；MVP 导入图五个绝对 id 原本就一致。首轮三个 MVP receiver 字段为宿主 fixture 捕获旧 context，改成读取调用时真实 context 后通过；生产未改该逻辑。Builder 覆盖包括 Loop 68、MVP 3、Clipping 78 组完整生成。[审计](D:/Temp/surui/threecpp-material-node-20261028/model-vertex-clipping-loop-final-audit.json)。
- Lighting/Event **513/513 + 5 fresh imports + 5 heap/GC** 通过显式 relative integration；**21 个真实 Builder** 全部三阶段成功。默认仅这 21 cases / **141 Node.id** 差 **356**，其余差零；没有把 void 图成功当成具体灯光 GPU 输出。[逐字段证据](D:/Temp/surui/threecpp-material-node-20261028/lighting-event-absolute01/field-audit.json)。
- Tangent/Normal/Bump 七模块 **750/750 + 7 fresh imports + 3 heap/GC** 在显式 relative integration 与 **fixture-host-stack** 范围通过。原 729 输入/预期全等，新增 21 个具备相机/几何/材质协议的 Builder 全部三阶段成功；合计 54 个中 **30 成功、24 保留原抽象宿主异常**。默认绝对仍 **21 cases / 396 Node.id** 差 **96**，另 case95 为原生默认宿主栈与 Node 宿主的 **59 字段**差异。测试分别由 JS Error.prepareStackTrace 和 C++ setNodeStackCaptureFunction 提供相同非空 fixtureHost 栈，保留全部 frame/console 字段；未删除或抹空错误栈。修复探针前后，默认 actual 重放完全相同。该宿主适配不代表默认 CallSite、引擎栈或完整 ESM 导入已对齐。[完整范围](D:/Temp/surui/threecpp-material-node-20261028/tangent-normal-bump-final-validation-audit.json)。
- 补真实 String.prototype.includes（UTF-16、IsRegExp、转换/异常顺序）、每 heap 的可配置 Array/Map/Math/String 全局入口。Reference 动态读取 Array.isArray，Material 按源动态 new Map，Loop 读取 String.fromCharCode/charCodeAt。Math 当前提供 sin/cos；String 提供 call/new/fromCharCode 和共享 StringData 原型，其他 Math/静态 String API 仍待补。callableBuiltinConstructor 支持初建时注入实例原型，默认路径保留既有 RegExp 行为。没有 CEF、浏览器或 JS 执行桥。
- 最后生产源码 Vulkan **6 步增量构建、5/5 CTest 通过，31.05 秒**；此前 434 步和 8 步构建及两轮回归也完整保留。RTX 3070 Laptop GPU 主用例 **1400**、cube **60** 断言，glslang **3/27**、buffer **12/103**、binding **46 checks** 通过。仍为 `validation=0`。本轮新节点未形成完整现代 GPU 渲染闭环，不能声称其像素、阴影或计算路径通过。[最后 GPU 日志](D:/Temp/surui/threecpp-material-node-20261028/vulkan-validation-03/ctest-console.log)、[JUnit](D:/Temp/surui/threecpp-material-node-20261028/vulkan-validation-03/junit.xml)。
- 审计仍 **1251 模块**：partial **418**、missing **523**、Vulkan pending **290**、dependency **20**，解析错误零；src **503/755**、addons **84/496**，**587 有文件 / 664 无文件**，不是功能完成率。审计单测 **5/5**、`--check` 与 **8 个源元数据生成器 --check** 通过；仍未将任何模块登记为完整验收。
- 下一步：NodeMaterial **26 直接 imports：22 有真实入口 / 4 缺失**，为 Instance、Batch、Skinning、Morph。递归审计已核 20 个既有入口及 7 项前置缺口；还需管理 DataTexture/DataArrayTexture、instanced 属性、StorageArrayElement→StorageBuffer、Vector4.fromBufferAttribute 和必要全局，并补 Skeleton.computeBoneTexture/BatchedMesh 桥。其后才能接真实 NodeMaterial fallback、完整绝对导入和现代 Vulkan。完整传统材质/灯光/阴影/后处理、现代计算/存储/Tint、剩余 addons/宿主/跨平台仍未完成。[直接依赖](D:/Temp/surui/threecpp-material-node-20261028/next-node-material-after-material-accessors-audit.json)、[递归缺口](D:/Temp/surui/threecpp-material-node-20261028/next-node-material-recursive-gap-audit.json)。

## 当前追加验证：纹理采样、立方体与视口深度节点，2026-10-28

- 固定上游仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`。新增真实 TextureNode、CubeTextureNode、ReflectVector、MaterialProperties、ViewportTextureNode、ViewportDepthTextureNode、ViewportDepthNode，覆盖源方法、工厂、顶层资源、图与共享缓存。旧 core 视口辅助文件及三个测试合并迁入 display 路径。补真实管理 DepthTexture/FramebufferTexture、Matrix4.makeRotationFromEuler 六种顺序，以及必要反射与 instanceof 协议；没有 CEF、浏览器或 JS 执行桥。
- **64 个 CPU 目标、329 步统一构建**，末次独立探针修复另存日志；最终所选 **83/83 CTest 通过，349.85 秒**，CPU unit **2523 cases / 217356 assertions**。保留初始 const/缺头编译失败、metadata 探针失败、相对资源范围及预演污染的全部原始证据。[最终 CTest](D:/Temp/surui/threecpp-texture-node-20261028/ctest-final-01.log)、[JUnit](D:/Temp/surui/threecpp-texture-node-20261028/ctest-final-01.xml)、[完整输出](D:/Temp/surui/threecpp-texture-node-20261028/ctest-final-01-last-test.log)。
- TextureNode 的 **586/586** 在显式相对 Node/新纹理分配编号范围通过，另 **3 fresh heap/GC**。涵盖全部源方法、六工厂、47 个函数源码切片、42 个真实 UV Fn body、26 个真实 Builder 联测。默认绝对仍 **282 cases / 840 Node.id** 差 **356**，两个真实纹理分配字段差 **3**；其余字段差异零。原 496 输入前缀保留，18 个预期只修正四个随机 UUID fixture；原证据及逐字段修正审计完整保留。JS 自动 cutpoint 预演移入独立进程，避免先消耗纹理编号和污染 warnOnce；未修改生产算法、counter 或补造分配。[范围与原始失败](D:/Temp/surui/threecpp-texture-node-20261028/texture-node-final-validation-audit.json)。
- Cube/Reflect/MaterialProperties 的 **620/620 + 6 fresh import callback metadata**、**3 heap/GC** 通过。真实三 Uniform/共享矩阵、回调 getter/异常/同步重入和六 Euler 顺序已比较。默认绝对仍 **151 cases / 682 fields** 不同，其中 **597 Node.id** 差 **181**、**85 Texture.id** 差 **2**；无其它字段差异。最终二进制重放旧绝对输入与旧 actual 完全相同。显式资源模式只对实际 `isTexture===true` 快照中、真实导入后基线之后的 id 作相对比较，导入前 EmptyTexture 保留绝对编号；默认 620 input/expected 不变。[审计](D:/Temp/surui/threecpp-texture-node-20261028/cube-reflect-material-properties-final-audit.json)。
- Viewport 三模块 **772/772 + 3 fresh imports + 3 GC** 在显式 relative integration 范围通过。默认绝对 **724** 场景完全一致，**48 cases / 198 Node.id** 差 **247**；Texture/Source 编号、非 id 字段、缺失/额外字段及数组长度均无差异。54 个真实 Builder 场景中 **30** 个完成三阶段，另 **24** 个保留上游 fixture 缺协议时的异常边界；不把异常场景算 shader 成功。类/方法/回调源码保留原 CRLF。[详细范围](D:/Temp/surui/threecpp-texture-node-20261028/viewport-final-parity.json)。
- 纹理/反射/instanceof 依赖 **619/619 默认绝对差分**、**3 heap/GC** 通过：DepthTexture/FramebufferTexture 动态 super/newTarget、copy/JSON、错误及部分状态；Object 三个静态反射方法保留 ownKeys/descriptor 和 key 转换时机；Function.prototype@@hasInstance 包含 bound delegation、Proxy、动态 prototype 与自定义方法。原生宿主全局按 heap 提供可配置能力，ImageBitmap 缺失按源抛 ReferenceError，未伪造品牌判断。[依赖范围](D:/Temp/surui/threecpp-texture-node-20261028/dependencies-final-parity.json)。
- Vulkan 独立目录按本阶段实际源完成 **415 步构建**、**5/5 CTest 通过，31.67 秒**。RTX 3070 Laptop 主用例 1400、cube60、glslang27、buffer103 断言及 binding commands 回归通过。仍为 `validation=0`，本轮没有把新节点连接完整现代 GPU 渲染链，不能据此宣称新节点像素或全部材质通过。[Vulkan 日志](D:/Temp/surui/threecpp-texture-node-20261028/vulkan-validation-01/ctest-console.log)、[JUnit](D:/Temp/surui/threecpp-texture-node-20261028/vulkan-validation-01/junit.xml)。全部新日志/JUnit 位于本阶段，旧冻结证据只读。
- 审计 **1251**：partial **399**、missing **542**、Vulkan pending **290**、dependency **20**，解析错误零。src **484/755**、addons **84/496**，**568 有文件 / 683 无文件**。审计单测 **5/5**、`--check` 与四个新源元数据生成器检查通过。仍无模块登记完整验收；文件覆盖不是功能完成率。
- 剩余：完整 NodeMaterial/ReferenceNode/MaterialReferenceNode/MaterialNode、真实 RenderObject/NodeManager 调度、现代 Vulkan/计算/存储/Tint、传统完整材质/灯光/阴影/后处理、全部 addons/宿主/跨平台。管理对象与旧 typed Vulkan adapters 尚未统一；ambient ImageBitmap 由原生宿主提供构造器，图像解码平台能力仍待补。完整 ESM 导入图及绝对编号、全局内建/装箱/跨 realm 继续逐项验证。下一直接依赖审计为 NodeMaterial **26 imports：14 有真实入口、12 缺失**，ReferenceNode 是可优先移植的真实前置模块。[下一阶段依赖](D:/Temp/surui/threecpp-texture-node-20261028/next-node-material-after-textures-audit.json)。

## 当前追加验证：材质运行时、访问节点与 Observer，2026-10-28

- 固定上游仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`。最终统一 **60 个 CPU 目标、106 步**，所选 **75/75 CTest 通过，361.06 秒**；CPU unit **2523 cases / 217356 assertions**。此前两轮真实失败（缺失 Object.defineProperty、错误 Proxy 原型遍历）及修复、fixture 错误均保留，不能把初始失败当通过。[最终日志](D:/Temp/surui/threecpp-material-accessors-20261028/ctest-final-03.log)、[完整输出](D:/Temp/surui/threecpp-material-accessors-20261028/ctest-final-03-last-test.log)、[JUnit](D:/Temp/surui/threecpp-material-accessors-20261028/ctest-final-03.xml)。
- Material 新增真实可继承管理构造器、全部源方法/访问器、默认值、setValues、copy/clone、toJSON/fromJSON、事件及可观察方法源码。构造/JSON 方法由开发期生成器静态译为 C++ 语句，运行不执行 JS。Constants 提供 **211 导出、7 个共享可变对象**与私有绑定。**1099/1099 + 11 fresh intrinsic + 2 GC** 通过，Material.id 为绝对比较；原 **819/1018/1026** 输入/期望前缀均不变。[最终范围与 SHA](D:/Temp/surui/threecpp-material-accessors-20261028/material-runtime-final-parity.json)。
- 差分实际修复 for-in 的 Proxy 描述符时机、普通属性枚举性变化、String/Number 装箱、TypedArray 数字索引，严格删除 primitive cache、Array/Object 稳定绑定、动态 Object.defineProperty 及 id 消耗顺序、两种 map 回调源码、Color.getHex 半整数邻域舍入。新增真实 Object.defineProperty 内建，**73** 项直接协议覆盖 target/key/descriptor、六字段 has/get、访问器与失败部分状态。不存在 JS AST 解释器或 JS 执行桥。[审查与失败记录](D:/Temp/surui/threecpp-material-accessors-20261028/material-static-review-audit.json)。
- Position/Normal 的真实 Fn、图及 41 个 Builder 场景在显式 relative integration 范围 **580 + 2 fresh + 2 GC** 通过。默认绝对仍 **18 cases / 143 Node.id** 差 **198**，其余字段一致；该缺口不计通过。UV、TextureSize、MaxMipLevel、FrontFacing 默认绝对 **511/511**、**3 fresh GC** 通过，54 个真实 Builder 场景生成结果。Normal、FrontFacing、MaxMipLevel 及旧测试移入与上游相同目录，旧 core 文件删除。
- NodeMaterialObserver 新增真实 **13 方法、73 项共享刷新属性、4 个模块 WeakMap**、实例缓存、dispose 与刷新重入。**753/753** 显式相对纹理资源编号范围通过；另 **66/66** 边界绝对通过，**3 fresh heap + live ephemeron GC** 通过。原 687 绝对场景中 **32 cases / 55 Texture.id** 叶值差 **4**，其余字段、事件、结果完全相同。相对模式仅对实际 material.map 纹理快照使用真实 Texture 基线，不改 counter/id；geometry/attribute 和其它字段保持绝对。[默认缺口](D:/Temp/surui/threecpp-material-accessors-20261028/observer-absolute06-field-audit.json)、[相对证据](D:/Temp/surui/threecpp-material-accessors-20261028/observer-relative02/differences.json)。
- 原生几何包装新增实时 drawRange，Vector2 host alias 新增 width/height，Euler host 新增源顺序 equals。几何/对象原生回归 **27 cases / 325 assertions**，数学/灯光 **12 / 82**。修复 OrdinarySetPrototypeOf 对 Proxy 的额外 getPrototypeOf，及真实 TypedArray 缺失 canonical numeric index 的 Get/Has 原型终止；**923/923 Proxy 差分 + GC** 通过，旧 883/886 输入/期望前缀不变。[协议证据](D:/Temp/surui/threecpp-material-accessors-20261028/native-proxy-923-final-audit.json)。
- Vulkan 在既有独立构建目录按最终源码完成追加 **69 步**，4 个实际二进制、所选 **5/5 CTest 通过，35.84 秒**。命令/JUnit/CTest 日志均在本阶段独立目录，未覆盖旧阶段证据；此为既有 Vulkan 路径回归，未启用 validation layers，不构成新增全部节点的 GPU 或像素一致性验收。[GPU 日志](D:/Temp/surui/threecpp-material-accessors-20261028/vulkan-validation-02/ctest-console.log)、[GPU JUnit](D:/Temp/surui/threecpp-material-accessors-20261028/vulkan-validation-02/junit.xml)。
- 审计 **1251**：partial **392**、missing **549**、Vulkan pending **290**、dependency **20**，解析错误 **0**。src **477/755**、addons **84/496**，**561 有文件 / 690 无文件**；无模块登记完整验收，文件比例不是功能完成率。审计 **5/5**、`--check` 与两个生成器检查通过。
- 边界：管理 Plane 仅本轮所需 copy/equals/clone/toJSON/fromJSON；Color/数学完整原型仍未补齐。新管理 Material 与旧 typed Vulkan host adapter 并存，尚未完成统一渲染入口。Observer 的 RenderObject/LightsNode 仍是宿主记录/方法，Instanced/Batched 特有字段用源形状 fixture；真实 SpotLight 的 map fixture 安装普通可写 data property，旧 typed setter 接 managed Texture 的缺口不计完成。Observer 的全部 exotic for-in、Boolean/Symbol boxing、完整全局内建替换/跨 realm、ESM namespace/loader、完整 TextureNode/NodeMaterial 与现代 Vulkan 仍待完成。Size/Mip 联测使用真实 Texture/UniformNode 与 Builder 方法适配，不是完整纹理节点或 GPU 链。

## 当前追加验证：场景访问节点、UniformArray 与更新协议，2026-10-28

- 固定上游仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`。统一实际构建 **54 个 CPU 目标、117 步**；后续若有单目标 fixture 性能重链，保留独立构建日志。所选 **65/65 CTest 通过，88.39 秒**；CPU **2523 cases / 217356 assertions**。这是当前登记范围的回归。原始证据：[CTest](D:/Temp/surui/threecpp-node-material-inputs-20261028/ctest-final-01.log)、[完整输出](D:/Temp/surui/threecpp-node-material-inputs-20261028/ctest-final-01-last-test.log)、[JUnit](D:/Temp/surui/threecpp-node-material-inputs-20261028/ctest-final-01.xml)。
- 实际移植 BufferNode、UniformArrayNode、私有 UniformArrayElementNode 与 BuiltinNode：typed buffer 填充、矩阵 padding、任意值读取顺序、更新回调与构建协议。默认绝对 **481/481** 差分通过，另 **3** 个 fresh heap/GC/私有绑定/复制 owner 检查通过。Buffer 首次加载顺序按源先 UniformNode，再 TSLCore；没有填补分配次数。[证据](D:/Temp/surui/threecpp-node-material-inputs-20261028/uniform-buffer-absolute02/differences.json)。
- AttributeNode 接入真实构造器、工厂、geometry 属性推导、varying、缺失属性告警及 super 序列化；默认绝对 **199/199** 与 **3** 个 fresh heap/GC 检查通过。新增 12 个 configured Builder 场景均实际生成代码。差分捕获并修正旧 NodeBuilder.addChain 误执行上游注释内的 indexOf/递归告警；初始失败证据保留。[证据](D:/Temp/surui/threecpp-node-material-inputs-20261028/attribute-absolute02/differences.json)。
- Camera 提供源 10 导出、7 个 once Fn、14 个缓存；Screen 提供真实类及 9 导出，覆盖数组相机、多视图、viewport、DPR、更新与动态枚举。**324** 项在显式 relative integration 范围通过，另 **2** 个 fresh 完整导入和 **2** 个空 realm/GC 检查通过。默认绝对仍 10 个场景/28 个 Node.id 差 311，其余字段一致；relative 基线位于真实 Builder 模块导入后、实例构造前。12 个 Builder 场景中，5 个 Screen 坐标分支依赖抽象 getFragCoord 的 fallback；不得当作具体后端坐标或 GPU 验收。[相对证据](D:/Temp/surui/threecpp-node-material-inputs-20261028/screen-camera-relative02/differences.json)。
- Object3DNode/ModelNode 实现 6 scopes、真实 Uniform/Sphere 更新、全部 Model 导出、normal/inverse、highp、数组相机与多视图回调。**310** 项显式 session-relative 通过；**3** 个 fresh heap/GC/façade/wrapper 检查通过。前 278 项完整元数据、工厂、数值、getter/异常、序列化与回调默认绝对通过；32 个真实 Builder 场景全部生成代码，其中 28 项仅 uniform.node.id 差 280。session 基线覆盖 Builder 阶段真实新分配及跨例缓存复用；模块顶层节点保留绝对检查。原 302 项默认 input/expected/actual 前缀完全保留。修复 Model 私有弱缓存把 undefined 误判为已初始化对象的问题。[相对证据](D:/Temp/surui/threecpp-node-material-inputs-20261028/object-model-relative02/differences.json)。
- 补管理 Vector2/3/4 与 Matrix3/4 的实际标量、矩阵、逆/转置、法线及缩放运算；管理 Sphere 增加真实构造器、copy/applyMatrix4。**706** 个固定上游场景通过，覆盖别名、奇异矩阵、非有限数、负零、任意值转换、动态方法和异常部分写入；旧数学构造器 **438** 项回归通过。管理 Sphere 仍只含上述方法，管理数学原型其余缺口继续保留；原有数值 C++ 数学类不据此登记完整验收。[证据](D:/Temp/surui/threecpp-node-material-inputs-20261028/scene-math-run01/differences.json)。
- 修复 Node 构造器 3 次 NONE 及 onFrame/Render/ObjectUpdate 的动态枚举读取，保留 callee 先于参数求值。新增 **226** 项 + **2** 个 fresh façade 替换场景默认绝对通过，原 Node674 保留。NodeFrame 同样按源 FRAME→RENDER→OBJECT 短路读取私有可变枚举；原 **800** 项 input/oracle 前缀保持，追加后 **1673** 项及原 **8** 个 GC 快照通过。覆盖严格比较、getter、异常、重入、跨步突变与私有导入隔离；测试中重复 GC 的性能调整及首轮输出独立保留。[Node](D:/Temp/surui/threecpp-node-material-inputs-20261028/node-update-types-run01/differences.json)、[NodeFrame 前缀](D:/Temp/surui/threecpp-node-material-inputs-20261028/node-frame-mutable-oracle01/legacy-prefix-audit.json)。
- 在此前独立干净 Vulkan 目录上，更新本阶段实际源码并完成 **138 步增量构建**，**5/5 Vulkan CTest 通过，31.19 秒**。RTX 3070 Laptop 主用例/立方体回归、glslang 编译及 buffer/binding commands 均通过；运行环境仍 `validation=0`。本阶段未改 GPU 渲染算法，新节点尚未全部接现代 Vulkan。[构建](D:/Temp/surui/threecpp-node-material-inputs-20261028/build-vulkan-01.log)、[GPU 原始输出](D:/Temp/surui/threecpp-node-material-inputs-20261028/ctest-vulkan-01-last-test.log)。
- 最终两套默认绝对比较共 **634** 场景，**38** 项/ **56** 字段仅真实 Node.id 不同，非 id/缺字段/数组长度差均零。原始 input/expected/actual/differences 和 SHA 全保留，旧 302 场景审计另存历史；没有补造 Node 分配。此前 TSLBase/RenderOutput 等默认完整导入图仍待验收。[精确分类](D:/Temp/surui/threecpp-node-material-inputs-20261028/absolute-import-graph-pending.json)。
- Builtin/Object3D/Model 与单测迁至 accessors，Screen 与单测迁至 display，CameraNames helper 合并至 accessors/Camera；旧 core 文件删除，没有空目录或转发占位。审计 **1251 模块**：partial **385**、missing **556**、Vulkan 待实现 **290**、依赖待验 **20**，解析错误零；对应文件 src **470/755**、addons **84/496**，共 **554**，**697** 无对应文件。审计单测 **5/5**、--check 及 TSLBase 25模块/217导出生成器通过。文件存在不代表功能完成；仍无模块登记完整验收。
- 证据处理纠错：本轮复用脚本时漏改 Vulkan JUnit 路径，覆盖了上一阶段 threecpp-tsl-output-20261028/ctest-vulkan-01.xml；原 2329 字节 XML 未找回。旧冻结清单逐项复核 4294 件，仅此 1 件不符，其余 4293 件（含旧源码、二进制与原始日志）SHA/字节数未变。新报告已逐字节复制到本阶段正确目录并修正脚本；旧清单未修改，不能再声称旧快照所有文件均完整。完整新旧 SHA 与副本搜索记录见[覆盖审计](D:/Temp/surui/threecpp-node-material-inputs-20261028/historical-junit-overwrite.json)。NodeFrame 另以带输出目录的单项 CTest 1/1（15.23 秒）补齐 1673 项 actual 与 8 个 GC 工件；原 800 前缀和首次中断的 input/expected SHA 全保持。
- 下一步仍需真实 Material/NodeMaterial 及其余依赖、完整现代 Vulkan/计算/存储/编译链、传统完整材质/光照/阴影/后处理、剩余 addons、宿主及跨平台验收。禁止 CEF/浏览器/JS 执行桥。阶段源码、实际二进制与全部证据提交后冻结，完整目标保持未完成。

## 当前追加验证：TSLBase、属性/计算节点与颜色输出链，2026-10-28

- 固定上游 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`。build-06 实际重编/链接 48 个 CPU 目标；所选回归 **55/55 CTest 通过，85.97 秒**。CPU **2528 cases / 217372 assertions**，String/RegExp **12/158**。这是登记范围的回归，不代表整个 three.js 验收完成。[CTest](D:/Temp/surui/threecpp-tsl-output-20261028/ctest-final-01.log)、[原始输出](D:/Temp/surui/threecpp-tsl-output-20261028/ctest-final-01-last-test.log)、[JUnit](D:/Temp/surui/threecpp-tsl-output-20261028/ctest-final-01.xml)。
- TSLBase 按真实源顺序接入 **25 模块、217 导出**，新增生成器并验证固定上游。**484** 项在明确 relative 范围通过；217 导出元数据、源绑定身份、别名、3419 个 Node.prototype 描述符及 28 个实际工厂图均已绝对通过。仅 4 个 Builder 场景的 5 个 id 字段仍差 356。另 **3** 个 fresh heap/私有导入/GC 检查通过。完整 ESM loader/TDZ、全部 Nodes/Three.TSL 和 NodeMaterial 依赖仍待实现。[相对结果](D:/Temp/surui/threecpp-tsl-output-20261028/tsl-base-relative03/differences.json)、[绝对失败](D:/Temp/surui/threecpp-tsl-output-20261028/tsl-base-absolute03/differences.json)。
- BufferAttributeNode 接真实 InputNode、TypedArray 共享缓存、InterleavedBuffer/Attribute、矩阵列拆分与工厂/链。**402** 项显式 `--relative-integration-node-ids` 通过；其中 390 项不含 Builder，绝对编号一致，12 个真实 Builder 三阶段均成功，结果 id 仍差 356。另 **3** 个 fresh realm/GC/构造器隔离检查通过。底层两个 Interleaved 类型改为稳定私有构造器和弱 TLS，修复 prototype.constructor 改写及 heap 退休问题。[结果](D:/Temp/surui/threecpp-tsl-output-20261028/buffer-relative03/differences.json)。
- IndexNode、ComputeNode 的真实类、六个顶层索引对象、工厂/链、Uniform/count 更新与回调协议默认绝对 **323/323** 通过，含 30 项真实 Builder 场景。两个 wrapper 的复制构造/赋值重绑 JSMember owner，销毁、原存储重用、GC 及实时回调 **8/8** 通过。此证据不表示 Vulkan compute dispatch/storage/sync 已完成。[默认差分](D:/Temp/surui/compute-index-node-20261028-validation-absolute02/differences.json)、[复制生命周期](D:/Temp/surui/compute-index-node-20261028-wrapper-copy-lifecycle02.json)。
- ReferenceBase/Element、RendererReference、ToneMapping 接真实管理对象；ReferenceElement 按源移到 accessors，合并旧 core helper。ToneMapping hash 改为真实 53 位 hash。**461** 项显式 relative 与 **4** 个 fresh wrapper 通过，默认 3 个 Builder 图仅 6 个 id 字段差 356；3 个 Builder 都实际生成代码。InspectorBase/InspectorNode 默认绝对 **616** 项、**2** 个 fresh wrapper、**2** 个 fresh heap/GC 通过，覆盖 callback receiver、严格条件、dispose 重入与异常；不包括 Inspector UI/GPU 采样。[Reference](D:/Temp/surui/threecpp-tsl-output-20261028/reference-tone-mapping-relative03/differences.json)、[Inspector](D:/Temp/surui/threecpp-tsl-output-20261028/inspector-run01/differences.json)。
- ToneMappingFunctions 的 **6 个导出 Fn、2 个私有 Fn、2 个顶层 mat3、Neutral If 回调**均接真实图，**54/54 默认绝对**通过。RenderOutput 接真实 ToneMapping/ColorSpace/预乘函数，**187** 项显式 relative 通过，含 18 项真实 shader body 展开；默认 155 项仅 1820 个 id 字段不同（1749 处差 356，71 处差 33）。8 个 Builder 组合中，1 项实际生成 clamp vec4，另 7 项固定上游抽象 Builder 也抛 TypeError，只证明异常协议一致。六种曲线尚未分别完成 Vulkan shader/GPU 像素差分，现代 renderer.library/帧调度/资源生命周期仍待实现。[Fn 图](D:/Temp/surui/threecpp-tsl-output-20261028/tone-mapping-functions-run01/differences.json)、[输出链](D:/project/DX/GitHub/three.cpp/build/parity/render-output-node-relative/differences.json)。
- TSLCore 的普通 function 导出与 assign/get/set*/flip* 修复构造语义，getter/setter/箭头保持不可构造；**999/999** 真实差分通过，新增 46 项 new/Reflect.construct。旧 953 项 input/oracle 前缀逐项保持。UniformGroup 补 default/字典序导出、稳定私有工厂、首导入三个 preset 及可变枚举 getter 顺序，**14/14** 独立 fresh-process 绝对差分通过。[构造行为](D:/Temp/surui/tsl-core-construction-20261028-run01/differences.json)、[953 前缀](D:/Temp/surui/tsl-core-construction-20261028-run01/legacy-prefix-audit.json)、[UniformGroup](D:/Temp/surui/threecpp-tsl-output-20261028/uniform-group-absolute02/differences.json)。
- 在独立干净目录构建 Vulkan，646 步成功；同步最新 TSLCore 后增量链接成功。**5/5 Vulkan CTest 通过，39.44 秒**：glslang 编译 3 cases/27 assertions、buffer commands 12/103、binding commands 46 checks；RTX 3070 Laptop GPU 主用例 **1400 assertions**、cube **60 assertions**。该环境 `validation=0`，未启用 validation layer。本阶段未改 GPU 渲染算法，验证的是现有 GPU 路径回归，不能证明新增现代节点已全部接 GPU。[构建](D:/Temp/surui/threecpp-tsl-output-20261028/build-vulkan-01.log)、[最终增量](D:/Temp/surui/threecpp-tsl-output-20261028/build-vulkan-02.log)、[GPU 原始输出](D:/Temp/surui/threecpp-tsl-output-20261028/ctest-vulkan-01-last-test.log)。
- 最终默认失败 input/expected/actual/differences 均保留；四套当前绝对失败的非 id 差异均为零。未补造 Node 分配次数，也未把 relative 验收命名成完整绝对通过。此前完整 Math/NativeFunction 等模块的初始化验收仍未完成。[当前绝对缺口审计](D:/Temp/surui/threecpp-tsl-output-20261028/absolute-import-graph-pending.json)。
- 审计 **1251 模块**：partial-unverified **378**、missing **563**、vulkan-port-pending **290**、dependency-unverified **20**，解析错误 **0**；对应文件 src **463/755**、addons **84/496**，共 **547**，**704** 无对应文件。审计 **5/5**、生成器和 `--check` 通过；仍无模块登记完整验收，文件数不等于功能完成率。完整传统材质/光照/阴影/后处理、现代计算/存储、GLSL/WGSL/Tint 接入、剩余 addons、宿主能力和跨平台仍待完成。

## 当前追加验证：TSL 基础集合、阶段与颜色转换节点，2026-10-28

- 固定上游仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`。最终 **build-05 成功，43/43 CTest 通过，67.69 秒**；CPU **2,528 cases / 217,372 assertions**，String/RegExp **12/158**。[CTest](D:/Temp/surui/threecpp-tsl-base-20261028/ctest-final-01.log)、[完整输出](D:/Temp/surui/threecpp-tsl-base-20261028/ctest-final-01-last-test.log)、[JUnit](D:/Temp/surui/threecpp-tsl-base-20261028/ctest-final-01.xml)。旧失败及上一阶段验证均保留。
- ArrayNode、IsolateNode、BypassNode 新增真实管理对象、动态方法、工厂和链式注册；SubBuildNode、VaryingNode 完成当前模块实际协议与阶段流。默认绝对编号差分分别 **377**、**745** 项通过；包含 5 个与 32 个真实 NodeBuilder 集成场景。另有 **4** 个空 realm/GC/retire 检查。[集合节点](D:/Temp/surui/core-collection-nodes-20261028-run01/differences.json)、[阶段节点](D:/Temp/surui/sub-build-varying-20261028-run01/differences.json)。
- 新增 ExpressionNode，Discard、Remap、DebugNode 及对应单测从 core 移到上游 utils 路径；移植真实 Fn/迭代、日志与 Debug 文本处理。工具节点 **164** 项在显式 `--relative-node-ids` 范围通过，含 9 个真实 Builder 集成场景。默认绝对模式仍 **24 项、134 个 Node.id 字段差 366**，非 id 差异为零。[相对范围](D:/Temp/surui/utility-shader-nodes-20261028-validation-relative02/differences.json)、[绝对范围与审计](D:/Temp/surui/utility-shader-nodes-20261028-validation-absolute02/id-scope-audit.json)。
- ColorSpaceNode 及旧 ToneMapping/RenderOutput/ToneMappingFunctions helper 与单测移到 display 对应路径。ColorSpaceNode 新增真实 setup 图、管理对象、resolve/factory/chaining；颜色协议 **106** 项显式 relative 通过。默认绝对模式仍 **40 项、373 个 Node.id 字段不同**（347 处差 368、26 处差 3），非 id 字段一致。3 个 Builder 集成场景仅验证恒等转换；非恒等转换验证真实 setup 图，**未宣称转换 shader 编译通过**。ToneMapping/RenderOutput 仍为旧 helper，路径对齐不计完整实现。[ColorSpace 相对范围](D:/Temp/surui/color-space-node-20261028-validation-relative01/differences.json)、[绝对范围与审计](D:/Temp/surui/color-space-node-20261028-validation-absolute01/id-scope-audit.json)。
- String.repeat、管理 Matrix3 multiply/premultiply/multiplyMatrices、ColorManagement 矩阵实例身份 **504** 项真实差分通过。覆盖 UTF-16、强制转换顺序、边界快速拒绝、别名和异常部分写入；不为测试分配接近字符串上限的合法巨量对象。[结果](D:/Temp/surui/runtime-display-dependencies-20261028-run01/differences.json)。Matrix3 的完整其余数学原型仍待移植。
- 8 个新 C++ wrapper 在新进程首次创建时执行真实模块初始化，**8/8** 实例绝对 id、完整字段、链注册与构造器身份均与直接 import 上游一致。首轮发现链包装不可构造：TSLCore.addMethodChaining 的两个普通 function 已改为真实 callable constructor，首轮失败保留。[最终结果](D:/Temp/surui/tsl-base-wrapper-imports-20261028-run02/differences.json)。底层 native*Constructor 仍是内部构造入口，不代表完整 ESM loader。
- constants 与 ColorSpaceFunctions 新增私有 binding；NodeBuilder 阶段数组与工具节点/Varying 的内部读取隔离可写 façade，同时保留底层对象/数组可变身份。独立进程 imports **56** 项通过，原 52 项 input/expected 前缀不变；新增 2 项槽改写隔离与 2 项初始化后修改原数组的实时影响。[结果](D:/Temp/surui/native-node-imports-20261028-validation03/differences.json)、[前缀保全](D:/Temp/surui/native-node-imports-20261028-oracle03/prefix-result.json)。原有 10 个 binding 生命周期检查亦回归通过。
- 审计 **1,251** 模块：partial-unverified **372**、missing **569**、vulkan-port-pending **290**、dependency-unverified **20**，解析错误 **0**；有对应文件 **540**（src **456/755**、addons **84/496**），**711** 无对应文件。审计 **5/5** 与 `--check` 通过。目录修正会改变分类，不能直接换算功能完成率，仍无模块登记完整验收。
- 本轮 **未修改 GPU 渲染算法、未运行 GPU 验证**。完整 TSLBase/NodeMaterial 依赖与模块初始化、完整绝对编号图、颜色转换代码生成、ToneMapping/RenderOutput、GLSL/WGSL 编译器、现代 Vulkan 计算/存储、传统完整材质/灯光/阴影/后处理、剩余 addons、原生宿主与跨平台仍待完成。总证据：[threecpp-tsl-base-20261028](D:/Temp/surui/threecpp-tsl-base-20261028)。

## 当前追加验证：运算、条件节点与真实材质函数，2026-10-28

- 固定上游为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`。最终 **build-10 成功，36/36 CTest 通过，73.16 秒**；CPU 全量 **2,528 cases / 217,372 assertions**，独立 String/RegExp **12 cases / 158 assertions**。保留前一轮 34/34 的记录及所有失败构建。[最终 CTest](D:/Temp/surui/threecpp-tsl-math-20261028/ctest-final-02.log)、[完整输出](D:/Temp/surui/threecpp-tsl-math-20261028/ctest-final-02-last-test.log)、[JUnit](D:/Temp/surui/threecpp-tsl-math-20261028/ctest-final-02.xml)。
- 新增真实管理对象及模块：MathNode、OperatorNode、ConditionalNode、AssignNode、ContextNode；补 PropertyNode 的 36 个导出、33 个预定义节点，以及 StackNode 的 If/ElseIf/Else/Switch/Case/Default。Math 保留动态静态常量、Set 查询、坐标系与 shader stage 分支、全部工厂、rand 与链式注册。没有用数值 helper 替代实际节点构建。
- 固定上游差分：**Operator 1,326**、**Assign 244**、**Property 模块 510** 项按各探针既定协议范围通过；Property 模块保留绝对编号，Operator/Assign 各自保留固定 metadata fixture、真实相对分配或构建协议范围，不据此声明完整导入编号一致。**Conditional/Context/Stack/Error 815** 项通过，其中含 **144 个真实 NodeBuilder 三阶段集成场景**；仅替换具体 renderer 的 getTernary/getVectorSelect 表达式钩子，其余使用真实 Node/Property/Context/Stack/Builder。新增 6 个 Error.captureStackTrace 普通/撤销 Proxy 拒绝场景，原 809 项前缀完整保留。证据目录分别为 [Operator](D:/Temp/surui/operator-node-20261028-validation03/differences.json)、[Assign](D:/Temp/surui/assign-node-20261028-validation02/differences.json)、[Property](D:/Temp/surui/property-node-module-20261028-validation02/differences.json)、[条件与错误](D:/Temp/surui/conditional-node-20261028-validation05/differences.json)。
- Math **1,764** 项在显式 `--relative-integration-node-ids` 范围通过：仅 20 个实际 Builder 场景按真实 sentinel Node 记录其后分配节点的相对编号；已有缓存节点仍保留绝对编号。默认完整模式仍有 **6 项、22 个 id 字段差 368**，四份原输入/上游/实际/差异与首轮一致。[相对范围](D:/Temp/surui/math-node-20261028-relative-validation02/differences.json)、[最终默认范围](D:/Temp/surui/math-node-20261028-absolute-validation04/differences.json)。
- ColorSpaceFunctions、PremultiplyAlphaFunctions 及原有测试移到 `nodes/display`，旧 core 路径删除。两种 sRGB 传递函数、预乘/反预乘和 getAlphaHashThreshold 使用真实 Fn、Math/Operator/Conditional/Var 图。新增 **151 项显式结构范围**对照，保留对象别名、节点 id 的相等关系、字段、getter/异常和迭代关闭；不声称覆盖完整模块图的绝对编号。AlphaHash 的私有 hash3D/hash2D 通过遍历真实 ShaderCall 图取得并实际调用，**42 项显式相对编号范围**通过，每个展开场景执行 2 次 hash3D 与 4 次 hash2D。默认绝对范围分别保留 **107 项**和 **24 项**仅 id 差异。[结构范围由最终 CTest 保存](D:/project/DX/GitHub/three.cpp/build/parity/native-tsl-functions-structural/differences.json)、[私有 hash body](D:/Temp/surui/alpha-hash-bodies-20261028-validation-relative01/differences.json)。测试图传输使用引用编号避免共享 DAG 指数展开；首轮过大的原始文件和终止原因保留，未改生产算法迎合传输。
- 本轮真实补齐 8 个带 layout 的 Fn 顶层初始化，原 **Shader eager 141 项全部通过**，包括此前 13 项 Fn 名称编号差异；isolated 141 项继续通过。[默认 eager 证据](D:/Temp/surui/tsl-shader-20261028-eager-validation01.log)。函数工厂默认仍有 **13 项、22 个 Node.id 差 368**（上阶段差 425），相对范围 179 项通过。其他模块导入时序尚未对齐，禁止硬编码补分配次数。四套最终默认模式的所有非 id 字段一致，原始结果未覆盖：[完整导入图缺口](D:/Temp/surui/threecpp-tsl-math-20261028/absolute-import-graph-pending.json)。
- 修复内部 imports 读取可写 C++ façade 而被初始化前改写劫持的问题。TSL、NodeUtils、Math、Operator、Property、Conditional 提供私有 lexical binding；当前相关模块及 Var 的导入读取真实绑定，表随 heap 保存，TLS 只持弱引用。**52 个独立进程场景**比较真实上游行为，明确记录 JavaScript namespace 不允许赋值、C++ 兼容 façade 仍允许赋值，两端 poisonCalls 均为 0、真实行为一致；这不是完整 ESM loader/TDZ 实现。**10 个空 realm 生命周期检查**验证直接 getter、GC 后身份和全部强句柄释放后的 heap 回收。[导入隔离](D:/Temp/surui/native-node-imports-20261028-validation01/differences.json)、[生命周期](D:/Temp/surui/native-binding-lifetime-20261028-validation02.log)。
- Error/NodeError 新增真实原型继承、品牌、message/cause、延迟 stack、动态 prepareStackTrace、重入缓存和宿主捕获入口。完整宿主 CallSite/自动栈、stackTraceLimit 对 provider 的限制、constructorOpt 跳帧及 primordial join 隔离仍未完成，见 [明确边界](D:/Temp/surui/conditional-node-20261028-validation05/error-host-pending.json)。原运行时的其他内建与基本类型装箱边界继续保留。
- 审计：**1,251 模块**，partial-unverified **364**、missing **577**、vulkan-port-pending **290**、dependency-unverified **20**，解析错误 **0**；有对应文件 **532**（src **448/755**、examples/jsm **84/496**），**719** 尚无对应文件。存在文件不代表功能完成；没有将模块登记为完整验收。审计单测 **5/5** 及 --check 通过。
- 本轮未修改 GPU 渲染算法、未运行 GPU 验证。完整导入图、其余 TSL/显示/节点材质与 NodeMaterial fallback、GLSL/WGSL 编译及现代 Vulkan/计算存储、传统完整材质/光照/阴影/后处理、剩余 addons、原生宿主与跨平台验收仍待完成。主证据目录 `D:/Temp/surui/threecpp-tsl-math-20261028`；阶段提交后冻结源码、固定上游、实际二进制与全部本轮证据 SHA。

## 当前追加验证：TSL/Fn、原生代理与节点工厂，2026-10-27

- 固定上游仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`。最终 build-07 成功；**26/26 CTest** 通过，文本耗时 **57.24 秒**。CPU 全量 **2,528 cases / 217,372 assertions**，独立 String/RegExp **12 cases / 158 assertions**。原始记录：[CTest 汇总](D:/Temp/surui/threecpp-tsl-core-20261027/ctest-final07.log)、[完整输出](D:/Temp/surui/threecpp-tsl-core-20261027/ctest-final07-last-test.log)、[JUnit](D:/Temp/surui/threecpp-tsl-core-20261027/ctest-final07.xml)。先前失败构建及差分均保留。
- 新增真实 CPU 实现：TSL 节点/类型转换、工厂、链式方法与 swizzle 缓存，ShaderNode/Fn/Stack，FunctionCallNode/code/glslFn/wgslFn 工厂，VarNode/VarIntent，及实际 Proxy 内部协议。七个工具节点及其原有单测移到上游对应的 nodes/utils；删除旧 core 转发文件。没有增加 CEF、JS 执行桥或 GPU 替代桩。
- 真实上游差分通过：TSLCore **953**（[最终证据](D:/Temp/surui/tsl-core-20261027-validation07/differences.json)）；七个工具节点 **541**（[证据](D:/Temp/surui/utility-nodes-20261027-validation06/differences.json)）；VarNode **222**；代理及相关数组协议 **883 + 1 项实际原生 GC**；基础数学构造器 **438**（[最终证据](D:/Temp/surui/managed-math-constructors-20261027-validation07/differences.json)）。各目录保留 input/expected/actual/differences；原 NodeUtils 309 + 4 GC 同样回归通过。
- Shader/Fn/Stack 的**隔离导入范围 141** 项通过：先加载真实 TSLCore，到集成用例才加载真实 NodeBuilder；函数工厂的**相对节点编号范围 179** 项通过：各端实际加载全部对应模块后创建一个真实基线 Node，记录后续 id 与基线的差。CTest 名称明确为 tsl-shader-isolated / native-function-factories-relative，未将结果外推为完整模块导入图通过。
- 原始完整导入比较继续保留失败：Shader 141 项中 13 项仅 Fn 名称编号相差 8；函数工厂默认 179 项中 13 项、22 个 Node.id 字段相差 425。其余字段/事件一致。默认函数工厂 179 项 input/expected 与 validation03 字节完全相同；Shader 原 132 项前缀完整保留。[导入图差异](D:/Temp/surui/tsl-import-graph-20261027-validation06-pending.json)。未硬编码补分配次数，也未覆盖原 oracle。完整 Math/ColorSpace/PremultiplyAlpha/AlphaHash 等模块顶层初始化尚需真实移植。
- 初始 TSLCore nodeObjects(ConstNode) 捕获绝对 id 差异 4912/68，保留在 validation01/02；后续普通输入 fixture 两端显式写 id=42，仅验枚举/转换逻辑。Fn 探针对自身临时 own undefined 字段按实际 JSON 传输契约比较；Var fixture 则恢复序列化前真实存在的 own forceDeclaration:undefined。生产字段未省略，原保存的预期未改。Math validation06 的 18 项真实求值顺序差异通过修 Matrix/Color.toArray 后消除，原 414 项预期保留。
- 新增 charAt/toLowerCase。Unicode 17 小写对照通过 **1,114,112 全码点、4,456,448 Sigma 上下文、10,021 UTF-16 字符串、282 项实际方法场景**；包含 Final_Sigma、Cased/Case_Ignorable、孤立代理、转换顺序与异常。[原始数据及双 SHA](D:/Temp/surui/unicode-lowercase-20261027-validation06/manifest.json)。旧大写全码点及 10,012 UTF-16 字符串回归也通过；官方数据、SHA、许可证和可重生成工具记录在 upstream.json，缓存位于 D 盘。
- 审计：**1,251 模块**，partial-unverified **358**、missing **583**、vulkan-port-pending **290**、dependency-unverified **20**，解析错误 **0**；文件存在 **526**（src **442/755**、examples/jsm **84/496**），尚有 **725** 无对应文件。文件存在不等于功能完成；仍无模块登记完整验收。审计单测 **5/5** 与 --check 通过。
- 本轮未改 Vulkan 渲染算法、未运行 GPU 验证。完整导入图、NodeMaterial fallback、其余 TSL/节点、传统完整材质/灯光/阴影/后处理、现代 Vulkan/计算存储、剩余 addons 和跨平台验收仍待完成。完整 Matrix/Color 管理原型、全局内建与基本类型装箱、生成器共享内建身份仍有边界。

## 当前追加验证：构建流水线、函数解析器与渲染资源协议，2026-10-24

- 固定上游为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`。最终 build-09 后，CPU 全量 **2,528 cases / 217,372 assertions**、String/RegExp 独立单测 **12 cases / 158 assertions** 全部通过；选定回归 **16/16 CTest** 通过，文本日志实测 **91.00 秒**。CPU 断言数比首轮增加的 2 项对应空类量词回归；XML 的总耗时字段取整，不替代文本实测。详见 [最终 CPU/CTest 原始日志](D:/Temp/surui/threecpp-builder-pipeline-20261024/ctest-regression-02-last-test.log) 与 [CTest 汇总](D:/Temp/surui/threecpp-builder-pipeline-20261024/ctest-regression-02.log)。
- 本轮接入实际 NodeBuilder `build/prebuild/buildAsync` 流程、原生 Promise/微任务与宿主让出调度；新增实际 NodeParser、GLSLNodeParser/Function、WGSLNodeParser/Function，按固定源码处理正则、参数、类型与 `getCode`，并串接真实 FunctionNode。Float16BufferAttribute 身份与原生半精度方法、Texture/RenderTarget/CubeRenderTarget 的资源对象协议也有本轮差分证据；这些结果限定于已覆盖的 CPU 行为。
- 独立最终差分全部通过：Float16BufferAttribute **923** 项；NodeBuilder 构建流程 **100** 项；RenderTarget/CubeRenderTarget **161 个真实上游场景 + 1 个实际原生 GC 快照**；String `match/substring` **237** 项。结果和耗时见 [direct-final-results.json](D:/Temp/surui/threecpp-builder-pipeline-20261024/direct-final-results.json)，对应原始输出均保存在同目录。
- 四项最终独立验收全部通过：[函数解析器 479 项](D:/Temp/surui/shader-parsers-20261024-validation03/run.log)，2.37 秒；[RegExp 非 Unicode `i` 6,997 项 + 3 项明确不支持检查](D:/Temp/surui/regexp-ignore-case-20261024-validation02/run.log)，8.25 秒；[NodeBuilder.prebuild 115 项](D:/Temp/surui/node-builder-prebuild-20261024-validation03/run.log)，2.38 秒；[原 RegExp 93,707 项回归](D:/Temp/surui/regexp-base-20261024-validation02/run.log)，30.50 秒，其中 704 项仍按原脚本记录为明确不支持。各目录保留输入、上游结果、实际结果、差异和 `timing.json`；原 RegExp 回归以其既有 summary 格式保存结果。
- 既有输入及原始 oracle 证据保留：parser 原 461 项、RegExp `i` 原 5,665 项均继续纳入扩展语料，原 RegExp 回归脚本和预期未改。parser 首轮的 3 处失败定位为 `99/100/447.result.fields.inputs.0.count` 的 JSON 表示损失：前两处实际为 Number `Infinity`，后一处为 Number `-0`。最终双端无损编码 `NaN/±Infinity/-0`，确认实际类型、数值及符号一致；只改变上述 3 个字段的传输表示，普通值期望不变，未修改生产解析逻辑。原失败文件仍在 `shader-parsers-20261024-validation02`，精确表示变化见 [wire-representation-changes.json](D:/Temp/surui/shader-parsers-20261024-oracle06/wire-representation-changes.json)。
- RegExp `i` 原 5,665 项首轮已全部一致；追加空类/否定空类量词、分组、非贪婪、锚点、边界与 replace/split 后，实际捕获 **555 项生产差异**：空正类被转换成不可直接加量词的 `(?!)`，导致错误 SyntaxError。实现已保留普通空字符类 `[]`，最终 6,997 项全部一致；原失败证据保留在 [首轮空类量词差异](D:/Temp/surui/regexp-ignore-case-20261024-validation01/regexp-ignore-case-differences.json)。Canonicalize 覆盖完整非 Unicode UTF-16 大写规则、字符类范围和反向引用；实测无需添加缓存。`d/u/v`、命名捕获等既有未支持范围仍明确保留。
- MSVC UTF-8 `/showIncludes` 的 Ninja 头文件依赖识别修复已独立提交 **`3da3db9`**。独立 fixture 证明修改头文件后对象确实重编，程序返回值从 17 变为 23，`headerTracked: true`；证据见 [dependency-fixture/verified.json](D:/Temp/surui/threecpp-builder-pipeline-20261024/dependency-fixture/verified.json)。本轮总证据目录为 `D:\Temp\surui\threecpp-builder-pipeline-20261024`，另有上述四个最终差分目录；首轮失败和后续修复证据均未覆盖删除。
- 审计仍为 **1,251 个模块**：partial-unverified **350**、missing **591**、vulkan-port-pending **290**、dependency-unverified **20**；解析错误 **0**。文件存在 **518** 个（src **434**、examples/jsm **84**），不作为行为完成率。
- 完整 NodeMaterial 及其 fallback、TSL 工厂与节点系统、GLSL/WGSL 编译器和现代 Vulkan 后端仍 pending；GLSL parser 的 `Number.parseInt/Number.isNaN` 动态属性替换也尚缺原生 Number 构造器支持。prebuild 已验证的 library 协议不代表 NodeMaterial fallback 完成。本轮未改 GPU 算法、未运行 GPU 验证；历史 GPU 结果仅适用于其各自冻结版本。

## 当前追加验证：节点、绑定组与 uniform 资源，2026-10-24

- 固定上游仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`。CPU 全量通过 2,508 cases / 217,138 assertions；包含本轮五组新差分的 12 项 CTest 全部通过，耗时 70.15 秒。
- 新增/扩展真实上游差分：NodeBuilder 1,050 项；Input/Const/Uniform/UniformGroup 节点 303 项；Code/Function/NodeFunction/NodeFunctionInput 191 项 + 2 GC；Property/Parameter/TSLCore 315 项；资源与 Array.from/Object.values/TypedArray 协议 336 项；UniformsGroup/NodeUniformsGroup 107 项。分别保留 Builder 原 909、Property 原 156/312、分组首轮 107 的输入和上游结果；后续修复未改变这些预期。
- NodeUtils/StackTrace 扩至 309 项 + 4 GC + 稳定 ArrayBuffer 绑定；Node 674 + 16 GC、StackNode 67、NodeCache 68 + 8 GC、NodeFrame 800 + 8 GC 均在上述 CTest 回归通过。
- 实测修正：Matrix2 静态块后的原型键顺序；for-in 初始候选/删除检查；迭代 step 失败不关闭而 body 失败关闭；Number 连续赋值的对象 key 转换必须先写 values 再转换 buffer key；clearUpdateRanges 丢弃 super 返回值；TypedArray 迭代使用内部长度；TSL 常量缓存按原顺序创建。相对节点 ID `[1,11]`、完整 float 序列及相对 bool 缓存 ID 均与真实源码一致。
- 主证据：`D:\Temp\surui\threecpp-node-resources-20261024`，包含构建/CTest/资源差分、源码和二进制冻结。独立证据：`threecpp-builder-bindings-flow-20261024`、`threecpp-node-input-20261024-validation01`、`function-parity-20261024c`、`property-parity-20261024f`、`threecpp-uniforms-group-20261024-validation02`。
- 审计 1,251 个模块：partial-unverified 347、missing 594、vulkan-port-pending 290、dependency-unverified 20；Acorn 8.8.2，解析错误 0。文件覆盖 src 428/755、examples/jsm 84/496，合计 512/1,251（40.9%），只表示文件存在。
- 完整 TSL、GLSL/WGSL 解析器与工厂、NodeMaterial/prebuild/buildAsync、现代 Vulkan、全部模块绝对 ID 初始化顺序仍未完成。未重跑 GPU；历史 GPU 记录仅支持其原冻结版本。

## 当前追加验证：真实节点构建基础，2026-10-24

- CPU 单测：2,500 cases / 217,049 assertions。上游固定为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9`，开发阶段 Node 仅充当真实源码差分 oracle。
- Node：674 场景与 16 个 GC 快照；NodeBuilder：909 项；NodeUtils/StackTrace：302 场景、4 GC 与稳定 ArrayBuffer 绑定；StackNode：67 场景。NodeCache 68 + 8 GC、NodeFrame 800 + 8 GC 回归通过。
- 捕获并修复：动态方法 getter 应先于参数 getter、生成器品牌/共享原型/关闭重入与 receiver 生命周期、for-in 初始原型候选键快照、super 的动态父原型与 getter receiver、UTF-16 栈空白解析。最初 Node metadata 差异来自探针漏编码 undefined，原输入和上游 expected 保留不变。
- NodeBuilder/StackNode 已与真实 Node/NodeCache 路径连接；未实现的 NodeMaterial/prebuild、bind groups、TSL 条件分支及现代 Vulkan 不计入通过范围。生成器完成值保留、完整内建和宿主适配等边界见 PORTING。
- 证据位于 `D:\Temp\surui\threecpp-node-base-20261024` 及同级 Builder/Utils/StackNode 验证目录。本阶段未改 Vulkan 生产代码或着色器，未重跑 GPU；此前 Gaussian blur/mipmap 结果保留其原始冻结记录，不作为本轮新结果。


## 当前追加验证：AnimationClipCreator 差分落地，2026-10-17

- 差分补齐：threecpp.threejs-animation-clip-creator-parity **51 个场景 / 44 条轨道 / 884 个时间与数值条目**逐位一致，另有 **7 条与上游一致的抛错路径**（duration 0 使 times 为空，上游 KeyframeTrack 抛 THREE.KeyframeTrack: no keyframes…，原生核心抛同一文本）。两个随机工厂在 JS 侧打桩 Math.random、在 C++ 侧注入同一序列。

- 该差分抓到我的移植里一个真实缺陷（比上一轮那个更隐蔽）：CreateShakeAnimation 里 `temporary.set( random()*2-1, random()*2-1, random()*2-1 )` 三次抽取被写成同一表达式，**C++ 不规定函数实参求值顺序**（MSVC 从右向左），而固定源码按 x、y、z 顺序抽取。已改为显式分三次求值并加注释说明；这与本项目此前记录过的 `a[i] = a[--i]` 属同一类陷阱。

- 随后发现并修掉一个**验证覆盖漏洞**（比数值差异更值得记录）：kind 4 的生成语句原本紧跟在同一行的 `//` 注释之后，整条语句因此被当作注释吞掉，**四个 CreateVisibilityAnimation 场景从未被比较过**。修正后场景数由 47 升到 51、条目 860 升到 884，全部逐位一致。此前记录的“duration 0 被排除”随之作废：查清原因是**表示差异**而非数值差异 —— 上游 BooleanKeyframeTrack 的 ValueBufferType 是 Array（`[true,false,true]`），原生轨道通过 `number()` 暴露 `[1,0,1]`，比较脚本已加入仅对 boolean 生效的精确归一化，duration 0 场景现已纳入并通过。

## 当前追加验证：CameraUtils（上一轮主动收敛后补完），2026-10-17

- 新增 `examples/jsm/utils/CameraUtils`。签名适配只有一处并写入头文件：固定版本通过 JS 鸭子类型读取 `camera.near/far/fov/aspect`，C++ 中这些属性属于 `PerspectiveCamera`，因此原生端口接受具体类型；`MathUtils.RAD2DEG` 以同一字面量（`180.0 / MATH_PI`）在文件内定义，`Math.atan` 走 `JSNumberMath::atan`，模块级临时对象为 thread_local。
- 差分：`threecpp.threejs-camera-utils-parity` **6 个场景逐位一致**（fov、四元数、离轴投影矩阵与其逆矩阵），覆盖 `estimateViewFrustum` 开关、非 1 的 aspect、不同 near/far 与倾斜角点。单测 1 case / 22 assertions（fov 不被改写、四元数单位长度、矩阵末行 `(0,0,-1,0)`、逆矩阵乘回单位阵、估计分支改变 fov）。
- 该差分立刻抓到探针自身的一处错误：我把 `PerspectiveCamera` 的构造参数写成 `(near, aspect, far, 2000)`，而固定版本是 `(fov, aspect, near, far)`；修正后 6 个场景全部一致。
- 审计：1,251 个模块，partial-unverified **277**（+1）、missing **664**（−1）、vulkan-port-pending 290、dependency-unverified 20；Acorn 解析错误 0。

## 当前追加验证：RectAreaLight 数据表簇，2026-10-17

- 新增 2 个模块：`examples/jsm/lights/RectAreaLightTexturesLib`（314 KB，几乎全是内嵌数据表）与 `RectAreaLightUniformsLib`（子代理实现、主会话复核）。
- 大表表示：`constexpr double LTC_MAT_1[16384]` / `LTC_MAT_2[16384]`（各 64·64·4），逐字保留上游数字字面量（上游写作 `- 0.11134` 的空格已去除，属同一字面量，文件头有说明）。抽取脚本对每个 token 做了格式校验、条目数断言，并用 V8 求值逐项 `Object.is` 比对（0 处不符）。纹理构造完全按上游：`Float32Array` 转换、`DataUtils::toHalfFloat` 逐元素、`DataTexture(64,64,RGBA,Float|HalfFloat,UVMapping,ClampToEdge,ClampToEdge,Linear,Nearest,1)` 与 `needsUpdate = true`。
- 差分：`threecpp.threejs-rect-area-light-parity` **39 个描述字段 / 65,536 个像素值（4 张纹理 × 16384）/ 65,717 项比较**全部一致（含 Uint16 半精度原始位、`-0`/NaN/±Inf 编码，无容差）。比较还覆盖类对象形状（typeof/name/length/自有键顺序/普通调用抛 TypeError/`new` 实例键）、每张纹理的全部字段与完整数据数组，以及 `UniformsLib` 前后键的变化、四个键的插入顺序与 `UniformsLib.LTC_x === RectAreaLightTexturesLib.LTC_x` 身份关系、二次 `init()` 的重建语义。单测 3 cases / 155 assertions。
- 子代理另做了**反向对照**：把期望值中某个像素改成 0 后脚本立即以 `15360 !== 0` 失败，证明该比较不是空转；主会话独立重跑得到完全相同的比较数（65,717）。
- `UniformsLib` 无需改动：固定版本的 `src/renderers/shaders/UniformsLib.js` 只有小写 `ltc_1`/`ltc_2`，四个 `LTC_*` 键是该 addon 在运行时写入的，原生对象接受这一写入，因此本轮未触碰 `src/**`。
- 审计：1,251 个模块，partial-unverified **276**（+2）、missing **665**（−2）、vulkan-port-pending 290、dependency-unverified 20；Acorn 解析错误 0。
- 本轮另有一次主动收敛：我在上下文预算不足时开始移植 `examples/jsm/utils/CameraUtils`，发现固定版本的 `CameraUtils.frameCorners` 通过 JS 鸭子类型读取 `camera.near/far/fov/aspect`，而 C++ 中这些属性属于 `PerspectiveCamera`（需要一处有据可查的签名适配），评估后**删除未完成的文件、保持工作树干净**，留待下一轮连同差分一起完成，而不是提交半成品。

## 当前追加验证：jsm/shaders 全簇（52 个模块）与 MeshSurfaceSampler，2026-10-17

- 新增 53 个模块：`examples/jsm/shaders` 全部 52 个（子代理实现、主会话复核）与 `examples/jsm/math/MeshSurfaceSampler`（主会话实现）。
- shaders 簇差分：`threecpp.threejs-jsm-shaders-parity` **52 个模块 / 67 个导出 / 269 个字段 / 373 个 uniform / 128 段 GLSL 字符串（132,235 字符）、8,029 项比较**全部一致（字段顺序按有序数组比较，字符串逐字符 `\uXXXX` 转义以保证逐字节）；单测 3 cases / 912 assertions。覆盖含 `SubsurfaceScatteringShader`（组合 `ShaderChunk` 的 head/body 拆分与 `replaceAll`）与 `VelocityShader`（组合 `UniformsLib` 组）这类组合型模块。
- MeshSurfaceSampler 差分：`threecpp.threejs-mesh-surface-sampler-parity` **41 个场景 / 1,024 个 float32 分布项 / 210 个采样点**逐位一致；单测 3 cases / 46 assertions。
- 该差分过程中确认了一处上游怪癖并写进单测：`SphereGeometry(1,8,6)` 在给定抽样序列下的第三个样本连**上游本身**也返回 NaN（退化面的法线插值），本移植逐位复现；我最初的单测期望"所有样本法线单位长度"因此是错的，已按 oracle 修正为"该样本为 NaN，其余样本单位长度"。
- 另一处单测缺陷同样由 oracle 修正：箱体第一个样本的 `uv.y` 恰为 1（角点），我原先写成严格小于 1。
- 重要的验证约定（子代理发现，已写入 PORTING.md）：`examples/jsm/**` 用裸说明符 `'three'` 导入核心，在固定 checkout 中解析到**预构建产物** `build/three.cjs`，其字符串（如 `ShaderChunk.meshphong_vert` 的空行）与 `src/` 不一致；对照源码语义时应把说明符改写到 `<checkout>/src/Three.js`（用 base64 `data:` URL 导入，checkout 不被修改），而复现模块自身所见的实例身份时应让两侧读同一实例。
- 回归：addons 全套 **139 cases / 23,734 assertions** 通过；差分网络 **128/128 通过**。审计：1,251 个模块，partial-unverified **274**（+53）、missing **667**（−53）、vulkan-port-pending 290、dependency-unverified 20；Acorn 解析错误 0。
- 过程记录：子代理先登记 CMake 再创建文件，期间 `cmake -S . -B build` 数次因 "Cannot find source file" 失败，属并发中间态；等待其落地后配置与构建均正常。`MeshSurfaceSampler` 自身还修掉一个真实缺陷：空几何路径原本会解引用空属性句柄（访问冲突），现按上游文本抛 JSTypeError。

## 当前追加验证：exp/log/log2 与色彩/MathUtils 对齐，2026-10-17

- 承接上一轮登记的非三角函数边界，`JSNumberMath` 新增 `exp`/`log`/`log2`（子代理实现、主会话复核），逐行取自同一份固定 `ieee754.cc`；`log2` 保留上游的 `ivln2hi`/`ivln2lo` 硬编码拆分与 Dekker 拆分/`spadd`，`k_log1p` 按约定改为文件局部 `kernelLog1p`。
- 新函数差分：`threecpp.threejs-math-exp-log-parity` **2,869 个场景**（971 exp、948 log、948 log2），与固定 Node v26.5.0 全局 `Math` **逐位一致，0 处不符**；覆盖 0/±0/±1/subnormal/±1e300/1e308/±Infinity/NaN、各分支边界（`o_threshold`/`u_threshold`、`2^-20` 快速路径、`sqrt(2)` 抵消位、次正规缩放）与 356 个伪随机输入。子代理另做了**灵敏度反向对照**：同一比较接受 `exp(1)`、拒绝其 ±1 ulp 邻居、拒绝 `"-0"` 与 `0` 混同，证明“0 处不符”是真实的位级结论。单测 3 cases / 47 assertions。
- 调用点差分：新增 `threecpp.threejs-color-math-parity`，**146 个场景逐位一致**（60 个 `Color` sRGB 转换场景 + `damp` + `isPowerOfTwo`/`floorPowerOfTwo`/`ceilPowerOfTwo`），并复用既有 `threecpp.threejs-color-management-parity` 验证 sRGB 传递函数。
- 该差分立刻抓到一处探针缺陷：`D NaN 1 1 1` 场景下 MSVC 的 `operator>>` 不接受 `"NaN"` 拼写，导致四个参数静默保持 0；改为统一走 `parse()` 后通过（属验证脚本问题，非实现问题）。
- 按上游 r187 移除 `Color` 的四个历史 gamma API（`copyGammaToLinear`/`copyLinearToGamma`/`convertGammaToLinear`/`convertLinearToGamma`），仓库内无其他调用点。
- 回归：核心单测 **662 cases / 205,175 assertions** 通过；addons 全套 **133 cases / 22,776 assertions** 通过；差分网络 **126/126 通过**；port-audit 无模块状态变化。
- 过程中的一处操作失误已修复并记录教训：用 PowerShell 文本往返改写 `docs/PORTING.md` 时引入了 BOM 并损坏了内容（278 行丢失），已从 git 恢复并改用 edit 工具重新应用；同时确认 `MathUtils.cpp`/`ColorManagement.cpp`/`VulkanRenderer.cpp` 的 BOM 是仓库既有状态，非本次引入。

## 当前追加验证：核心三角函数全面对齐 V8 fdlibm，2026-10-17

- 承接上一轮 Matrix4 的发现，把 `src/` 内全部三角函数调用对齐固定上游：`JSNumberMath` 新增 `tan`/`asin`/`atan`/`atan2`（子代理实现，主会话复核），随后 **117 处调用点（29 个文件）** 改为 `JSNumberMath`，`src/` 内不再有 `std::sin/cos/tan/asin/acos/atan/atan2`。
- 四个新函数的差分：`threecpp.threejs-math-trig-parity` **2,491 个场景**（360 tan、834 asin、348 atan、948 atan2）与固定 Node v26.5.0 的全局 `Math` **逐位一致，0 处不符**；子代理另跑 50 万个随机位型输入同样 0 处不符；单测 4 cases / 43 assertions。
- 调用点的差分：新增 `threecpp.threejs-math-core-trig-parity`，**921 个场景逐位一致**（六种 Euler order 的 `setFromEuler`、`setFromAxisAngle`、`slerpQuaternions`、`setFromRotationMatrix`、`Euler.setFromRotationMatrix`、`Matrix3.makeRotation`、`Matrix4.makeRotationX/Y/Z/Axis/FromEuler`、`setFromSphericalCoords`/`setFromCylindricalCoords`、`Vector3.angleTo`、`Vector2.angle`、`Spherical`/`Cylindrical.setFromVector3`、`Vector4.setAxisAngleFromQuaternion`）。
- 回归：核心单测 **662 cases / 205,175 assertions** 全部通过（未出现因末位变化而失效的固化期望）；addons 全套 **130 cases / 22,729 assertions** 通过；差分网络 **124/124 通过**（含两个新测试）；port-audit 未变更即通过（本轮不新增模块）。
- 过程中确认的一处上游事实：固定 r187 的 `Vector2` 没有 `setAngle`（只有 `angle`/`angleTo`/`setLength`/`rotateAround`），C++ 端同样没有，探针据此删除了该场景而不是补一个上游不存在的 API。
- 仍属已知边界的非三角函数：`Color.cpp`、`ColorManagement.cpp` 与 `MathUtils.cpp` 的 `std::pow/exp/log/log2`（上游为 `Math.*`）尚未对齐，已列为下一轮目标；`Math.sqrt` 与 `Math.sqrt` 同为正确舍入，无需替换。（**已作废**：这三处已在后续轮次全部对齐到 `JSNumberMath`，见本文件更晚的段落与 `PORTING.md`；此条保留为当时状态的历史记录。）

## 当前追加验证：LoftGeometry/DecalGeometry/TeapotGeometry 与核心 Matrix4 三角函数修正，2026-10-17

- 新增 3 个几何模块。`LoftGeometry`、`DecalGeometry`（含导出的 DecalVertex）由主会话实现，`TeapotGeometry` 由子代理实现、主会话复核（强制重编、跑单测与差分、检查改动范围）。
- `threecpp.threejs-loft-decal-parity`：**23 个场景 / 4,348 个属性分量逐位一致**（tube、taper、封盖、开/闭截面、`console.error` 早退路径，以及 box / 平移 box / 无法线三角面片三种贴花源）；单测 6 cases / 161 assertions。
- `threecpp.threejs-teapot-geometry-parity`：**84 个场景 / 262,656 个属性分量 / 121,512 个索引项逐位一致**（全部 32 组 bottom/lid/body/fitLid/blinn 组合、segments 含 2.9/0/−5/NaN、size 含 0/负值/1e±8），单测 7 cases / 228 assertions。子代理同时纠正了任务书中错误的构造签名（固定版本是 `size`，不含 width/height/depth）并给出源码依据。
- **核心缺陷修正**：DecalGeometry 的差分暴露出 `src/math/Matrix4.cpp` 的 `makeRotationX/Y/Z`、`makeRotationAxis`、`makeRotationFromEuler` 共 14 处使用 `std::sin/std::cos`，而固定上游使用 `Math.sin/Math.cos`（V8 fdlibm）。以 `Euler( 0.3, 0.2, 0.1 )` 为例旋转矩阵多项相差 1 ulp，只在“旋转+平移”组合下显形（单独旋转或单独平移均一致），正好解释贴花差分中 25 个末位差异。修正后该差分通过，且 **122/122 parity 测试全部通过**，数学/几何/动画回归 34/34，无任何回归。
- 修正核心文件后重跑 addons 全套：**126 cases / 22,686 assertions** 全部通过。
- 记录在案的边界：MathUtils(8)、Vector3(8)、Quaternion(5)、Matrix3(4)、Vector2(2) 仍在用 `std::sin/std::cos`，尚未逐项对齐 fdlibm（**已作废**：下一位轮次已把这 117 处调用点全部改为 `JSNumberMath`，`src/` 内已无 `std::sin/cos/tan/asin/acos/atan/atan2`，见更晚段落）；`BufferGeometry::toJSON` 与上游的参数布局差异（payload 位于 `data` 下）是库级既存差异，TeapotGeometry 探针因此只比较参数字段与 type，未削弱数值比较。
- 审计重新生成：1,251 个模块，partial-unverified 221（+3）、missing 720（−3）、vulkan-port-pending 290、dependency-unverified 20；Acorn 解析错误 0。

## 当前追加验证：ColorSpaces、SimplexNoise、ConvexHull/ConvexGeometry，2026-10-17

- 新增 4 个模块。`ColorSpaces` 与 `SimplexNoise` 之外的 ConvexHull/ConvexGeometry 由子代理实现、主会话独立复核（强制重编、跑单测与差分、检查改动范围与适配说明）；`ColorSpaces` 由主会话实现。全部差分脚本导入固定 checkout 的上游模块并用 `assert.deepEqual` 比较，无容差。
- `threecpp.threejs-color-spaces-parity`：模块导出、四个实现对象、传递函数身份与扩展 sRGB 的展开身份全部一致。该差分暴露了两处**验证脚本**缺陷并修正：上游模块 import 的是 `three` 包（bundle），脚本必须读取同一模块实例，否则读到的是另一份 `ColorManagement.spaces`；ES 模块命名空间导出顺序按规范为字典序，比较改为按集合。另有自实现单测的一处错误：把 Matrix3 的存储当作行主序（实际列主序，`elements[1]` 是 n21），已按源码修正期望值。
- `threecpp.threejs-simplex-noise-parity`：**1,960 个场景逐位一致**（5 组实例表 + `noise`/`noise3d`/`noise4d` 各 1,955 个输入），两侧注入相同伪随机序列；单测 4 cases / 15,454 assertions。
- `threecpp.threejs-convex-hull-parity`：**358 个场景逐位一致**（18 组 hull 状态、14 组初始 hull、18 组 makeEmpty、18 组重复 setFromPoints、18 组 containsPoint、18 组 Face.distanceToPoint、180 次 intersectRay、18 组 ConvexGeometry、1 个空 hull、55 组抛错退化点云）；单测 14 cases / 1,152 assertions。
- addons 全套 **113 cases / 22,297 assertions** 全部通过。审计重新生成：1,251 个模块，partial-unverified 218（+4）、missing 723（−4）、vulkan-port-pending 290、dependency-unverified 20；Acorn 解析错误 0。
- 过程记录：ConvexHull 子代理期间报告“全套 3 处失败均在并发写入的 SimplexNoise.tests.cpp”，该失败随后由其作者修复，最终全套通过；另有一次构建失败是并发编辑造成的竞态，重试即通过（非源码问题）。

## 当前追加验证：addons math 与 geometries 两个集群，2026-10-17

- 新增 `examples/jsm/math` 四模块（ImprovedNoise、ColorConverter、Capsule、OBB；实现由子代理完成，主会话复核并重新构建验证）与 `examples/jsm/geometries` 四模块（ParametricFunctions、ParametricGeometry、BoxLineGeometry、RoundedBoxGeometry；主会话自行实现）。两个集群各自一个差分探针，均直接导入固定 checkout 的上游模块并用 `assert.deepEqual` 比较，无容差。
- `threecpp.threejs-addon-math-parity`：**5,316 个场景逐位一致**（ImprovedNoise 717、ColorConverter/Color 1741、Capsule 151、OBB 2707）；单测 14 cases / 2,007 assertions。
- `threecpp.threejs-jsm-geometries-parity`：**111 个场景 / 34,168 个属性分量逐位一致**；单测 13 cases / 1,015 assertions。addons 全套 92 cases / 5,648 assertions 通过。
- 该差分暴露并修正了核心 `src/math/Color.cpp` 的 `setHSL` 末位缺陷：上游为 `p + ( q - p ) * 6 * ( 2 / 3 - t )`，C++ 原实现把 `( 2 / 3 - t )` 先乘，产生 1 ulp 偏差。修正后 `color-management-unit`、`color-management-native-lifetime`、`threejs-color-management-parity` 均通过，确认无回归。这是本轮唯一的核心文件改动，由主会话审阅后保留。
- 复核中发现并修正了自实现测试的两处问题：把 oracle 输出的 float32 属性值当作 double 期望值（改为按公式重算的 binary64 值），以及 RoundedBoxGeometry 缺少 `clone()` 覆写（上游 `new this.constructor().copy( this )` 会返回同类实例；C++ 基类 clone 只能返回 BufferGeometry）。两处均先由单测失败暴露，修正后差分与单测同时通过。
- 审计重新生成：1,251 个模块，partial-unverified 214（+8）、missing 727（−8）、vulkan-port-pending 290、dependency-unverified 20；Acorn 解析错误 0。

## 当前追加验证：BufferGeometryUtils，2026-10-17

- 新增 `examples/jsm/utils/BufferGeometryUtils`（14 个导出；`computeMikkTSpaceTangents` 因缺少第三方 MikkTSpace 依赖而显式抛错，不伪造结果）。实现由子代理完成，主会话另行复核并重新构建验证。
- 强制重编受影响的三个对象（本机 ninja 不跟踪头文件依赖）后：`THREECPPAddonTests.exe "[buffergeometryutils]"` **20 cases / 189 assertions** 通过；addons 全套 **65 cases / 2,626 assertions** 通过，无回归。
- 差分 `compare-buffer-geometry-utils.mjs`：直接导入固定 checkout 的该模块（类来自同一 checkout 的 `build/three.module.js`），**110 个场景 / 15 个操作逐字段一致**：computeMikkTSpaceTangents、computeMorphedAttributes、deepCloneAttribute、deinterleaveAttribute、deinterleaveGeometry、estimateBytesUsed、interleaveAttributes、mergeAttributes、mergeGeometries、mergeGroups、mergeVertices、remapAttribute(s)、toCreasedNormals、toTrianglesDrawMode。探针把 `std::cerr` 重定向后连同结果一起输出，脚本拦截 `console.error`/`console.warn`，因此每条失败路径的**文本**也参与比较；比较为 `assert.deepEqual`，无容差。注册为 `threecpp.threejs-buffer-geometry-utils-parity`（CTest 通过）。
- 复核确认的关键语义：mergeVertices 的 `max(tolerance, EPSILON)`/`log10`/`pow` 哈希与 `trunc(v*multiplier+additive)+","` 文本、先 `clone()` 再对全部属性与形变属性用同一 buffers 缓存执行 remapAttribute、最后 setIndex；toTrianglesDrawMode 的三条失败路径与 `clearGroups()`；computeMorphedAttributes 的 material 数组判定与 `influence === 0` 跳过；deinterleaveGeometry 的按身份去重；mergeGroups 的稳定排序。另核实固定版本**没有** InstancedInterleavedBufferAttribute 类，因此实例化分支不可达（该结论与实现说明一致）。
- 记录在案的边界：mergeVertices 在既无 index 又无 position 时与上游一样抛 TypeError（不是返回 null，任务书描述有误，实测以上游为准）；`remapAttribute` 的 buffers 缓存跨调用保留数值、对象身份会重建；`toCreasedNormals` 对上游无法终止的 `tableSize <<= 1` 循环显式抛 JSRangeError；computeMorphedAttributes 的蒙皮路径只有单测覆盖。
- 审计重新生成：1,251 个模块，partial-unverified 206（+1）、missing 735（−1）、vulkan-port-pending 290、dependency-unverified 20；Acorn 解析错误 0。

## 当前追加验证：SkeletonUtils，2026-10-17

- 新增 `examples/jsm/utils/SkeletonUtils`（clone / retarget / retargetClip）。单测 4 cases / 53 assertions 通过。
- 差分探针在 C++ 与 Node 两侧用同一组字面量骨架运行同一操作，字面量漂移只会导致比较失败而不会静默通过：**3 个模式逐位一致** —— clone（层级、每个 SkinnedMesh 的重绑、骨架与骨骼的独立性、bindMatrix、源骨架未被改动）；retarget（目标骨骼 position/quaternion/scale、写回的默认值，另有 hip=spine、scale=2、hipInfluence=(1,0.5,0.25)、hipPosition、preserveBonePositions=false 的组合）；retargetClip（产出片段名、时长、4 条转换轨道的 times/values、fps=3、采样后的目标骨骼，以及 Skeleton 源形式的轨道名与时长）。注册为 `threecpp.threejs-skeleton-utils-parity`。
- 差分抓到一处真实缺陷：retargetClip 的骨骼查找误用了未回退的候选名，而上游是 `getBoneName( bone, options ) || bone.name`；修正后 3 个模式全部通过。
- 适配记录：裸骨架源在上游经 SkeletonHelper 携带 `skeleton` 供 `.bones[name]` 绑定解析，本移植改用持有同一骨架的空 SkinnedMesh；options 为值类型并把解析后的默认值写回，与上游可观察行为一致。
- 审计重新生成：1,251 个模块，partial-unverified 205（+1）、missing 736（−1）、vulkan-port-pending 290、dependency-unverified 20；Acorn 解析错误 0。相关 CTest 7/7 通过。

## 当前追加验证：CurveExtras 与 JSNumberMath.pow，2026-10-17

- 新增 `examples/jsm/curves/CurveExtras`（14 个装饰曲线）。单测 5 cases / 77 assertions 通过；差分导入固定 checkout 的 `CurveExtras.js`，**1,224 个场景逐位一致**：28 次构造（默认与显式 scale）的采样点、切线、`arcLengthDivisions` 8/200 的弧长与 `type` 字符串，外加 774 组 `Math.pow` 与 212 个 `Math.sin`/`Math.cos` 输入。注册为 `threecpp.threejs-curve-extras-parity`。
- 差分前先做了独立判定实验：58,050 组 `(x, y)` 上 `std::pow` 与 Node `Math.pow` 有 **3 处位级不一致**（`Math.pow(1.000093339211477, 2)`、`Math.pow(±1.7976931348623157e308, 0.5)`、`Math.pow(0.9999999999999999, 0.5)`），因此直接使用 `std::pow` 会破坏公式一致性。
- 追溯固定 Node 源码后确认：`--use-std-math-pow` 在 Node v26.5.0 中默认为开，`v8::internal::math::pow` 只补 ECMAScript 特例与 `y === 2`/`y === 0.5` 两个编译器捷径，其余委托 `std::pow`；据此在 `src/math/JSNumberMath` 中按该包装实现 `pow`，未移植 `base::ieee754::legacy::pow`。来源 `deps/v8/src/numbers/ieee754.cc`（SHA-256 `0582ca75…`）已登记 `upstream.json`。
- 边界：通用分支与固定 Windows oracle 位级一致；其他平台的 libm 属另一份末位契约。`Math.pow` 的成功对照同时为既有的 sRGB/颜色传输等 `pow` 使用点提供了可复用实现，但这些模块自身的位级验收仍未执行。
- 审计重新生成：1,251 个模块，partial-unverified 204（+1）、missing 737（−1）、vulkan-port-pending 290、dependency-unverified 20；Acorn 解析错误 0。`addons-unit`、`nurbs-parity`、`curve-extras-parity`、`port-audit` 5/5（`-R` 筛选中 4/4）通过。

## 当前追加验证：NURBS 全家族差分与 surface/volume，2026-10-17

本轮在上一轮 CPU 组合（`THREECPP_BUILD_VULKAN=OFF`，本机无 Vulkan SDK 头与 glslangValidator）基础上补齐 NURBS 家族：

- 新增 `NURBSSurface`、`NURBSVolume`（按固定源码复制 `knots.length - degree - 1` 的控制点块并重建 Vector4，缺失控制点抛上游 TypeError）。C++ 单测合并为 13 cases / 179 assertions 全部通过。
- 新增 NURBS 差分探针与 `compare-nurbs.mjs`：直接导入固定 checkout 的 `NURBSUtils.js`、`NURBSCurve.js`、`NURBSSurface.js`、`NURBSVolume.js`，同一场景在两侧执行后逐字段比较。**98 个场景全部一致**：findSpan（含域外与 p=1/2/3）、calcBasisFunctions、B-Spline 点、基函数导数矩阵、B-Spline/有理/NURBS 导数、calcKoverI、曲面与体点、曲线采样与切线、曲线 JSON 字段、clone 的 arcLengthDivisions 与独立性，以及缺失控制点的 TypeError。上一轮只登记为 partial-unverified 的 NURBSUtils/NURBSCurve 由此获得实际差分证据。
- 探针协议按“场景文本由 mjs 生成、C++ 只回显结果”实现，避免两侧各自构造输入造成假一致；过程中修正了探针网格解析把扁平点表当成行列表的问题（该错误由差分直接暴露，未进入源码）。
- 注册 CTest：`threecpp.threejs-nurbs-parity` 通过；`addons-unit`、`threejs-sort-utils-parity`、`threejs-controls-parity`、`port-audit` 同步通过（5/5，合计 6.67 秒）。
- 审计重新生成：1,251 个模块，partial-unverified 203（+2）、missing 738（−2）、vulkan-port-pending 290、dependency-unverified 20；Acorn 8.11.2 解析错误 0。

这些结果仍未接入任何几何体或渲染路径，NURBS 家族只具备 CPU 行为证据。

## 当前追加验证：addons 排序/Controls/NURBS 与审计刷新，2026-10-17

本轮所有结果来自 `THREECPP_BUILD_VULKAN=OFF` 的 CPU 组合（本机仅存在 Vulkan 运行时 DLL，`VULKAN_SDK` 指向的目录已不存在，SDK 头与 glslangValidator 均缺失，因此 Vulkan 目标未参与构建与测试）。完整 CTest 终态 **148/150**：`threecpp.threejs-webgl-lights-states-parity` 在 1,500.12 秒超时（既有已知项），`threecpp.port-audit` 因新增模块后清单过期而失败；重新运行 `node utils/port-audit.mjs ../three.js` 后该测试 5/5 通过。

- `examples/jsm/utils/SortUtils`（radixSort）按固定源码实现；C++ 单测 8 cases / 1,943 assertions 通过。差分直接导入固定 checkout 的 `examples/jsm/utils/SortUtils.js`，748 个场景、178,302 个元素、7 种 getter、reversed 与调用方 aux/内部 aux 组合逐项一致，并比较排序结果最终落在 `arr` 还是 `aux`。移植中发现一处 C++ 求值顺序缺陷：`a[ i ] = a[ -- i ]` 在 JavaScript 中先求目标索引、C++17 先求右操作数，按原语义显式改写后差分才通过；原失败组合保留在上述场景中。
- `src/extras/Controls` 单测 5 cases / 40 assertions 通过；与实际 three.js 类差分构造默认值（含 keys/mouseButtons/touches）、8 步 connect 序列（undefined/null、覆盖 disconnect 的调用计数）及 EventDispatcher 继承关系一致。
- `examples/jsm/curves/NURBSUtils` 与 `NURBSCurve` 单测 9 cases / 139 assertions 通过，参考值由固定 Node oracle 实际运行上游两个模块生成，覆盖 findSpan、基函数与导数、B-Spline 点/导数、有理导数、曲面/体点、曲线 getPoint/getTangent 与 copy/clone/JSON；越界控制点保留上游 TypeError。独立差分探针尚未建立，不登记为完成模块。
- `utils/port-audit.mjs` 重新生成：1,251 个模块，partial-unverified 201（+4）、missing 740（−4）、vulkan-port-pending 290、dependency-unverified 20；Acorn 8.11.2 解析错误 0。文件存在仍只构成存在证据。

构建环境：本机 MSVC 为中文界面，CMake 检测得到的 `/showIncludes` 前缀是乱码（缓存值 `娉ㄦ剰: 鍖呭惈鏂囦欢:`），Ninja 无法建立头文件依赖记录，修改头文件后 `cmake --build` 会报告 `ninja: no work to do` 并沿用旧对象；本轮以显式删除受影响对象强制重编规避，并把前缀固定为 ASCII 值。该限制属工具链环境问题，与源码一致性无关，但会影响后续增量构建的可信度。

## 当前追加验证：uniform 编码与原生对象接入，2026-10-14

batch19 最终组合的 Debug/Release 全目标构建均已成功。Release 完整 CTest 终态为 **151/152**，耗时 1,746.63 秒；`threecpp.threejs-webgl-lights-states-parity` 在 1,500.12 秒超时。Debug 完整 CTest 终态为 **150/152**，耗时 5,795.20 秒；`threecpp.threejs-webgl-programs-parity` 与 `threecpp.threejs-webgl-lights-states-parity` 分别在 1,500.12 / 1,500.11 秒超时，材质差分则在 1,822.71 秒通过。此轮未修改超时配置、场景或断言，完整回归尚未通过；源冻结清单保持 1,189 文件，原终态日志保存在项目外。

以下工作先在项目外完成专项验证，现已合入根项目（81 个生产/测试/依赖与构建文件）；这些专项结果仍不替代组合回归。原生编译选项开启后的根 Debug/Release 配置已成功，完整源依赖正在重建，组合测试待执行：

- `WebGLUniformsGroups` 按原源码实现 std140 布局、上传命令顺序、每帧缓存、动态 getter/方法、重入与 dispose。Debug/Release 各 136 场景、22,944 项实际上游比较通过。后续窄修移除函数源码换行规范化，五条可见函数文本与固定 checkout 的原 CRLF/注释逐字一致；初版证据保留。
- `VulkanUniformBuffer` 基于反射布局编码数组、结构、非方阵、row-major、64 位标量及显式运行时数组长度；输入转换在上层完成。补齐每一维 ArrayStride，真实有效 SPIR-V 的外层显式 padding 也保留。双配置原反射回归与新增检查共 10 cases / 216 assertions 通过；SPIR-V 由匹配 Vulkan 1.1 目标的静态验证器检查。
- 外部 Renderer 使用反射块模板编码已求值的纹理/实例 uniform 快照，上传长度与 descriptor range 来自反射存储，替代 C++ struct 的内存布局。所有 Vulkan 对象以新增 `Array.strides` 头重新编译，不混用旧 ABI。两种配置原四项 GPU 回归各 664 assertions、59/38/76 checks 通过；固定 MeshBasic 路径、RTX 3070 Laptop、validation=0，尚非全部材质接入。
- 真实 `UniformsGroup`、`Uniform`、Vector2/3/4、Color、Matrix3/4 的组合暴露出缺失 `equals` 和构造器 owning TLS 缓存。候选补齐六种严格比较及读取/短路次序，并使构造器与 ID 计数归属当前 realm。原基线三项退出/ID 检查失败，修复后两配置各 10 cases / 73 assertions 通过；真实对象上传/更新/dispose 对照各 9 场景 / 20,214 比较，借用 receiver/getter/NaN/负零/GC/源码元数据对照各 78 场景 / 1,018 比较通过。复制原主单测全部 87 个翻译单元，另合入已复核的 GC fixture keeper 顺序修正，Debug/Release 聚合终态各 657 cases / 205,135 assertions 全部通过；原聚合联编缺少 fixture 头的失败日志保留，补齐原文件后才登记结果。

- 原生 ESSL 编译库候选使用固定并校验完整源树的 glslang / SPIRV-Tools / SPIRV-Headers，保留原语言解析、链接与 AST 转换，所有结果独立拥有数据。项目外生产 CTest 两配置各 4/4 通过，68 份 SPIR-V 与冻结原型逐字节一致；25 个材质源码对编译成功，RawShaderMaterial 原默认无效输入仍失败。新增映射比较 674 项，原二进制/布局检查 19,961 项通过。完整 Program 命令绑定与生产 Renderer 接入仍待完成。
- `VulkanProgramUniforms` 从两个阶段的完整反射块建立独立存储，应用 uniform 与 draw 私有字段分开访问，矩阵/结构/数组使用实际偏移与步长，sampler 保存纹理单元赋值。候选两配置各 7 cases / 50 assertions 通过。原 GPU 夹具 13 个场景保留，改用真实原生 ESSL 编译与反射存储上传；两配置与重新执行的原 ESSL OpenGL 对照各 17,280 通道、最大差 0。这里只验证开发场景上传，未证明全部材质像素、真实 sampler 描述符或 Renderer 接入。
- 原生 heap 安全点候选保留逐 hook 调用、立即 owner 保活与字段快照，减少无 JS 字段数学对象的图构建。两配置与原实现对照各 77 cases / 614 assertions；Release 注入可恢复分配失败及重试 49/37，Debug 排除已确认 MSVC noexcept 容器代理分配后为 78/64。最终完整灯光差分 98 场景 / 47,607 比较通过，耗时 2,010.77 秒，仍超原 1,500 秒配置，不能作为超时已修复的证据。原未过滤 Debug 终止与主动停止的旧候选记录保留。

- `WebGLState` 及必要的 String.indexOf、共享 ReversedDepthFuncs、Vector4/Color 管理方法已另合入根项目。最初项目外双配置各 947 场景 / 360,358 比较、realm 3 cases / 9 assertions、原 7 个测试翻译单元 52 cases / 328 assertions 通过。独立复核发现 Vector4.fromArray 的 Symbol 偏移提前抛错，以及 Color.set 的借用 receiver 空操作分支误取 native payload；独立窄修保留原失败，两配置扩充至 954 场景 / 362,525 比较通过，realm 和原 7 TU 亦通过。原包三项原文件发生仅物理 LF/CRLF 转换，已核对 normalized 哈希一致并单独登记实际字节，未改写原 manifest。完整 Vulkan 状态命令适配仍待实现。

这些改动均不引入 CEF 或 JS 运行时桥接；Node/OpenGL 仅用于开发阶段对照。模块全量一致性、生成 ESSL 的生产渲染接入及 Linux/macOS 验收仍未完成。

本轮根组合初始源码冻结 1,271 文件。Debug 的核心库与 Vulkan 库均构建成功，新增所有 Vulkan CPP 使用更新后的反射头重新编译；Release 核心库成功，但其 Vulkan 依赖构建在 SPIRV-Tools 的 265 字符 MSBuild .lastbuildstate 路径处报 MSB3501。原日志完整保留，未把该配置登记成功；后续改用更短的项目外构建目录重建。两配置匹配初始组合的核心库已独立复制并登记哈希，供后续候选验证使用。

已另合入原生编译器窄追加：真实单 shader 的 validateESSLStage，以及带 attribute binding 的链接入口；原 pair 入口仍转发空绑定。项目外 Debug/Release 各 15 项 API 检查通过，各 68 份原 SPIR-V 与 377 个原 JSON 字段完全一致。此结果不代表 Program 命令层或所有 active uniform/attribute 行为已对齐；新根组合仍待重建。

追加根组合 build02（State 954 场景与编译器窄追加，尚不含后续数组/回调候选）：Debug、Release 全目标构建均成功，Release 短构建路径修复了上述 MSB3501。真实根库的原生 ESSL、SPIR-V 反射、uniform 编码及两个 GPU 对照专项各 9/9 通过，分别耗时 11.76 / 6.80 秒。测试后冻结清单 1,273 个文件哈希全部一致，终态与 LastTest 已另存项目外。完整组合回归尚未执行。

之后追加合入数学属性键/默认回调修复，共 8 个已核对前置链与候选哈希的文件；候选双配置各 1,018 场景 / 382,660 比较、realm 4 cases / 20 assertions、原 7 TU 52 cases / 328 assertions 通过。发现并保留先包装后原生注册和旧 callback 快照的两处互通失败，后续修复继续独立验证。本次仅清理已识别的单个 Python 生成 pyc 和其空目录，记录原哈希；生成器已阻止此缓存再产生，源码元数据 --check 通过。

新增 TextureUtils 上层完整接口及 15 个实现/测试/生成文件，另登记 CMake 和 Three.Core.h。项目外候选 Debug/Release 各字节数 7,060 输入 / 35,454 比较、变换与元数据 6,130 场景 / 272,835 比较、模块 realm 2 cases / 17 assertions 全部通过。变换检查保留 image 重复 getter、aspect 转换、属性目标替换、只读/抛错后的部分写入、GC 和递归重入；九条可见函数/类文本逐字比较。独立只读复核未发现现有 JSValue 类型范围内的额外缺陷。新根组合尚未重建；真实 nativeTexture 缺 image/source 等桥接，未标记 TextureUtils 全量完成。

另合入 SPIR-V 矩阵数组窄修及四项新矩阵检查：按实际 OpMemberDecorate / OpGroupMemberDecorate 读取 MatrixStride 和主序；底层 SPIRV-Reflect 不支持的分组注解只在私有反射副本展开，应用原 SPIR-V 保持不变。独立复核发现合法空组误报，第二补丁将其保留为 no-op。原三组反射/uniform 测试与新增 ESSL mat2[2]、行/列主序非方阵数组、嵌套结构数组内 64 位矩阵、合法空组共 21 cases / 580 assertions 双配置通过；所有输入先经 Vulkan 1.1 验证，检查实际物理字节，未放宽 Buffer 拒绝规则。两个补丁前置链及全部记录哈希已核对，新根组合验收待执行。

第五版回调互通 13 个文件已核对基线与候选哈希后合入：Property 注册记录、独立快照与弱观察器修复先包装后注册和旧函数跟随新注册的问题。独立复核补充 setter 抛错/嵌套注册条件恢复，以及 observer 的 std::function 复制须在提交前进行。最终源两配置专项各 40 cases / 310 assertions、realm 4/20、原 7 TU 52/328 通过；完整 1,054 场景 / 394,098 比较属于 observer-copy 前置前的已冻结源，最终根组合将另行运行，不冒充同一哈希的完整验收。早期共享输入被重写导致长度失败、旧探针占用导致重链失败均保留，后续已冻结独立输入。完整纯 C++ owner 保活动态管理回调仍有已测缺口，后续独立实现继续推进。

根组合 COMBINED03 冻结 1,292 个文件，650 个根 CPP 已在不修改内容的前提下强制重新编译，避免 MSBuild 沿用旧头文件 ABI 的对象。Debug/Release 全目标构建终态均为 0；Release 完整 CTest 已通过 172/172，耗时 2,330.96 秒，结束后 1,292 个文件哈希全部一致。Lights 差分耗时 2,050.27 秒；Debug 完整 CTest 仍在运行，尚无双配置完整组合通过结论。9,000 秒为本轮正确性观察窗口，部分项目保留显式超时；原 1,500 秒性能门槛仍未通过，不以延长观察窗口替代优化。

项目外 WebGLMorphtargets 候选按固定原源码生成三个静态 C++ 函数；最终源经 clean-first 实际重编，Debug/Release 各 493 场景（含 170 个 getter、部分写入、异常和回调重入场景）与实际 three.js 输出一致，函数文本逐字比较。额外使用实际 Node --expose-gc 验证三个所有权边界、33 个对象活性字段，两配置均一致。两处原失败完整保留：整调用 frame 额外保留未捕获的 object/program/uniforms/influences，以及函数声明 id 被误判为引用导致 update 函数多保活。修复将活动调用 frame 与保留的共享闭包变量分开，保留回调之间的实时赋值。一次仅修改生成 .inc 而 MSBuild 复用旧对象的结果未登记为新源验收，后续均强制重编两个翻译单元。生成器 --check 与从固定 checkout 重新抽取的 Acorn AST 均逐字复现产物。

此形变候选尚未合入根项目：当前差分使用明确的开发纹理导入夹具，验证的是上层协议；真实原生 DataArrayTexture 桥、公共 Vector2/Vector4 构造器接入及 Vulkan 形变纹理/采样仍待完成。不得据此标记模块全量完成。

另建真实 BufferGeometry 形变字段候选。旧库在 Debug/Release 各实际复现四项不一致：map/array 身份及 C++ 与包装对象两个方向的修改可见性。首版候选完整重编 Debug 核心库后，24 个字段与实际 Node 一致；两个 GC 边界、8 个活性字段也一致。该首版源码、库和探针单独封存，未将其当作后续源码通过证据。

后续形变字段描述符、任意 morphTargetsRelative 值与消费逻辑候选的完整 Debug 重编成功，53 个旧用例实际为 26 通过、27 失败，独立探针退出 1。错误为普通内部对象调用仅供 native host 使用的槽接口，全部原源码、二进制与日志保留。修复正在项目外继续验证；还发现并修正准备中的 for-in/自身键枚举区别、空数组丢键、数组 push 和 clone/toJSON 动态调用顺序、删除重建字段顺序。新候选尚无通过结论。独立 for-in 枚举器在 Debug/Release 各 37 个实际 Node 场景与 GC 保活/释放检查通过，其语言层证据不替代新的 Geometry ABI 联合验收。

## 当前实施批次：程序生成、正则表达式与 Vulkan 接口，2026-10-14

在 batch18 双配置 130/131 的失败基线上，已按依赖顺序合入 Unicode 默认大写、callable builtin 构造钩子、String/RegExp、WebGLProgram、WebGLPrograms、SPIR-V 接口反射、VulkanPipelineLayout 与 Cache 无 owning TLS facade。全部窄补丁与文件哈希核对完成；String 候选携带的旧 JSValue 全文件未覆盖根，原 ArraySpeciesCreate/filter 及 intrinsic species getter 保持。测试与生产源已登记 CMake，第三方来源/哈希/许可证登记 upstream.json，审计重新生成，AST 错误为 0。

初始联编清单冻结 1,172 文件，Windows Debug/Release 全目标构建均终态成功，日志前缀 implementation19-initial。新增专项 CTest 两配置均终态 14/15，分别耗时 1,015.09 秒和 95.19 秒；唯一失败为 WebGLProgram 原真实 Texture 退出检查（6 cases / 34 assertions 中各失败 1）。原主单测两配置各 649 cases / 205,001 assertions，保留 8 个生命周期失败（原 5 个加 Cache 的 3 个检查）。此阶段尚含 DefaultLoadingManager 的旧 owning TLS，以及真实 Texture/native payload→JSValue→heap 的退出环。全部 1,172 个冻结哈希及文件集合再次核对一致，未改写失败断言或结果。

后续已合入 DefaultLoadingManager/Loader 弱原型缓存、AbortSignal/AbortController 弱原型缓存、真实材质 shaderSource 对照及 VulkanShaderModules，并登记 CMake。Manager 候选以原主单测全部 84 个源文件加 Cache/Manager/Abort 新检查在同一进程双配置通过 657 cases / 205,135 assertions；实际 Node 421 场景 / 11,781 比较加 4 个 GC 快照，既有 Loader foundation 14,904 / 15,324 和 parsers 103 / 4,350 亦双配置通过。这些是集成前候选证据。根项目后续清单冻结 1,183 文件，匹配联编的四项集成专项两配置均终态 4/4，耗时 Debug 128.86 秒、Release 7.98 秒；主单测 657 / 205,135、Manager 421 / 11,781、真实 shaderSource 26 / 3,835 / 52 份源码和 ShaderModules 4 / 90 全部通过。测试后 1,183 个哈希及文件集合核对一致，详细 LastTest 日志单独保留。通用堆退出候选尚在项目外验证，完整集成回归尚未执行。

VulkanShaderModules 在 borrowed device 上拥有选定 entry point 的 shader 句柄、接口副本和入口字符串；先完成全部反射/容器准备，再创建 GPU 资源，失败只逆序释放成功句柄。移动与 reset、错误输出句柄和实际并发创建/销毁检查双配置各 4 cases / 90 assertions。现有 VulkanRenderer 改由该所有权对象提供 pipeline stage 描述；匹配根依赖的外部 Renderer 副本双配置分别通过原 GPU 664 assertions、裁剪 59 checks、裁剪生命周期 38 checks、顶点绑定 76 checks。同行只读复核未发现新增事实缺陷。此变更仍使用原固定 MeshBasic SPIR-V，尚未将 WebGLProgram 生成源码接入 GPU。

现有固定 MeshBasic Renderer 的布局也已改为以 ShaderModules 接口、实际物理设备限额及一个颜色附件创建 VulkanPipelineLayout，替代手工的 12 项绑定与 push constant 声明；descriptor 写入、uniform ABI 和 shader 源保持。该一文件窄补丁的匹配外部 Renderer 双配置均实际通过原四项 GPU 回归（664 assertions、59/38/76 checks）。首轮启动脚本将目录与文件名作为独立参数，测试未执行；该 harness 失败另存记录，修正路径后才登记成功。该改动已根集成，完整根回归待最终组合重建。

真实材质源码夹具调用原生 WebGLPrograms→WebGLProgram 及实际 ShaderLib/ShaderChunk，与固定上游 Node 双配置各比较 26 场景 / 3,835 项 / 52 份完整源码；包含 __VERSION__/GL_ES 自定义分支。fixture 显式设置 customProgramCacheKey，不能据此证明默认 onBeforeCompile.toString 元数据或 ESSL→Vulkan 语义转换完成。根项目新差分输出目录在构建树中，不写入源码树。

后续根组合又合入原生 heap 安全点、两阶段 realm 退出与 native ownership 图固定点检查。每个 ownership hook 返回后立即保活描述的 owner 并捕获非拥有字段快照，trace、析构或后一 hook 重分配容器后不再读取旧字段地址；collector 临时 owner 不计作应用根。最终图增量及独立复核在项目外双配置通过 28 个退出/图变更用例，Program 6 cases / 34 assertions、WeakValue 11 / 483、NativeArray 131 checks 和 11 个原生模块退出检查。专项 NativeGC 聚合与原 baseline 仍同有 59 != 53 的一个失败，未改断言；这些候选证据不代替最终根组合回归。

同一组合通过独立窄补丁修复 Material.onBeforeCompile/customProgramCacheKey 的 name 与已知原源码文本。源码元数据存于函数内部 record，原 Function.prototype.toString 和动态 getter/call 保持；仅两方法提供元数据。项目外双配置各 4 cases / 26 assertions，并与锁定 Material 的实际 Node 场景比较 26 个字段；原 5 个不一致字段记录保留。根 CMake 已登记两组独立单测及差分，完整 Debug/Release 重建和 CTest 尚待终态。

集成前各配置：Unicode 大写对所有 1,114,112 个码点和 10,012 个 UTF-16 字符串精确对照 Node/Unicode 17；RegExp 93,707 场景中 93,003 精确支持、704 明确未实现，协议 1,800、GC 6；String/RegExp 新单测 11 cases / 136 assertions。有效未支持的正则语法/flags 不作为语法错误或已支持功能登记。

WebGLProgram 各配置实际源码主语料 1,084 / 176,024 比较、追加语料 288 / 65,069、GC 3 / 24，全部通过；单测保留 5/6 cases、33/34 assertions 的原 Texture 退出失败。WebGLPrograms 最终匹配 RegExp 35A 依赖，各配置 2,620 / 482,804 比较、7 cases / 278 assertions；方法独立保活 14 / 168。CPU 命令协议调用真实 nativeWebGLProgramConstructor，未以 fake Program 替代。

SPIR-V 接口拥有选定 entry point、descriptor/block、输入输出和 push constant 的独立副本，各配置 4 cases / 105 assertions。固定 Khronos SPIRV-Reflect 563dc9a16d0e86145e12a66bb61f0695ca4a14b9，源文件/许可原样保留。Vulkan 布局各配置 5 cases / 96 assertions，RTX 3070 Laptop GPU 实际创建/销毁 97 个布局、2 个 shader modules 与空布局，覆盖并发与所有创建失败边界；补齐 framebuffer 附件的 fragment resource 限额计数。GPU fixture 已按 advertised extensions 支持 portability enumeration/subset；仅 Windows 运行，未启用 Khronos validation layer。

尚未因本批完成的内容包括：原 ESSL 300 语义到 Vulkan SPIR-V 的通用转换、GL active uniforms/attributes 元数据与实际 GPU 程序绑定、完整 graphics/compute pipeline、传统 Renderer 和现代 nodes/TSL 全量接入，以及 Linux/macOS 验收。原生 glslang CLI 编译目前接收 Vulkan GLSL；直接改写 #version 会改变用户 __VERSION__/GL_ES 行为，不能视为通用实现。

## 上一实施批次：颜色管理、图层、shader 缓存与编译基础，2026-10-13

固定上游不变。已合入 ColorManagement/WebGLUtils/Object.assign、管理 Layers 与 UniformsUtils 导出、WebGLShaderCache、Number.toFixed/NumberData、Array.filter/ArraySpeciesCreate、get/call 线程检查和 VulkanShaderCompiler。上一批三个失败项的 realm/首次初始化修复亦已合入。首次完整构建均因 ShaderCache 两个 probe 缺少 fixture 搜索路径失败；仅修复 test/CMakeLists.txt 的两个 target include 目录，原失败日志保留。

修复后 Windows x64 Debug、Release 完整构建均成功；完整 CTest 均终态 **130/131**，分别耗时 **1,356.45 秒、133.97 秒**。主单测 643 cases 中 638 通过，204,961 assertions 中 204,956 通过；五处失败为 Number 原型、模块首次 realm/跨线程、Array species getter 及 ShaderLibrary 的生命周期检查。真实库独立复现确认 Cache 与 DefaultLoadingManager 的 owning TLS 在新线程入口提前创建并持有 realm；修复候选尚未合入。本批未获全绿，原断言未弱化。Layers/UniformsUtils 的 4,253 个场景及此前失败的灯光检查均已在完整回归通过。

2026-10-14 再次核对 repair1 冻结清单，全部 1,119 个文件哈希一致。构建、测试日志与冻结清单保留在项目外，前缀 implementation18-repair1。当前审计为 1,251 模块（196 partial、745 missing、290 Vulkan pending、20 dependency pending），347 个模块存在 C++ 文件。下一批候选单独集成验收，不改写本批失败结果。

集成前 Debug、Release 各自专项通过：颜色管理 399、WebGLUtils 1,685、Object.assign 65 个实际 Node 场景；Layers/UniformsUtils 4,021 场景 / 35,122 比较，新加共享颜色管理联动 232 场景等待集成后验证；ShaderCache 7,930 场景 / 1,575,920 比较及 11 个 GC 快照；Number 37,850 精确字符串场景、1,343 协议场景及 6 个 GC 快照；filter/species 905 场景 / 28,690 比较、4 cases / 26 assertions。有效非十进制 Number 格式的 36 个未实现边界单列，不计作支持。

VulkanShaderCompiler 使用原生 glslang 进程，不调用 shell，保留诊断、链接失败和临时资源清理。Windows 两配置各 3 cases / 27 assertions；独立复核各 62 checks，覆盖 Unicode/特殊字符路径、并发、失败恢复和坏 SPIR-V。显式 close 修复最终刷盘错误被析构吞掉的问题。仅检查 SPIR-V 基本结构，Linux/macOS 未运行；项目外 GPU 验证 Renderer 副本未合入，完整 WebGLProgram/pipeline/binding 仍待实现。

模块 facade 无活 realm 时拒绝修改；ShaderLibrary 原断言转到独立线程并转回异常；灯光 oracle 显式保留与 Node 同寿命的 realm。Array species getter 提前回收的失败记录保留，按现有内建保活规则修复，实际 Node 普通函数对照仍正常回收。

## 上一实施批次：集合、能力查询与着色器库，2026-10-13

固定基准为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev。已合入 Map/Set、Symbol 属性键、同步 Iterator、StringData、WebGLExtensions/WebGLCapabilities、警告协议、ShaderChunk/ShaderLib、WebGLShader 和 WebGLAnimation。原生运行时属性键入口先验证无效接收者，再转换键；Object.prototype 的两个 legacy 方法保留先转换键的例外顺序。此窄修保留双配置修复前 240 处差异及修复后的 1,070 个 Symbol 场景。

本批 1,071 个生产、测试、工具、示例、构建与审计文件已冻结，Windows x64 Debug、Release 完整构建均成功。Debug、Release 完整 CTest 终态均为 **113/116**，耗时分别 1,312.94 秒、116.11 秒；失败为主单测中的两个 ShaderLibrary 生命周期/首次初始化检查，以及 WebGLLights 单测与差分。本批完整回归尚未通过，原失败日志保留，不能把集成前专项通过登记为最终成功。源冻结清单已再次核对，全部 1,071 个哈希保持一致。

当前失败调查显示：新 ShaderLibrary 检查需要独立线程的首次 realm，主单测已有 owning TLS 根会影响最后根释放和首次初始化；LTC 的连续基础值配置需要明确保留 UniformsLib 句柄；灯光差分须像同一个 Node 进程一样，在所有场景间保留同一 realm，不能每个场景重置模块版本。窄修候选专项通过，原断言、场景和比较保持不变；修复合入下一批，不改写本批失败结论。模块解析器在没有活 realm 时的修改将明确拒绝，避免报告成功后配置立即丢失。

集成前各候选的两种配置专项通过；根库首次完整重建后的 Animation Release 已通过 628 个实际上游场景和 2 cases / 22 assertions。同行独立构建另验证 30 个实际 Node 重入/newTarget 场景及 4 个闭包 GC 场景，不能代替最后集成后的完整回归。

| 集成前双配置专项 | 每种配置的证据 |
| --- | --- |
| Map/Set / Symbol | 11,794 scenarios / 96,984 comparisons；1,070 / 10,037 |
| 集合与迭代器 GC | 9 个精确快照；2 个单独记录的 clear 旧表更早释放边界 |
| 集合独立复核 | 64 次走查、16,384 次操作、205,444 次值比较；24 个原生 GC 检查 |
| 能力查询 / 环境保活 | 493 个固定上游协议场景；8 个实际 Node GC 场景 |
| ShaderLibrary / WebGLShader | 341 scenarios / 116,012 comparisons；1,610 scenarios |
| shader 单测 / 旧 uniform 回归 | 6 cases / 48 assertions；122 scenarios / 1,993 comparisons |

Shader 源包含全部 127 个 GLSL 模块、145 个字符串导出、141 个聚合键与 18 组定义。根库两项生成器 --check 通过；完整文本差分独立导入实际上游，保留原 GLSL 空白。UniformsLib 迁移为无 owning heap 的解析器，全部消费者需要匹配重编。UniformsUtils 的 clone/slice 赋值先捕获原目标；异常、回调替换及原目标写入已有实际源码失败证据。模块初始化仍采用明确的原生惰性策略，不宣称完整 ESM 加载/TDZ。

能力查询使用注入的原生命令对象，ShaderLibrary/WebGLShader 是字符串和 CPU 协议，Animation 依赖注入的帧调度 context。实际 Vulkan 设备能力、完整 program/SPIR-V/pipeline/binding，以及平台显示刷新驱动尚未因本批完成。既有 Vulkan GPU 回归将与完整测试一起运行；Linux/macOS 尚未验收，Khronos validation layer 不可用。

材质全量差分只将 CTest TIMEOUT 设为 3,600 秒：此前完整候选 Debug 耗时 1,600 秒，超过默认 1,500 秒。案例、输入、数值比较与 GC 检查点保持原样。根库上批在原默认限制内已通过，无超时失败被改记成功。

审计 1,251 模块：196 partial、745 missing、290 Vulkan pending、20 dependency pending；345 个模块存在 C++ 文件，其中 149 个位于渲染目录。新增的大部分文件为原 GLSL 字符串模块，不代表完整渲染器完成；按全量标准完成模块仍为 0。AST 错误为 0。

根库构建日志为项目外 `implementation17-final-all-{debug,release}.log`；源冻结清单 `implementation17-source-freeze.json`。ColorManagement、WebGLUtils、ShaderCache 和其他下一批依赖仍在项目外候选，不计入本批主库验证。

## 上一实施批次：材质 uniform 刷新与 Vulkan 裁剪，2026-10-13

固定基准仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev。Windows x64 Debug、Release 全目标构建成功；完整 CTest 各 **105/105** 通过，并发数 2，耗时分别 1,651.92 秒和 136.70 秒。Debug 的 WebGLMaterials 差分耗时 1,157.40 秒。冻结清单包含 759 个生产、测试、工具、示例、构建配置和生成审计文件；两种配置测试后文件集合与全部哈希保持一致。

| Debug / Release 验证 | 每种配置的结果 |
| --- | --- |
| CPU 主单测 | 605 cases / 204,241 assertions |
| WebGLMaterials 单测 / 实际上游差分 | 6 cases / 55 assertions；2,992 scenarios / 1,298,744 comparisons |
| NativeMaterialsMath 单测 / 实际上游差分 | 6 cases / 109 assertions；1,761 scenarios / 36,079 comparisons |
| Material 共享裁剪数组差分 | 25 scenarios / 1,322 comparisons |
| Vulkan 裁剪 / 生命周期 | 59 / 38 checks；RTX 3070 Laptop |
| Vulkan 裁剪实际上游对照 | 22 绘制场景、2 个 dispose 源码案例、1 个同地址重建相机场景 |
| 既有 GPU 回归 / NativeObject 生命周期 | 664 assertions / 817 checks |
| 全部既有单测、差分及审计 | 通过；AST 错误 0 |

WebGLMaterials 进入 CPU 主库，保留全部材质与雾的 uniform 刷新分支、动态方法调用、赋值和转换顺序、抛错后的部分写入、重入、共享矩阵临时对象及普通函数构造元数据。两个返回函数保留同一构造环境中的 renderer 与 properties；候选阶段发现并修复了原先各自只捕获一个参数的生命周期差异，原失败证据保留。该 CPU 协议尚未替换 VulkanRenderer 手工 uniform 路径，不能据此宣称 GPU Physical 等材质可用。

Material.clippingPlanes 改用共享原生 Plane 数组，字段替换后旧引用仍指向旧存储，copy/clone 独立复制；NativeObject 追踪数组存储及 Plane/normal 的管理回边。此变更涉及 Material ABI，已完整重建核心库与全部消费者。普通 JS 数组、稀疏元素、任意动态元素及其完整 copy/JSON 行为仍待迁移。材质数学适配补齐 Matrix4.makeRotationFromEuler、Matrix3 运算、Vector2.negate、Color.getRGB、Texture.matrix/elements 别名与动态 updateMatrix；sin/cos 使用固定 Node/V8 fdlibm，完整自定义颜色空间和 pow 全值域位级等价仍未证明。

实际 MeshBasic Vulkan 绘制接入 WebGLClipping 的全局/局部平面、union/intersection、投影缓存和 Float32 快照；片元使用实例/形变后的视空间位置。共享相机保留真实管理身份，栈相机借用视图在退出时退役。正常完成重置相机/材质缓存，异常保留上游部分状态；dispose 的动态 WeakMap 删除支持重入。父任务另发现同地址重建相机会误用旧投影，保留修复前的黑像素失败，以不可变相机 id 校验修复，并验证重新投影后的白像素。专项 Debug、Release 各 4/4 通过，两种配置完整回归亦全部通过。

裁剪 oracle 执行固定上游投影、renderer 控制分支和片元不等式，并比较真实 Vulkan 输出；没有浏览器 WebGL 驱动像素对照。阴影 pass、alphaToCoverage、完整程序/材质以及嵌套 render 状态仍未完成。Khronos validation layer 不可用，GPU 输出 validation=0 仅为消息数。Linux/macOS 尚未验收。

父任务对材质差分脚本作独立窄修：去掉已通过 stdin 传输的重复案例文件，仅在失败时向独立临时目录写诊断。Release 完整测试确认源码树未产生这些 JSON 文件。审计为 1,251 模块：195 partial、746 missing、290 Vulkan pending、20 dependency pending；211 个模块存在 C++ 文件，其中 16 个属于渲染目录，仍没有按全量标准标记完成的模块。

项目外日志为 `implementation16-final-all-{debug,release}.log`、`implementation16-ctest-release.log`、`implementation16-LastTest-Release.log`、`implementation16-camera-{build,ctest}-{debug,release}.log` 和 `implementation16-port-audit.log`；冻结清单为 `implementation16-source-freeze.json`。Debug 完整回归日志为 `implementation16-ctest-debug.log`、`implementation16-LastTest-Debug.log`，进程终态为成功。Map/Set、Symbol/Iterator、String 与渲染能力查询的项目外候选尚未合入，不计入本批主库验证。

## 上一实施批次：Vulkan 顶点绑定、CPU 裁剪与缓存生命周期，2026-10-13

固定基准仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev。Windows x64 Debug、Release 全目标构建成功，完整 CTest 各 **96/96** 通过；并发数 2，耗时分别 464.93 秒和 48.09 秒。冻结清单包含 738 个文件；验证期间仅更新测试 README 说明，原清单及该文件前后哈希分别保留。源码、测试代码与构建配置未变，最终文件集合和更新后清单哈希全部一致。

| 验证 | 每种配置的结果 |
| --- | --- |
| CPU 主单测 | 597 cases / 204,180 assertions |
| Vulkan GPU 既有回归 / 新顶点绑定回归 | 664 assertions / 76 checks；RTX 3070 Laptop |
| VulkanBindingCommands 内存单测 | 46 checks |
| NativeArray / NativeObject 生命周期 | 131 / 763 checks |
| WebGLClipping 单测 / 固定上游差分 | 7 cases / 52 assertions；1,486 scenarios / 225,539 comparisons |
| 裁剪数学单测 / 固定上游差分 | 7 cases / 94 assertions；191 scenarios / 16,343 comparisons |
| Array.shift 实际 Node 内建差分 | 335 scenarios / 8,175 comparisons |
| VAO 删除 / 实例数量实际上游控制流 | 2 / 7 scenarios |
| 全部既有单测、差分及审计 | 通过；AST 错误 0 |

MeshBasic 的实际 Vulkan 绘制接入 WebGLBindingStates.setup，保留交错布局、索引、默认属性与 divisor。删除缓冲名称只解绑当前 VAO，其余 VAO 保留已绑定存储；最终引用释放后退役 GPU 资源。buffer 与 vertex 命令共享错误标记，内部状态隔离可修改原型。整数 pointer 与浮点 shader 不匹配、缺失有效绑定或越界时不提交图元，但保留上层回调与逻辑统计。更新了原先错误要求 C++ 抛错的断言，保留无效输入及恢复检查。删除和越界规则依据 [OES_vertex_array_object](https://registry.khronos.org/webgl/extensions/OES_vertex_array_object/) 与 [WebGL 范围检查规范](https://registry.khronos.org/webgl/specs/latest/1.0/#ATTRIBS_AND_RANGE_CHECKING)，并用实际上游命令记录及 Vulkan 像素验证；没有实际浏览器像素对照证据。

InstancedBufferGeometry 的数量读取保留两次动态 _maxInstanceCount 访问、undefined→Infinity、instanceCount 读取及转换顺序；索引上传回调改变 count 后，无效绘制仍按上游更新统计，严格零实例不提交。原始失败日志保留。NativeArray 与 NativeObject 构造器、原型和方法缓存改用弱 TLS 加 heap 内在根；独立工作线程在退出前验证同 heap 身份、修改可见性、最终根释放与新 heap 隔离。原生 payload 的管理字段回边仍需显式 GC，其他模块 owning 根及完整类原型方法删除后的可达性仍待迁移。

WebGLClipping 与所需 Matrix3、Vector3、Plane 管理方法进入 CPU 主库，覆盖平面投影、材质缓存、阴影阶段、uniform 身份、getter、异常和重入。Array.shift 按长度快照、HasProperty/Get/Set/Delete 和最终 length 写入实现，保留 holes、继承索引及部分失败。Symbol/Proxy 等运行时边界、完整原生动态字段、完整 shader/material、光照、阴影、渲染目标和现代渲染仍未完成。Material 共享裁剪数组和实际 GPU 裁剪候选尚未合入，不计入本批主库验证。

Khronos validation layer 仍不可用；普通 GPU 输出 validation=0 仅为消息数。独立代码复核子任务被平台风险检测中止，未产生复核结论，也未计入上述测试证据。Linux/macOS 尚未验收。

审计仍为 1,251 模块：195 partial、746 missing、290 Vulkan pending、20 dependency pending；210 个模块存在 C++ 文件，其中 15 个属于渲染目录。文件存在与测试通过均不等于全量完成，没有模块按全量标准标记完成。项目外日志为 `implementation15-final-all-{debug,release}.log`、`implementation15-ctest-{debug,release}.log`、`implementation15-LastTest-{Debug,Release}.log` 和 `implementation15-port-audit.log`；冻结清单为 `implementation15-source-freeze.json`，README 更新前清单为 `implementation15-source-freeze-before-readme-docs.json`。

## 上一实施批次：uniform 协议与数组 concat，2026-10-13

固定基准仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev。717 个生产、测试、工具、示例与构建文件冻结后，Windows x64 Debug、Release 全目标构建成功，完整 CTest 各 **85/85** 通过；并发数 2，耗时分别 435.48 秒和 48.94 秒。测试后逐项核对文件哈希与文件集合，均未改变。

| 验证 | 每种配置的结果 |
| --- | --- |
| WebGLUniforms 单测 | 9 cases / 49 assertions |
| WebGLUniforms 实际固定上游差分 | 1,389 scenarios / 143,528 comparisons |
| Array.concat 实际 Node 内建差分 | 33 scenarios |
| CPU 主单测 | 591 cases / 204,153 assertions |
| Vulkan GPU 既有回归 | 664 assertions；RTX 3070 Laptop；validation=0 |
| 全部既有单测、差分及审计 | 通过；AST 错误 0 |

WebGLUniforms 进入实际主库，覆盖全部 35 种 uniform 枚举、结构/纯数组、共享 setter 与矩阵 scratch、缓存、纹理单元、阴影采样器排序、元数据、getter/异常/重入。C++ 入口在复制前验证线程归属，独立旧版外线程 object() 复现由 accepted/exit 2 变为 rejected/exit 0。默认纹理使用真实原生类，NativeObject 窄补丁补充子类型标志与 DepthTexture.compareFunction；借用深度访问器到普通纹理会抛 TypeError。该模块使用弱缓存与 heap 内在根，不新增 owning TLS JSValue。

concat 按长度快照、HasProperty/Get、自有属性创建与最终 length 写入实现；覆盖 holes、继承索引、getter 增删、长度变化、constructor 读取、异常、GC、重入和属性描述符。Uniforms 阴影排序动态调用该方法，没有绕开可替换的数组方法。Symbol.isConcatSpreadable/custom species、完整 iterator 与现有原生纹理字段类型边界仍未完成。Uniforms 的实际源非终止输入从 oracle 明确排除，未用人为循环上限替换生产语义。

上述记录的是 CPU uniform 调用协议；Vulkan uniform 资源、完整 shader/material、光照与裁剪未因此完成。Vulkan 顶点绑定、Clipping 数学适配与 NativeArray TLS 生命周期修复仍在项目外候选中，不计入本批主库通过结果。Vulkan 候选发现删除缓冲需区分当前与其他 VAO，按照 Khronos 规范修正资源持有并补 Vulkan 像素检查；实际 Edge 无头浏览器对照启动被自动审批以 `blocked by policy` 拒绝，浏览器结果未计入证据。Khronos validation layer 仍不可用，validation=0 是消息数，不是验证层验收。

清单仍为 1,251 模块：195 partial、746 missing、290 Vulkan pending、20 dependency pending；当前 209 个模块存在 C++ 文件，其中 14 个属于渲染目录。状态分类不是工作量完成率，没有模块按全量标准标记完成。项目外主库日志为 `implementation14-final-all-{debug,release}.log`、`implementation14-ctest-{debug,release}.log`、`implementation14-LastTest-{Debug,Release}.log`，冻结清单为 `implementation14-source-freeze.json`。新模块先行专项日志与候选原失败证据分别保留，没有放宽既有主库断言。

## 上一实施批次：资源生命周期、渲染统计与状态模块，2026-10-13

固定基准仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev；Windows x64、MSVC 19.51、Node 26.5.0 / V8 14.6。704 个生产、测试、工具与构建文件冻结后，Debug、Release 全目标构建成功，完整 CTest 各 82/82 通过；并发数 2，耗时分别 434.51 秒和 49.12 秒。测试结束核对文件哈希与文件集合均未改变。

| 验证 | 每种配置的结果 |
| --- | --- |
| CPU 主单测 | 591 cases / 204,153 assertions |
| 弱生命周期独立单测 / 实际 Node 差分 | 27 cases / 261 assertions；3,483 scenarios / 17,341 fields |
| 几何与对象单测 / 上游差分 | 24 cases / 303 assertions；650 scenarios / 29,107 comparisons |
| 光照、状态、数学协议单测 | 12 cases / 82 assertions |
| 光照与状态 / 数学协议差分 | 98 / 47,607；56 / 4,182 scenarios / comparisons |
| BindingStates 单测 / 上游差分 | 12 cases / 138 assertions；4,165 scenarios / 284,375 comparisons |
| 实例属性原生桥接 | 主单测新增 4 cases / 37 assertions；23 实际上游差分场景 |
| EventDispatcher 独立单测 / 上游差分 | 6 cases / 30 assertions；11 实际上游差分场景 |
| Vulkan GPU | 664 assertions；RTX 3070 Laptop；validation=0 |
| 全部既有单测、差分及审计 | 通过；AST 错误 0 |

VulkanRenderer 接入实际 WebGLGeometries/WebGLObjects 与 WebGLInfo。几何注册、帧更新、线框缓存、dispose 顺序和计数使用上游模块，派生解码不重复执行原始上传。Info 保留活对象、动态 reset/update、共享纹理逻辑计数和 dispose 回调期间当前绘制；派生缓存弱持原始上传 data。生命周期 facade 只退役派生资源，设备销毁前关闭逃逸闭包的原生访问。GPU 测试宿主显式推进任务边界和 GC，保留旧资源释放断言并新增当前任务的 WeakRef 保活检查；生产 render/prune 不结束任务或主动 GC。SkinnedMesh 不支持绘制的旧夹具补入空 Skeleton，因为原版对象更新在材质可见性检查前访问 skeleton。

WeakRef/FinalizationRegistry 已接入原生宿主任务循环。cleanup 是独立任务，每轮最多一个 registry，返回后执行微任务检查点；异常分别记录任务和检查点阶段。cleanup 内直接请求检查点不会提前清除当前任务的弱目标；待执行队列使用 list splice 恢复，析构恢复路径不分配内存。新增回归覆盖异常后继续、重入、注入时钟及普通管理图的最后 heap 根释放。

WebGLBindingStates 已进入主构建，保留缓存、属性启停、divisor、integer pointer、默认属性与释放协议。实际 Node 差分发现枚举时新增继承键被过早缓存，已改为初始候选键快照与逐键存活检查；新增 64 场景覆盖增删、遮蔽、属性标志和原型变化。19 条跨线程入口在复制管理值前拒绝访问。原生实例属性补入类型标志与活 meshPerAttribute；描述符元数据不再额外保留旧值，直接原生 A→B 后无管理读取也可回收 A。同行独立检查两配置各通过 8 场景 / 52 检查。直接 C++ 引用赋值仍绕过管理 readonly/frozen，完整子类原型和构造器表面仍待完成。

EventDispatcher 的规范类构造器支持 new/newTarget，模块根保留同 heap 修改并随最后应用根释放；runtimeObject 不读取可修改的 prototype.constructor。数学回归曾发现 Vector3.toArray 提前转换偏移键，已修复 RHS 读取与键转换顺序；既有原生对象差分恢复为 46 scenarios / 183 comparisons，保留原失败日志。没有删除或放宽既有断言。

上述 CPU 模块不证明完整 Vulkan 光照、阴影或 BindingStates 顶点输入已完成。交错提交、完整材质/后处理、现代渲染/nodes/TSL、原生动态字段全覆盖及 Linux/macOS 仍待实现或验收。显式 `--validation` 因缺少 `VK_LAYER_KHRONOS_validation` 失败；普通 GPU 输出的 validation=0 只表示消息数，不能作为验证层通过证据。下一批 uniforms 与 Vulkan 顶点绑定候选在项目外开发，未计入本批通过结果。

重新生成的清单仍为 1,251 模块：195 partial、746 missing、290 Vulkan pending、20 dependency pending；渲染目录即使已有 C++ 实现仍归为 Vulkan pending。因此状态计数不等于已有文件覆盖率：当前 208 个模块存在 C++ 文件，其中 13 个属于渲染目录；文件存在也不等于逻辑完成。没有模块按全量标准标记完成。

项目外完整构建日志为 `implementation13-final-all-{debug,release}.log`，完整回归为 `implementation13-ctest-{debug,release}.log` 和 `implementation13-LastTest-{Debug,Release}.log`；冻结清单为 `implementation13-source-freeze.json`，审计日志为 `implementation13-port-audit.log`。保留本批专项与原始失败日志，包括 `implementation13-core-regression-ctest-release.log`、`implementation13-core-regression-LastTest-release.log` 和显式验证层失败日志。

## 上一实施批次：统一属性上传状态与 Vulkan 字节命令，2026-10-12

固定基准仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev；Windows x64、MSVC 19.51、Node 26.5.0 / V8 14.6。冻结源码与测试后，Debug、Release 全目标构建成功，完整 CTest 各 70/70 通过；并发数 2，耗时分别 250.01 秒和 37.54 秒。首次全目标构建因 GPU 测试漏迁移一处 gpuType 比较而失败；改用管理值的 strictEquals 后，两种配置完整重建及回归通过，原始失败日志保留。

| 验证 | 每种配置的结果 |
| --- | --- |
| CPU 主单测 | 587 cases / 204,116 assertions |
| VulkanBufferCommands 独立单测 | 12 cases / 103 assertions |
| 原生 BufferAttribute 上传差分 | 59 scenarios / 9,720 comparisons；执行固定上游 |
| 字节命令差分 | 3,402 个规范字节场景及 2 个固定上游控制流场景 / 132,720 comparisons |
| Vulkan GPU | 615 assertions；RTX 3070 Laptop；validation=0 |
| 既有 WebGLAttributes 差分 | 778 scenarios / 26,841 comparisons |
| 全部既有单测、差分及审计 | 通过；AST 错误 0 |

普通 BufferAttribute 的 usage、gpuType、version、needsUpdate、updateRanges 和上传回调改为同一管理对象中的活字段。原生 handle 与共享 Storage 分离；包装对象只弱引用原生 handle，可在应用释放 handle 后按原类型重建，并保持包装身份、Storage 和属性 ID。新增测试覆盖默认回调、描述符、Typed/Float16/Instanced 重建、GC 和上传控制流。普通属性不提前拥有 half 标志。

VulkanRenderer 使用 WebGLAttributes 的上层算法，通过 VulkanBufferCommands 执行实际 VkBuffer 上传。命令使用真实 TypedArray 的原生视图边界，保留 WebIDL 转换、错误标记和转换重入；无效 GL 范围记录错误并继续上层流程，转换异常仍抛出。每次有效写立即保留，后续异常不回滚先前写。GPU 回归覆盖非零视图和哨兵、首次回调改变数组/版本/half 标志、无效范围继续、部分失败、方法替换、handle 重建及 dispose 重入，并比较实际像素。

原始上传缓冲在设备销毁前统一 shutdown；派生 float/uint32 绘制缓冲按写入 revision 转换，数据来自 Vulkan memory。仍有额外上传缓冲、CPU 读回及转换成本，完整原生格式绑定尚待实现。独立真实 GPU 资源 probe 已确认首次上传 3、未更新版本仍为 3、geometry.dispose 后为 0、重新上传恢复 3；释放原生 handle 后弱引用立即失效。释放管理包装并 GC 后、下一次 render/pruneResources 之前，原生派生缓存仍强持有 data，使原始上传资源暂留；此生命周期边界尚待对齐。上传回调删除当前缓存时，Vulkan 仍显式报错；上游缺失顶点缓存的跳过绑定行为待接入。原生 Float16Array、GLBufferAttribute 原生资源导入、完整交错绘制和全类动态字段/事件适配仍未完成。

字节命令的 3,402 个规范场景使用 Node BigInt oracle；独立命令单测使用内存 Storage，两者不代表实际浏览器 WebGL。真实 GPU 证据来自 VulkanRendererTests。Khronos 验证层不可用，Linux/macOS、完整材质/光照/阴影/后处理及现代渲染/nodes/TSL 尚未验收。

清单仍为 1,251 模块：195 partial、746 missing、290 Vulkan pending、20 dependency pending；没有模块按全量标准标记完成。项目外日志为 `implementation12-final-all-{debug,release}.log`、`implementation12-ctest-{debug,release}.log` 与 `implementation12-LastTest-{Debug,Release}.log`；直接 GPU 复核另存 `implementation12-gpu-{debug,release}.log`。原始构建失败日志为 `implementation12-build-all-{debug,release}.log`。最终测试期间生产源码与测试未再修改。

## 上一实施批次：弱键缓存、属性上传逻辑与渲染列表，2026-10-12

固定基准 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev；Windows x64、MSVC 19.51、Node 26.5.0 / V8 14.6。最终源码与测试冻结后，Debug、Release 全目标构建成功，完整 CTest 均为 67/67 通过。并发数为 2，耗时分别为 320.78 秒和 38.39 秒。下列计数在两种配置中一致。

| 验证 | 每种配置的结果 |
| --- | --- |
| CPU 主单测 | 580 cases / 204,043 assertions |
| 独立 WeakMap / Properties / 模块根单测 | 23 cases / 413 assertions |
| 独立 GLBufferAttribute 单测 | 9 cases / 126 assertions |
| JSWeakValue / 原生析构重入 / addons | 分别 11/483、5/75、15/185 cases/assertions |
| Vulkan GPU | 592 assertions；validation=0 |
| 原生 WeakMap 差分 | 124 Node scenarios / 1,139 comparisons |
| Array.sort / unshift 差分 | 127 Node scenarios / 87,469 comparisons |
| GLBufferAttribute 差分 | 514 scenarios / 7,102 comparisons |
| WebGLProperties 差分 | 413 scenarios / 5,783 comparisons |
| WebGLAttributes 差分 | 778 scenarios / 26,841 comparisons |
| WebGLRenderLists 差分 | 223 scenarios / 43,704 comparisons |
| WebGLInfo 差分 | 1,261 scenarios / 70,560 comparisons |
| 两种 BufferRenderer 差分 | 1,354 scenarios / 32,783 comparisons |
| 既有差分与审计 | 全部通过；AST 错误 0 |

WeakMap 使用 heap 内条件图边，只有 map 与 key 均可达才标记 value；按 key ID 唤醒的工作队列覆盖长链、多个 map 和 native 所有权。弱表延迟到首次 set 分配，原生析构后的完整重新标记完成后才剪除失效键。独立只读审查另以随机图和全扫描 oracle 验证固定点，Debug/Release 各 8 场景 / 14,388 检查通过。Symbol 键、iterator 初始化和完整 WeakMap 内建库仍未实现。

GLBufferAttribute 保留 opaque buffer 身份和动态字段。WebGLAttributes 使用该弱表保留交错 data 身份、版本比较、上传类型/大小、范围排序合并、回调和 remove 顺序；WebGLRenderLists 保留池化对象、三个分类数组、默认/自定义排序、回调重入和嵌套深度缓存。Array.sort/unshift 的原型继承索引、holes、UTF-16 比较、部分失败及比较器修改另经只读审查，额外 756 个实际 Node 场景在两配置中一致。

真实上游检查发现普通闭包函数应可构造，已修正 Info、两个 BufferRenderer、Properties、Attributes、RenderLists；类方法和箭头比较器仍不可构造。差分包含 name/length/prototype 描述符、new/newTarget、构造返回值、异常和闭包状态，保留全部原有算法场景。

另一处修正是模块函数或构造器只有弱缓存时会在同 heap 的 GC 后丢失用户修改。retainForHeapLifetime 通过 heap 内标记根保留 WeakMap、GLBufferAttribute 构造器及默认排序函数，本身不增加 heap 的共享所有权。独立目标验证普通管理图的同 heap 状态保留、最后应用根释放及新 heap 初始化；GC 与 native finalizer 重入另经 Debug/Release 各 7 场景 / 22 检查。已确认 native payload 中 owning JSValue 仍可能形成 heap 强环，完整 native 图关闭策略待实现；未以普通管理图测试掩盖此边界。

上述 webgl 模块本批完成的是 C++ CPU 调用逻辑，尚未接入 VulkanRenderer 的统一属性缓存、排序与命令提交。GLBufferAttribute 的 Vulkan 原生 buffer 导入、完整交错绘制、原生 Float16Array、Symbol.hasInstance、完整材质/光照/阴影/后处理、现代渲染与 nodes/TSL 仍待实现。GPU 断言数与上一批相同；未启用 Khronos 验证层，Linux/macOS 未验收。

当前清单为 1,251 模块：195 partial、746 missing、290 Vulkan pending、20 dependency pending；没有模块标记为全量完成。项目外最终构建日志为 `implementation11-final-all-{debug,release}.log`，完整回归为 `implementation11-ctest-{debug,release}.log`，快照为 `implementation11-LastTest-{Debug,Release}.log`。测试期间生产源码未再修改。

## 上一实施批次：弱身份、原生调度、绘制辅助与首批 addons，2026-10-12

固定基准仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev。Windows x64、MSVC 19.51；冻结生产源码和测试拆分后，两种配置全目标均重新构建成功，分别完整通过 59/59 CTest。最终回归并发数为 2，Debug 耗时 286.40 秒，Release 34.84 秒。下表计数在两种配置中一致。

| 验证 | 结果 | 本批覆盖 |
| --- | --- | --- |
| CPU 主单测 | 559 cases / 203,760 assertions | 新增绘制辅助和原生调度，以及全部既有回归 |
| 独立原生析构重入 | 5 cases / 75 assertions | 取消、注销、关闭期间释放最后根及析构回调重入 |
| JSWeakValue | 11 cases / 483 assertions | 弱根、heap/线程/记录身份、失效和原生交叉引用生命周期 |
| Addons 单测 | 15 cases / 185 assertions | VertexNormalsHelper、VertexTangentsHelper 与包装/原生所有权扩展 |
| Vulkan GPU | 592 assertions；validation=0 | 同字节数 TypedArray 替换、原始字节及范围上传、缓存类型和属性回调重入 |
| WebGLInfo 差分 | 1,237 scenarios / 69,408 comparisons | 字面量属性描述符、动态常量/转换、捕获 render 身份和 reset 顺序 |
| 两种 BufferRenderer 差分 | 1,252 scenarios / 26,900 comparisons | 接收者、模式/索引缓存、多次绘制、异常和重入顺序 |
| Vertex helpers 差分 | 120 scenarios / 10,220 comparisons | 固定容量、变换、交错/Float16/normalized、clone/dispose 和转换重入 |
| 原生调度顺序差分 | 4 Node scenarios | 正常零延迟 timer、Promise 和 microtask 顺序 |
| 全部既有差分及审计 | 通过；AST 错误 0 | 未删除或缩减既有几何、动画、运行时与 GPU 夹具 |

NativeEventLoop 单测合计仍为 20 cases / 1,083 assertions：主进程内 15 / 1,008，独立析构进程内 5 / 75。首次两配置完整 58 项均为 57/58，通过项包含 GPU 和全部差分；主单测中的五个新增析构用例失败，共八条失败断言。已实证 MSVC 在新 worker 初始化已链接模块的动态 TLS，UniformsLib 的全局 JSValue 保留 heap，因此单纯换线程无法创造最后根释放条件。五项移入仅引用原生运行时的独立目标，仍链接当前完整核心静态库；不放宽原断言，也不用显式 GC 替换被测析构时序。另以预热 Promise、UniformsLib 和 WebGLInfo 的完整库独立验证常规 15 项。

原生调度修复取消/注销时先清调度数据、再摘除和释放根；关闭先拒绝所属线程 API 重入，再逐个释放根。独立微任务检查点执行期间禁止原生 pump/wait，等待通过 wake revision 保留注入时钟唤醒，避免通知丢失。JSWeakValue 不保留 heap 或 GC root，访问前验证单调线程身份和不复用的记录 ID；它不提供完整 WeakRef 或 WeakMap 语义。

Vulkan 属性上传保留初次缓存的组件类型和字节宽度，后续同字节数 TypedArray 替换按原始字节处理；部分上传分别换算源/目标偏移。属性更新先快照名称，再逐个重读当前字段，覆盖上传回调替换、删除、追加及显式 null。新增二十条 GPU 断言；既有资源及像素回归一并通过。

两个 addons 通过独立 `threecpp::addons` 库和显式头文件使用；差分中有符号零精确比较，有限浮点阈值为 1e-12。NativeObjectExtension 将实际 owning slot 和 JSValue root 接入核心 GC，保持 Object3D ABI；仅 parent 原生拥有 helper 时仍保留源包装字段，不可达 JS/原生交叉环可回收。核心不引用 addons 类或构造器；独立不链接 addons 对象文件的核心程序已链接并运行通过。任意 object 类型、Normals flag 任意 JS 值、字段删除/描述符替换及完整动态方法仍待补齐。

三个 webgl 辅助模块已按上游实现 CPU 调用逻辑，尚未替代 VulkanRenderer 的完整统计与命令路径。线/点/Sprite 的 GPU 绘制、完整纹理/材质/光照/阴影/后处理，以及现代渲染、nodes/TSL 仍待实现。NativeEventLoop 的入口检查点属于原生宿主策略，Node 差分不能证明完整 DOM 调度；自动驱动、网络 I/O 和平台输入/音频仍待实现。Khronos 验证层、Linux/macOS 和完整渲染图像对比尚未验收。

当前审计为 1,251 模块：194 partial、747 missing、290 Vulkan pending、20 dependency pending；AST 错误 0。没有模块标记全量完成。构建和日志位于项目外：最终构建为 `implementation10-isolation-final-all-{debug,release}.log`，最终回归为 `implementation10-isolation-ctest-snapshot-{debug,release}.log` 和 `implementation10-isolation-LastTest-Snapshot-{Debug,Release}.log`；保留首次失败的 `implementation10-ctest-snapshot-*` 与对应 LastTest 日志。

## 上一实施批次：辅助对象、相机、加载器与原生异步基础，2026-10-12

新增 13 个 helpers、7 个核心/相机模块和 7 个加载模块。Loader.loadAsync 接入原生 Promise 与显式微任务队列。新容器 ABI 全量重编完成；Release 最终完整 52/52 CTest 通过。Debug 最终完整运行 51/52，唯一失败为新增 WebGLInfo 文件使审计清单过期；重新生成清单后，该审计专项 1/1 通过。全部 52 项已分别通过，不将 Debug 结果表述为一次完整 52/52。

首轮两配置均为 51/52；primitive-geometries 差分发现 BufferGeometry.toJSON 提前执行 stringify，丢失 -0、NaN/Infinity。修复 Geometry 和 detached IBA 的结构快照，groups 保留上游独立 stringify 规则；新增 125 条数值/位模式断言、14 条快照/stringify 区别断言，并重新编译所有受影响目标。Release 该差分最终通过 121 cases / 1,556,574 comparisons，耗时 21.00 秒。首轮 Debug 大型用例如实记录 255.39 秒和失败，未截断或删除夹具；完整回归日志分别保留首轮与修复后结果。

两配置最终 CPU 均为 520 cases / 202,259 assertions；GPU 均为 572 assertions，RTX 3070 Laptop，validation=0。Release 完整结果来自 `implementation9-ctest-snapshot-release.log` 和 `implementation9-LastTest-Snapshot-Release.log`；Debug 为 `implementation9-ctest-snapshot-debug.log`、`implementation9-LastTest-Snapshot-Debug.log` 和 `implementation9-audit-final-debug.log`。Debug primitive-geometries 最终通过 121 cases / 1,556,574 comparisons，耗时 251.85 秒。Khronos 验证层、Linux/macOS 和完整渲染图像对比仍未验收。

原生 Promise 的 34 个同步执行器、thenable、链式反应、catch/finally、循环拒绝、微任务顺序、newTarget 原型回退与原型修改场景已与 Node v26.5.0 直接差分通过。Promise/OrderedMap 独立 Debug 单测共 6 cases / 65,582 assertions 通过。仍缺少 Promise 聚合方法、Symbol/species、宿主未处理拒绝报告与自动事件循环。

OrderedMap 改为自有稳定双向节点、哈希查找与数值键有序索引，修复大型几何数组转入 JSValue 时的线性查找，以及 MSVC Debug 持久 list iterator 导致的平方级销毁/删除；保留数值键顺序、引用及双向迭代器稳定性、copy/move/swap 与删除/重插入行为。32,768 键用例从 15.757 秒降至 0.201 秒；原始大型几何差分已在两配置重新通过。只读审查另执行 30,000 次随机操作、30 个复制异常点并发现 move 的错误 noexcept，已取消移动构造的该保证，移动赋值改为 clear/swap。

新增模块的独立证据：Helpers 为 107 scenarios / 35,438 comparisons 与 10 cases / 50 assertions；Core/Camera 为 108 scenarios / 17,786 comparisons 与 16 cases / 182 assertions；Loader foundation 为 14,904 scenarios / 15,324 comparisons，parser/loadAsync 为 103 scenarios / 4,350 comparisons，loader 单测为 10 cases / 65 assertions。Unicode 官方 NormalizationTest 另通过 100,170 个 NFC 比较。上述模块在最终容器 ABI 后的两配置完整运行中再次通过。

当前审计为 1,251 模块：192 partial、749 missing、290 Vulkan pending、20 dependency pending；AST 错误 0。全部模块仍未标记全量完成。构建与日志保存在项目外，使用 `implementation9-*` 前缀。

## 上一实施批次：交错属性、基础对象与 Vulkan 实例化，2026-10-12（回归未全过）

新增 VertexAttribute 协议、InterleavedBufferAttribute、Line/LineLoop/LineSegments/Points/Sprite 与 LOD；CPU 几何、包围体、拾取和原生所有权路径已接入。Vulkan 增加实际实例矩阵/颜色/morph 绘制、资源及绑定缓存、回调重入时的资源保留和 LOD 自动选择。线/点/Sprite 仅接入渲染列表筛选，实际 GPU 绘制仍明确拒绝。

独立验证已通过：InterleavedBufferAttribute 46 场景 / 7,075 次差分；基础对象 552 场景 / 15,030 次差分；LOD 176 场景 / 2,948 次差分。新增矩阵借用回调、返回/异常后快照和 GC 单测通过。上游实例化 oracle 执行实际 WebGL 模块，覆盖 8 个绑定、6 个生命周期、14 个数量及 2 个动态转换场景。

冻结源码后 Debug 全目标构建成功。CTest 46/47 通过：CPU 为 472 cases / 136,210 assertions，GPU 为 572 assertions；primitive-geometries 差分暴露大型数组序列化性能回退，持续运行超过 400 秒后主动终止该进程，CTest 如实记录失败。Release 构建也在发现问题后主动终止，未完成验收。性能修复及新模块在下一批重新完整验证。Khronos 验证层不可用，validation=0；Linux/macOS 尚未验收。

本批审计为 1,251 模块：165 partial、776 missing、290 Vulkan pending、20 dependency pending；AST 错误 0。全部模块仍未标记全量完成。构建和日志位于项目外，使用 `implementation8-*` 前缀。

## 上一完整验收批次：灯光、材质、骨骼与共享资源，2026-10-12

基准仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev。Windows x64、MSVC 19.51；冻结源码后 Debug 与 Release 全目标均构建成功，分别完整通过 43/43 CTest。下表计数在两种配置中一致。

| 验证 | 结果 | 本批覆盖 |
| --- | --- | --- |
| CPU 单元测试 | 450 cases / 135,881 assertions | 新增灯光、材质、蒙皮/实例化、构造、uniform、交错缓冲与原生所有权回归 |
| Vulkan GPU | 464 assertions；validation=0 | 既有像素/资源回归，以及可见实例化和蒙皮对象的显式拒绝路径 |
| Lights 差分 | 235 scenarios / 36,563 comparisons | 默认值、copy/clone、阴影资源、更新顺序、dispose 与球谐系数 |
| Material 差分 | 226 scenarios / 105,451 exact comparisons | 18 类传统材质的字段、参数、版本、克隆、uniform 与序列化 |
| Skinning / Instancing 差分 | 79 scenarios / 85,189 comparisons | 骨骼矩阵、pose、骨骼纹理、CPU 蒙皮、实例属性、包围体、拾取及真实动画绑定 |
| RenderTarget 差分 | 62 scenarios / 8,577 exact comparisons | MRT、共享源/图片、深度所有权、resize/dispose、clone 回调替换数组 |
| Uniforms 差分 | 122 scenarios / 1,993 exact comparisons | Uniform/UniformsGroup、Array.map、UniformsUtils 克隆/合并/颜色空间 |
| UniformsLib 差分与生成检查 | 16 groups / 84 uniforms | 默认值、键顺序、194 个对象的身份关系、克隆别名、修改隔离与回收 |
| Construct 差分 | 217 scenarios / 4,108 comparisons | 类/函数构造器、newTarget、原型、描述符、返回值、异常、捕获与 GC |
| InterleavedBuffer 差分 | 43 scenarios / 4,665 comparisons | 普通/实例交错缓冲、九类 TypedArray、共享视图、重叠修改、原始 NaN、元数据与回调 |
| 全部既有差分与审计 | 通过；审计 5 项；AST 错误 0 | 1,251 模块：158 partial、783 missing、290 Vulkan pending、20 dependency pending |

传统材质及灯光已补入 CPU 对象行为，ShaderMaterial 复用按上游目录导出的 UniformsUtils；UniformsLib 由固定源码 AST 生成独立默认对象。Uniform/UniformsGroup 与 InterleavedBuffer 使用受管理的活对象图。JSValue 的原生 construct 实现构造调用语义，不执行 JavaScript 源码；现有全部类的构造器仍需逐项迁移，Symbol/species、完整装箱及其他动态边界仍待完成。

NativeArray 统一 TypedArray View 和 ArrayBuffer 的包装身份，并将属性数组、九类纹理数据、骨骼矩阵/纹理、轨道、切线、插值器与 PropertyMixer 的真实所有权槽纳入图。单测验证仅原生 owner 存活时保留包装扩展属性，外部 ArrayBuffer 保持共享存储，释放最后外部引用后回收数组回指环，以及字段替换后旧存储回收。Scene.fog、Skeleton.boneMatrices 等缺失的所有权/包装追踪也已补齐；未登记类型和纯 C++ 强引用环仍有原有边界。

合并构建修正 Fog/FogExp2 字符串字面量重载歧义；Frustum/Box3 补齐对象自身包围体优先级、回调修改几何后的生命周期和空包围体异常。RenderTarget.copy 保留 clone 回调前的赋值目标数组，随后按上游重新读取当前 textures。早期并行编辑产生的过期目标文件经冻结源码并重编处理，最终两种配置的结果均来自冻结后的完整运行，未放宽断言。

Vulkan 仍未实现新增灯光、完整材质、渲染目标、实例化、蒙皮或 UBO 的 GPU 路径。实例化/蒙皮在可见性、层、视锥和材质过滤后，对实际提交项明确报错；新增 31 条 GPU 断言验证该边界。GPU 为 RTX 3070 Laptop，Khronos 验证层不可用，validation=0。Linux/macOS 和完整 WebGL/WebGPU 图像差分未验收。全部模块仍未标记全量完成。

构建和日志位于项目外，增量链接关闭。最终 Debug 日志为 `implementation7-frozen-debug.log`、`implementation7-ctest-debug.log` 和 `implementation7-LastTest-Debug.log`；Release 为 `implementation7-all-release.log`、`implementation7-ctest-release.log` 和 `implementation7-LastTest-Release.log`。

## 上一实施批次：动画播放与原生生命周期，2026-10-12

基准仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev。Windows x64、MSVC 19.51；Debug 与 Release 全目标均构建成功，各 34 项 CTest 最终通过。Debug 完整运行 34/34；Release 首轮 33/34，修正下述旧生命周期测试后重编并复测 CPU 通过，其余已通过项未重复执行。

| 验证 | 两种配置的结果 | 本批覆盖 |
| --- | --- | --- |
| CPU 单元测试 | 397 cases / 135,313 assertions | 动画播放、运行时分发、原生所有权及全部既有回归 |
| Vulkan GPU | 433 assertions；validation=0 | 保留上一批像素与资源生命周期回归 |
| AnimationAction 差分 | 533 scenarios / 171,592 exact comparisons | 播放、循环、倒放、fade/warp、权重、事件与边界 |
| AnimationMixer 差分 | 165 scenarios / 105,928 exact comparisons | 原生对象、共享绑定、多根、重入、缓存与基础值 for-in |
| Mixer 内部缓存差分 | 118 scenarios / 226,398 exact comparisons | 活动/空闲交换、计数、更新顺序、动态方法与访问器 |
| AnimationObjectGroup 差分 | 88 scenarios / 210,267 comparisons | 添加/移除/取消缓存、共享绑定、统计与身份 |
| AnimationRuntime 差分 | 15 scenarios | 活字段、原型、共享数组、插值方法覆写及回调内 GC；Node 使用 --expose-gc |
| Runtime core 差分 | 547 scenarios / 16,146 comparisons | Array 基础方法、访问器、部分修改、Function.call、EventDispatcher |
| 其余差分与审计 | 全部通过；审计 5 项；AST 错误 0 | 1,251 模块中 115 partial、826 missing、290 Vulkan pending、20 dependency pending |

AnimationAction、AnimationMixer、AnimationObjectGroup 使用受管理的权威对象图；AnimationRuntime 将原生轨道、片段、插值器和绑定接入该图。实际场景测试覆盖位置、旋转、颜色、材质、morph、布尔/字符串轨道、子节点、共享绑定及回调重入。固定上游自身的 Group uncacheClip、部分 uncacheRoot 后重用旧 action 异常按原行为保留。

原生 evaluate 内部动态读取 interpolate_、copySampleValue_、intervalChanged_，Cubic 同样读取 getSettings_，同时保留默认 C++ virtual 派发。新增差分覆盖运行时替换方法、访问器抛错、部分缓存修改及回调触发回收；既有 50 个插值器场景、2,208 个比较仍通过。

GC 按 shared_ptr 控制块登记原生字段与真实所有权槽，保留外部原生 owner 对应包装的身份和动态字段，回收 JS 与原生对象交叉形成的不可达环。分阶段析构允许析构函数读取和保存普通 JS 字段，重新标记后清除记录。纯 C++ 强引用环仍需显式打断；不透明 std::function 捕获不能自动追踪，未登记字段、自动 GC 调度和最终性能仍待完成。

合并回归发现旧 NativeObject 测试在仍持有 oldMaterial shared_ptr 时要求包装被回收，与新增外部所有权规则冲突。测试改为先验证 extra 字段保留，再释放最后一个外部 owner，验证 weak_ptr 失效和包装缓存清除；未通过放宽生产逻辑处理失败。早期硬编码内建对象数量的测试也改为记录当前 realm 基线，显式回收后比较。

两种配置均运行 `animation_keyframes` 示例：四次 0.25 秒更新得到 x=0.5、1、1.5、2，stop 后恢复 x=0。构建及完整日志位于项目外，增量链接保持关闭。

CMake 新增浮点 std::from_chars/to_chars 编译检查，MSVC 通过。本机 MinGW GCC 11.2 的部分动画翻译单元可编译，但其标准库缺少浮点 from_chars，完整库无法通过；独立配置已验证明确报错。没有声称通过 MinGW、Linux 或 macOS 验收。

GPU 为 RTX 3070 Laptop，Khronos 验证层仍不可用，validation=0。新增模块仍未标记完整完成；动态构造、完整装箱与 species、原生字段描述符/容器身份限制，以及完整传统/现代渲染、官方扩展和三平台验收继续见 PORTING.md。

## 上一实施批次：属性绑定、原生对象与排序，2026-10-12

基准仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev。Windows x64、MSVC 19.51。冻结后的 Debug 与 Release 全目标均构建成功，分别通过全部 28 项 CTest。本节各项计数在两种配置中一致。

| 验证 | 结果 | 本批覆盖 |
| --- | --- | --- |
| CPU 单元测试 | 352 cases / 135,017 assertions | 新增宿主运行时、原生对象、属性绑定、排序及既有回归 |
| Vulkan GPU | 433 assertions；validation=0 | 手工 mipmap、多级旧资源保留、版本/共享 source、分组和 NaN 排序、范围合并身份、morph 缺失与零 draw |
| PropertyBinding 差分 | 532 scenarios / 17,166 comparisons | 路径/节点查找、四类读写、版本标记、Composite、默认派发表、属性与转换回调顺序 |
| NativeObject 差分 | 46 scenarios / 183 comparisons | 实际场景/数学/材质/纹理绑定、数组身份、描述符/只读长度、Euler 与遍历重入 |
| V8 排序差分 | 1,272 cases / 1,738,420 comparator calls | 最终身份及比较调用逐项精确相同；NaN、非传递/状态比较器、异常和回调追加元素 |
| Animation 差分 | 642 scenarios / 125,839 comparisons | 新增长 NaN 时间数组、getter/valueOf 顺序及修改原数组；排序/trace 使用精确比较 |
| earcut 差分 | 728 cases / 111,741 exact triangle indices | 原 NaN 多洞失败复现及 100 个新增多 NaN 孔洞用例 |
| Path/Shape 差分 | 9,472 values/identities | 新增 NaN/Infinity 面积排序、空子路径/空点 TypeError |
| Raycast 差分 | 4,350 values | 非有限距离排序、共享数组替换/删除/缩短、morph 缺失/空位/扩展与 clone/JSON |
| WebGL 调用 oracle | 16 mipmap traces；8 次属性上传 | 实际执行固定 WebGLTextures/WebGLAttributes 源码，以记录调用的 GL 对象检查分支、时序及参数；不是完整 GPU 图像对比 |
| 其余差分与审计 | 全部通过；AST 错误 0 | 保留上一批全部回归；1,251 模块中 112 partial、829 missing、290 Vulkan pending、20 dependency pending |

共享宿主对象增加弱身份缓存、内部图边与原生字段追踪。独立单测覆盖回调重置调用者后继续属性访问、GC 保留子包装动态字段、替换字段释放旧包装，以及原生析构期间分配/嵌套回收。引用图的完整跨原生 owner 循环回收、仅原生对象存活时的包装属性持久化仍未完成。

V8 TimSort 是原生 C++ 算法适配，未嵌入 V8 或 JS 引擎。固定 Node v26.5.0 / V8 14.6.202.34-node.24；源 SHA-256 和 V8/Python 完整许可证保留在 upstream.json、src/core/ArraySort.LICENSE。原 earcut NaN 失败已修复；历史批次中的失败记录保留为当时证据。

首轮合并测试曾在新增 morphMissing 脚本与旧探针二进制之间出现字段不匹配。冻结全部源码并重编后，正式 Debug 与 Release 分别 28 项全过；早期失败日志另行保留。全部构建产物和日志位于项目外，增量链接保持关闭。

GPU 为 RTX 3070 Laptop。VK_LAYER_KHRONOS_validation 仍不可用，validation=0；没有声称通过验证层。Vulkan 缩短 morph 权重数组所需的旧 uniform 尾部状态仍未实现，非零绘制明确拒绝；零绘制保留上传、回调和统计。Linux/macOS、完整 WebGL/WebGPU 图像对比、其余材质/节点/扩展与全部动态 API 继续待验收。

## 上一实施批次：纹理、几何体与动画，2026-10-11

基准仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev。Windows x64、MSVC 19.51；Debug 与 Release 全目标均构建成功，分别通过全部 23 项 CTest。下表两种配置结果一致。构建产物与完整日志保存在项目外。

| 验证 | 两种配置的结果 | 本批覆盖 |
| --- | --- | --- |
| CPU 单元测试 | 325 cases / 134,617 assertions | 纹理、关键帧/片段/混合、几何体及全部既有回归 |
| Vulkan GPU | 351 assertions；validation=0 | 原有 229 项、纹理 99 项、属性上传 17 项、分组/drawRange 6 项；真实像素读回 |
| 基本几何差分 | 121 cases / 1,556,574 comparisons | Box/Plane 与九种新增基本几何；分段、索引/法线/UV、参数和 JSON |
| 高级几何差分 | 103,833 values/identities | 多面体、Shape、Tube、Edges、Wireframe；孔洞、Frenet、克隆与 JSON |
| Extrude 差分 | 47,201 values/identities | 倒角、孔洞、挤出路径、自定义 UV；数组缩短后的小数分组、Frenet 虚调用、getter/转换/描述符次序 |
| Texture 差分 | 42 scenarios / 3,773 comparisons | 源/图片/数组身份、版本、复制、UV、材质/场景资源缓存及完整输出键序；材质纹理回调后读取后续字段 |
| Animation 差分 | 418 scenarios / 20,331 comparisons | 轨道、片段、切线、裁剪/优化、数组类型、回调重入与生命周期 |
| PropertyMixer 差分 | 338 scenarios / 119,120 comparisons | 累积/加法/恢复、严格变化检测及回调身份；包含 24,040 个 sin/acos 位级结果 |
| Storage 差分 | 35 scenarios | 原有存储/数值/重入，严格 true 更新、double 版本、更新范围/回调身份、group/drawRange 数值 |
| 既有差分与审计 | 全部通过；审计 5 项；AST 错误 0 | 数学、查询、核心、曲线、路径、插值器、半精度、earcut 与运行时回归 |

Vulkan 纹理支持 2D DataTexture 的 RGBA/RG/Red × UnsignedByte/Float/HalfFloat，map/alphaMap、UV 通道/矩阵、wrap/过滤/flipY/sRGB/预乘、自动 mipmap，以及 Source 共享、更新范围、回调与 dispose。已修复同 draw 共享 source 的两个采样器读取不同上传版本、回调修改材质 uniform 过早生效等差异。属性上传还覆盖 byte offset 与 element offset 的独立转换、count=0、负字节偏移、空回调错误和默认回调共享身份。

PropertyMixer 的严格变化比较暴露了平台 libm sin 舍入造成的额外 setValue 回调。采用固定 Node/V8 的原生 fdlibm sin/acos 后，保持严格比较与回调次数；源哈希和许可证见 upstream.json、src/math/JSNumberMath.cpp。没有嵌入 JavaScript 引擎。

Debug 增量链接曾出现 MSVC LNK1163；使用 `/p:LinkIncremental=false` 后全目标构建和测试通过。未通过修改测试条件规避该错误。

移植清单现为 1,251 模块：111 partial-unverified、830 missing、290 vulkan-port-pending、20 dependency-unverified。本批模块仍不标记全量完成。NaN 不一致排序、资源 JSON 活对象图、具体动画绑定/播放、其他材质/纹理格式、完整传统/现代渲染与官方扩展继续跟踪于 PORTING.md。

GPU 为 RTX 3070 Laptop；显式运行 --validation 确认本机缺少 VK_LAYER_KHRONOS_validation，validation=0。Linux/macOS 与完整 WebGL/WebGPU 图像差分仍未验收。

## 上一实施批次：路径、插值器与半精度，2026-10-11

基准仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev。Windows x64、MSVC 19.51；Debug 与 Release 全目标均构建成功，分别通过全部 17 项 CTest。下表两种配置结果一致。构建产物与完整日志保存在项目外。

| 验证 | 两种配置的结果 | 本批覆盖 |
| --- | --- | --- |
| CPU 单元测试 | 257 cases / 132,362 assertions | 曲线、路径/形状、插值器、半精度及全部已有回归；其中半精度含逐编码穷举，断言数不代表模块覆盖率 |
| Vulkan GPU | 229 assertions；validation=0 | 半精度顶点/颜色与缓存更新；浮点逻辑计数；尾部 wireframe 索引补零与 Uint16/32 转换；仅检查实际 fetch、drawRange 外 NaN/坏索引和合法范围恢复 |
| 新曲线差分 | 1,351 queries / 7,395 comparisons | Ellipse/Arc/Spline/CatmullRom、公共插值函数、共享点集合、缓存/复制/JSON、非法类型的历史系数 |
| Path/Shape 差分 | 3,996 values/identities | 2D/3D、闭合点身份、基类默认采样、虚调用、hole/fill-rule、三角化；getter/clone/toJSON 回调替换容器时的读取顺序与生命周期 |
| Interpolant 差分 | 50 scenarios / 2,208 comparisons | 五种插值、缓存搜索、结果类型/身份与共享视图；延迟和重复 ToNumber、Cubic stride/Wrap 字符串加法、settings 虚调用和重入 |
| DataUtils/Float16 差分 | 24 scenarios / 257,333 comparisons | 全部 65,536 个 half 解码、190,464 个有限边界编码输入；NaN payload、raw/component 语义、normalized、虚方法、变换、ArrayBuffer 共享构造与独立视图 |
| earcut 差分 | 627 cases / 74,685 exact triangle indices | 孔洞、退化、自交、hash 路径、deviation/flatten；有效用例索引顺序逐项相同 |
| Storage 差分 | 28 scenarios | 原有共享存储/转换；浮点 itemSize/count/index、尾部法线、fractional toNonIndexed、getter 顺序、count/矩阵回调与变换重入 |
| 既有 Runtime/Curve 与五组差分 | 全部通过 | Runtime 22 traces / 674；Extended Runtime 7 scenarios / 15,345 conversions；原六条曲线 1,387；几何/核心/辅助/拾取/查询回归 |
| 移植审计 | 5 项自验通过；AST 解析错误 0 | 1,251 模块；68 partial-unverified、873 missing、290 vulkan-port-pending、20 dependency-unverified；未自动认定任何模块完整 |

独立交叉审查发现的插值器转换顺序、路径默认值/虚派发/容器重入、Vulkan 尾部顶点/线框/统计差异均已加入回归并修复。存储差分直接执行固定上游；整数、原始位、回调 trace 与身份关系按脚本精确比较，有限非整数按各脚本明确的容差比较。

仍有明确未通过边界：`earcut-nan-boundary.mjs` 的多个 NaN-x 孔洞使上游排序比较器不一致，Node v26.5.0 / V8 14.6.202.34-node.24 与 C++ 排序输出不同。该独立诊断已实际运行并返回 1（首差索引位置 24：C++ 15、JS 27），未注册为通过的 CTest，也未视为修复。其他动态参数和静态适配限制见 PORTING.md。

GPU 为 RTX 3070 Laptop 实际像素测试；validation=0 表示未启用 Khronos 验证层。Linux/macOS、完整 WebGL/WebGPU 图像差分与全部 API 仍未验收。本批通过不改变任何模块的 verifiedComplete=false。

## 上一实施批次：运行时、TypedArray 与曲线，2026-10-11

固定基准仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev。Windows x64、MSVC 19.51；Debug 与 Release 全目标成功构建，分别通过全部 12 项 CTest。全部构建与日志位于项目外。

| 验证 | 两种配置的结果 | 本批覆盖 |
| --- | --- | --- |
| CPU 单元测试 | 200 cases / 2,462 assertions | 原有回归；函数/原型/描述符/转换、GC 和重入、UTF-16、共享字节/视图、TypedArray 迭代器与转换、曲线与缓存 |
| Vulkan GPU | 199 assertions；validation=0 | 原有回归；clip-z 排序与反向深度、零数量 geometry/index 上传和 hooks/draw、空 fog/morph/wireframe、共享 TypedArray 写入不提前修改快照 |
| 扩展 Runtime 差分 | 7 scenarios / 15,345 conversions | 原生函数身份/捕获/接收者、继承与访问器、只读描述符/数组长度、转换顺序、UTF-16；随机 binary64 shortest string、长 radix/decimal、精确 halfway 与远尾 sticky |
| Storage 差分 | 20 scenarios | view/buffer 身份、偏移与范围、重叠 set、整数/clamped/float 转换、NaN 原始位、溢出中点、跨类型构造、属性 copy/clone、toNonIndexed 缺失值及原数组长度 |
| Curve 差分 | 6 concrete classes / 1,387 values and identity checks | 直线和二次/三次贝塞尔 2D/3D；采样、长度/缓存、target 别名、copy/clone、边界映射与开/闭 FrenetFrames |
| 原有 Runtime 与五组 JS 差分 | 全部通过 | Runtime 22 traces / 674 comparisons；原有几何/材质、core、helper、raycast、query 验证保持通过 |
| 移植审计 | 5 项自验通过；AST 解析错误 0 | 1,251 模块；49 partial-unverified、892 missing、290 vulkan-port-pending、20 dependency-unverified；verifiedComplete 仍全部 false |

扩展 Runtime 的转换结果逐值对照 Node，包含 NaN/Infinity/负零类别。Storage 对类型、字节/视图身份、数值及错误类别精确比较；Curve 的有限值容差由 compare-curves.mjs 声明，身份与缓存关系单独比较。独立只读审查另核对 50,000 个随机 double 字符串和 880 个精确中点/sticky 输入；这些是补充审查证据，不计为完整模块验收。

GPU 实际运行于 RTX 3070 Laptop；validation=0 表示未启用 Khronos 验证层。Linux/macOS、完整 WebGL/WebGPU 图像差分、全部动态 API、材质/纹理/节点/扩展仍未验收。Curve 与运行时的静态适配和剩余边界见 PORTING.md。

## 上一实施批次：2026-10-11

基准仍为 `11738a9d55e502fb484cefffcea3a66dc44e9fe9` / r187dev。Windows x64、MSVC 19.51；Debug 和 Release 全目标均成功构建，分别通过全部 9 项 CTest。构建产物与日志位于项目外，未重新创建仓库内 build 目录。

| 验证 | 两种配置的结果 | 本批覆盖 |
| --- | --- | --- |
| CPU 单元测试 | 163 cases / 1,911 assertions | 原有回归，以及公开分量、width/height 别名、旋转回调/复制/移动、自替换回调、运行时图与 GC、JSON 顺序、userData 共享引用 |
| Vulkan GPU | 168 assertions；validation=0 | 原有场景，以及无 needsUpdate 保持旧像素、部分范围上传、共享属性、索引更新、上传回调时序、早期 draw 缓冲保留、dispose/弱引用、属性 ID、上传回调重入拒绝和析构后 dispose |
| Runtime 差分 | 22 typed traces / 674 comparisons | 类型、undefined/null、NaN/Infinity/负零、键顺序、空位、别名/循环、直接赋值、回调顺序、Object3D 同步、userData 身份及 TypeError/RangeError 类别 |
| 移植审计 | 5 项自验通过；AST 解析错误 0 | 755 核心 + 496 addons 模块、119 目录、8 非 JS 资源；动态 API 盲区与未验收状态显式保留 |
| 原有五组 JS 差分 | 全部通过 | 几何/材质 3,472 values、core 1,741、helper 396、raycast 606、query 718 samples / 14,301 comparisons |

Runtime 差分精确比较类型、身份、属性/回调顺序、错误类别和整数；有限非整数使用 `2e-13 * max(1, abs(expected))`。普通 JSON 不再代替运行时身份/类型证据。GC 生命周期另由 C++ 单元测试验证。

GPU 是实际 Vulkan 像素测试，尚未建立完整 WebGL/WebGPU 图像差分 oracle。当前机器仍未启用 Khronos 验证层；Linux/macOS 验收也未执行。完整材质/纹理/节点/平台与动态语义仍待移植；全部 1,251 模块的 verifiedComplete 保持 false，不能把本批通过的用例扩展为模块全量一致性证明。

## 历史基线

基准：three.js r187dev，commit `11738a9d55e502fb484cefffcea3a66dc44e9fe9`。Windows x64，MSVC 19.51，CMake 4.3.1，Node.js 26.5.0；Vulkan 设备为 NVIDIA GeForce RTX 3070 Laptop GPU。

Debug 和 Release 均成功构建，均通过全部 7 项 CTest。

后续目录重构按 three.js 层级迁移头文件、测试、工具、示例和着色器；已重新完成 Debug 构建并通过全部 7 项 CTest。`src/` 与 `test/unit/src/` 的现有子目录均对应锁定 upstream，未建立空占位目录。此次构建产物位于项目外的临时目录。

| 验证 | 结果 | 覆盖 |
| --- | --- | --- |
| CPU 单元测试 | 145 cases / 1,760 assertions | 数学、场景图、相机、事件、共享资源、拾取、Group 身份 |
| Vulkan GPU 测试 | 113 assertions | 实际图形管线与像素读回；深度、混合、剔除、排序、雾、Morph、回调清屏/读回、生命周期 |
| 几何/材质差分 | 3,472 values / 12 geometry scenarios | TypedArray、属性变换、几何、材质、Morph、复制与非有限值 |
| Core/Camera/Scene 差分 | 1,741 values | 世界变换、投影、完整 JSON、资源缓存及虚拟序列化调用 |
| Helper 差分 | 396 values | Box2、Spherical、Cylindrical、Matrix2、裁剪平面克隆 |
| Raycast 差分 | 606 values | Mesh 交点、UV/法线/重心坐标、side/groups/drawRange、层级/图层、Morph、相机射线 |
| Query 差分 | 718 samples / 14,301 comparisons | 平面、线段、三角形、射线、视锥、退化/边界、NaN/Infinity/负零、target 别名 |

数值差分直接执行锁定 checkout 的 JavaScript。有限值容差在各脚本明确声明；查询套件对 NaN、Infinity、负零分别比较。GPU 测试覆盖指定场景，未建立全部 three.js 场景的图像等价证明。

GPU 测试记录 `validation=0`：当前机器没有 `VK_LAYER_KHRONOS_validation`，未声称通过验证层检查。活动渲染回调中的嵌套 render、setSize 仍显式拒绝；clear、readPixels 已按当前 GPU 绘制顺序验证。

离屏示例在验证时生成 512×512 图像：7 次 draw、14 个三角形，PNG 已目视检查。输出路径为 `build/parity/vulkan-basic.ppm` 和 `build/parity/vulkan-basic.png`；这些图像及构建产物已在后续清理中删除，可重新生成。

以下为当时执行的验证命令；重新验证前，先按 README 配置构建目录。

```powershell
cmake --build build/parity --config Debug --parallel 6
ctest --test-dir build/parity -C Debug --output-on-failure
cmake --build build/parity --config Release --parallel 6
ctest --test-dir build/parity -C Release --output-on-failure
./build/parity/bin/Debug/vulkan_basic.exe ./build/parity/vulkan-basic.ppm
```

当时清单仅枚举 755 个核心模块：42 个已有移植入口、423 个尚缺源码、290 个 renderer 模块等待对应 Vulkan 实现。当前清单已扩展到 1,251 个核心与 addons 模块，第三方依赖单列；详见 `PORTING.md`、`API-INVENTORY.md` 与 `port-status.json`。
