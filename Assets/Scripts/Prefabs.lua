-- 预制件配置：名称用于列表显示及 scene.spawn("名称", x, y, z, size)。
-- model：内置模型名，或相对于 Assets 的 OBJ 路径。
-- collision：碰撞形状；导入模型通常选择 ConvexMesh 自动生成凸包。
-- color：RGB，范围 0～1；order：面板排列顺序。
-- material：Materials.lua 中的固定 id，不是显示名称；省略时使用 material.standard。
-- 可选参数：density（密度，默认 10）、static（静态，默认 false）、maxVertices（凸包顶点上限，默认 64）。
return {
    Cube = {
        order = 1, model = "Cube", collision = "Box",
        color = {0.75, 0.18, 0.10}, specular = 0.25, shininess = 32,
    },
    Plane = {
        order = 2, model = "Plane", collision = "Plane",
        color = {0.55, 0.60, 0.65}, specular = 0.05, shininess = 8,
    },
    Sphere = {
        order = 3, model = "Sphere", collision = "Sphere",
        color = {0.12, 0.35, 0.85}, specular = 0.65, shininess = 96,
    },
    Cylinder = {
        order = 4, model = "Cylinder", collision = "Cylinder",
        color = {0.16, 0.60, 0.28}, specular = 0.20, shininess = 24,
    },
    Cone = {
        order = 5, model = "Cone", collision = "Cone",
        color = {0.85, 0.55, 0.12}, specular = 0.15, shininess = 16,
    },
    Capsule = {
        order = 6, model = "Capsule", collision = "Capsule",
        color = {0.55, 0.22, 0.75}, specular = 0.45, shininess = 64,
    },
    Torus = {
        order = 7, model = "Torus", collision = "Torus",
        color = {0.12, 0.65, 0.65}, specular = 0.50, shininess = 64,
    },
    Suzanne = {
        order = 8, model = "Models/Suzanne.obj", collision = "ConvexMesh",
        maxVertices = 64,
        color = {0.55, 0.58, 0.65}, specular = 0.35, shininess = 48,
    },
    Pineapple_House = {
        order = 10, model = "Models/Pineapple_House_20K.glb", collision = "ConvexMesh",
        static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
        -- GLB 内嵌材质；静态房屋与顶部、三扇门窗按节点铰链原点组装，角度 -100°..0°。
    },
    Ground = {
        order = 9, model = "Plane", collision = "Box",
        color = {1, 1, 1}, static = true, groundSlab = true,
        material = "material.checkerboard", tilingX = 150, tilingY = 150,
        specular = 0.03, shininess = 8,
    },
}
