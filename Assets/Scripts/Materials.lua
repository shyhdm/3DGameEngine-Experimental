-- 材质名称会自动出现在预制件预览和对象属性的材质下拉框中。
-- texture 相对于 Assets；省略 texture 表示纯色。当前支持 Lit 着色器。
-- 在此添加新的命名表即可新增材质，重新启动程序后加载，无需重新编译 C++。
return {
    Solid = {
        shader = "Lit",
        color = {1, 1, 1},
        specular = 0.25, shininess = 32,
    },
    Checkerboard = {
        shader = "Lit",
        texture = "Textures/checker.png",
        color = {1, 1, 1},
        tiling = {1, 1},
        specular = 0.03, shininess = 8,
    },
    RedPlastic = {
        shader = "Lit",
        color = {0.8, 0.1, 0.1},
        specular = 0.35, shininess = 48,
        metallic = 0,
    },
}
