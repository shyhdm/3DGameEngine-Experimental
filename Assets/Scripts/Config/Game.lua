-- 全局场景目录：指定启动场景，并关联各场景的数据入口。
-- 场景内容保存在 data/ 中，可选行为脚本位于场景文件夹根目录。
return {
    startup = "Default",
    scenes = {
        {name = "Default", file = "Scene/Default/data/scene.json"},
        {name = "TerrainDemo", file = "Scene/TerrainDemo/data/scene.json"},
        {name = "POMTest", file = "Scene/POMTest/data/scene.json"},
        {name = "Examples", file = "Scene/Examples/data/scene.json"},
        {name = "GITestRoom", file = "Scene/GITestRoom/data/scene.json"},
        {name = "GIWallRoom", file = "Scene/GIWallRoom/data/scene.json"},
        {name = "GlassTest", file = "Scene/GlassTest/data/scene.json"},
        {name = "Castle", file = "Scene/GlobalIllumination/data/scene.json"},
        {name = "RayTracingTest", file = "Scene/RayTracing/data/scene.json"},
        {name = "SoftPenetrationTest", file = "Scene/SoftPenetrationTest/data/scene.json"},
        {name = "PlayerTest", file = "Scene/PlayerTest/data/scene.json"},
        {name = "Museum", file = "Scene/Museum/data/scene.json"},
        {name = "比奇堡", file = "Scene/比奇堡/data/scene.json"},
    },
}
