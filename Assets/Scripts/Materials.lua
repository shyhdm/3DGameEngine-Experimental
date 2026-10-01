-- 贴图路径相对于 Assets；GGX 使用全部 PBR 输入，Blinn-Phong 忽略金属度与粗糙度。
-- 可选贴图：texture（颜色）、normalTexture（OpenGL +Y 切线空间法线）、
-- metallicTexture、roughnessTexture、aoTexture（均读取 R 通道）、emissiveTexture。
-- 颜色与自发光贴图按 sRGB 解码，其他贴图为线性数据；所有贴图共用 tiling。
-- metallic/roughness 为贴图乘数；使用金属度贴图时通常设置 metallic=1。
-- normalScale=1，aoStrength=1；自发光需 emissiveStrength>0，emissiveColor 默认白色。
-- specular/shininess/diffuse 控制 Lambert + Blinn-Phong；GGX 使用 metallic/roughness。
-- 表名（如 Standard）只用于界面显示，可自由重命名；id 是固定引用，创建后不要修改。
-- Prefabs.lua 的 material 填写 id；修改显示名称不需要同步修改引用。
-- texture 相对于 Assets；省略 texture 表示纯色。当前支持 StandardLighting 着色器。
-- 在此添加新的命名表即可新增材质，重新启动程序后加载，无需重新编译 C++。
return {
    Standard = {
        id = "material.standard",
        shader = "StandardLighting",
        color = {1, 1, 1},
        specular = 0.25, shininess = 32,
    },
    Checkerboard = {
        id = "material.checkerboard",
        shader = "StandardLighting",
        texture = "Textures/checker.png",
        color = {1, 1, 1},
        tiling = {1, 1},
        specular = 0.03, shininess = 8,
    },
}
