-- 全局场景目录：指定启动场景，并关联各场景的数据入口。
-- 场景内容保存在 data/ 中，可选行为脚本位于场景文件夹根目录。
return {
    startup = "Default",
    scenes = {
        {name = "Default", file = "Scene/Test/Default/data/scene.json"},
        {name = "TerrainDemo", file = "Scene/Test/TerrainDemo/data/scene.json"},
        {name = "POMTest", file = "Scene/Test/POMTest/data/scene.json"},
        {name = "Examples", file = "Scene/Test/Examples/data/scene.json"},
        {name = "GITestRoom", file = "Scene/Test/GITestRoom/data/scene.json"},
        {name = "GIWallRoom", file = "Scene/Test/GIWallRoom/data/scene.json"},
        {name = "WaterSandTest", file = "Scene/Test/WaterSandTest/data/scene.json"},
        {name = "ParticleWater", file = "Scene/Test/ParticleWater/data/scene.json"},
        {name = "ParticleSand", file = "Scene/Test/ParticleSand/data/scene.json"},
        {name = "ParticleBeach", file = "Scene/Test/ParticleBeach/data/scene.json"},
        {name = "ParticleEnclosed", file = "Scene/Test/ParticleEnclosed/data/scene.json"},
        {name = "GlassTest", file = "Scene/Test/GlassTest/data/scene.json"},
        {name = "Castle", file = "Scene/Test/GlobalIllumination/data/scene.json"},
        {name = "RayTracingTest", file = "Scene/Test/RayTracing/data/scene.json"},
        {name = "SoftMaterials", file = "Scene/Test/SoftMaterials/data/scene.json"},
        {name = "ClothMaterials", file = "Scene/Test/ClothMaterials/data/scene.json"},
        {name = "SoftPenetrationTest", file = "Scene/Test/SoftPenetrationTest/data/scene.json"},
        {name = "PlayerTest", file = "Scene/Test/PlayerTest/data/scene.json"},
        {name = "Museum", file = "Scene/Test/Museum/data/scene.json"},
        {name = "比奇堡", file = "Scene/Standard/比奇堡/data/scene.json"},
    
        {name = "新场景", file = "Scene/Test/新场景/data/scene.json"},
    },
}
