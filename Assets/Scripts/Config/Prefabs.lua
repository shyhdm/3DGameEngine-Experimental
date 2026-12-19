-- 按列表顺序显示；分组使用 { group = 名称, prefabs = { 预置件列表 } }。
local diamond = {
    name = "钻石",
    id = "material.diamond", shader = "Diamond",
    color = {1, 1, 1}, metallic = 0, roughness = 0.04,
    transmission = 1, ior = 1.5, thickness = 0.7,
    dispersion = 2,
}

return {
    {
        name = "Cube",
        model = "Cube", collision = "Box",
        color = {0.75, 0.18, 0.10}, specular = 0.25, shininess = 32,
    },

    {
        name = "Plane",
        model = "Plane", collision = "Plane",
        color = {0.55, 0.60, 0.65}, specular = 0.05, shininess = 8,
    },

    {
        name = "Sphere",
        model = "Sphere", collision = "Sphere",
        color = {0.12, 0.35, 0.85}, specular = 0.65, shininess = 96,
    },

    {
        name = "Cylinder",
        model = "Cylinder", collision = "Cylinder",
        color = {0.16, 0.60, 0.28}, specular = 0.20, shininess = 24,
    },

    {
        name = "Cone",
        model = "Cone", collision = "Cone",
        color = {0.85, 0.55, 0.12}, specular = 0.15, shininess = 16,
    },

    {
        name = "Capsule",
        model = "Capsule", collision = "Capsule",
        color = {0.55, 0.22, 0.75}, specular = 0.45, shininess = 64,
    },

    {
        name = "Torus",
        model = "Torus", collision = "Torus",
        color = {0.12, 0.65, 0.65}, specular = 0.50, shininess = 64,
    },

    {
        name = "TriangularPrism",
        model = "TriangularPrism", collision = "TriangularPrism",
        color = {0.20, 0.55, 0.80}, specular = 0.50, shininess = 64,
    },

    {
        name = "Suzanne",
        model = "Models/Suzanne.obj", collision = "ConvexMesh",
        maxVertices = 64,
        color = {0.55, 0.58, 0.65}, specular = 0.35, shininess = 48,
    },

    {
        name = "小钻石", templateId = "低多边形钻石",
        model = "Models/LowPolyDiamond.obj", collision = "ConvexMesh",
        maxVertices = 32,
        color = {1, 1, 1}, material = diamond,
    },

    {
        name = "大钻石", templateId = "prefab.diamond.brilliant",
        model = "Models/BrilliantDiamond.obj", collision = "ConvexMesh",
        maxVertices = 64,
        color = {1, 1, 1}, material = diamond,
    },

    {
        name = "Ground",
        model = "Plane", collision = "Box",
        color = {1, 1, 1}, static = true, groundSlab = true,
        material = "material.checkerboard",
        specular = 0.03, shininess = 8,
    },

    {
        name = "Pineapple_House",
        model = "Models/Pineapple_House_20K.glb", collision = "ConvexMesh",
        static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
    },

    {
        name = "Rock_House",
        model = "Models/Rock_House.glb", collision = "ConvexMesh",
        static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
    },

    {
        name = "Squidward_House",
        model = "Models/Squidward_House.glb", collision = "ConvexMesh",
        static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
    },

    {
        name = "海绵宝宝马路",
        model = "Models/SpongeBobRoad/SpongeBobRoad.glb", collision = "Box",
        static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
        maxVertices = 64,
    },

    {
        group = "体积软体", prefabs = {
            {
                name = "橡胶", templateId = "prefab.soft.rubber",
                model = "Models/SoftSamples/Rubber.glb",
                collision = "ConvexMesh", physicsType = "Soft", softMaterial = "橡胶", density = 10,
            },
            {
                name = "果冻", templateId = "prefab.soft.jelly",
                model = "Models/SoftSamples/Jelly.glb",
                collision = "ConvexMesh", physicsType = "Soft", softMaterial = "果冻", density = 10,
            },
            {
                name = "普通海绵", templateId = "prefab.soft.sponge.regular",
                model = "Models/SoftSamples/Sponge.glb",
                collision = "ConvexMesh", physicsType = "Soft", softMaterial = "普通海绵", density = 10,
            },
            {
                name = "记忆海绵", templateId = "prefab.soft.sponge",
                model = "Models/SoftSamples/Sponge.glb", color = {1, 0.57, 0.32},
                collision = "ConvexMesh", physicsType = "Soft", softMaterial = "记忆海绵", density = 10,
            },
        },
    },
    {
        group = "表面软体", prefabs = {
            {
                name = "泡泡", templateId = "prefab.surface.bubble",
                model = "Sphere", collision = "Sphere", physicsType = "Surface",
                scale = {1.3, 1.3, 1.3}, tension = 0.030, gasDensity = 1.204, pressure = 1.000, volumeConstraint = 0.850,
                surfaceDamping = 0.000, linearDamping = 0.200, collisionLoss = 0.000, filmStiffness = 0.520,
                material = {id="material.bubble", name="泡泡", shader="Bubble"},
                color = {1, 1, 1}, roughness = 0.045, doubleSided = true,
                alphaMode = "BLEND", opacity = 0.82, iridescence = 0.95,
                iridescenceIor = 1.33, iridescenceThicknessMin = 85, iridescenceThicknessMax = 680,
            },
            {
                name="丝绸", templateId="prefab.surface.silk", cloth="Silk",
                model="Cube", collision="Box", physicsType="Surface", scale={2.4,0.012,2.4},
                surfaceDamping=0.22, collisionLoss=0.25,
                material={id="material.cloth.Silk", name="丝绸", shader="Anisotropy"},
                color={0.48,0.014,0.048}, roughness=0.25, doubleSided=true, anisotropy=.82,
                texture="Textures/Cloth/Silk.png", normalTexture="Textures/Cloth/SilkNormal.png",
                normalScale=0.22, tilingX=6, tilingY=6,
            },
            {
                name="棉布", templateId="prefab.surface.cotton", cloth="Cotton",
                model="Cube", collision="Box", physicsType="Surface", scale={2.4,0.012,2.4},
                surfaceDamping=0.22, collisionLoss=0.25,
                material={id="material.cloth.Cotton", name="棉布", shader="Sheen"},
                color={0.91,0.79,0.61}, roughness=0.84, doubleSided=true, sheenColor={.42,.36,.27}, sheenRoughness=.72,
                texture="Textures/Cloth/Cotton.png", normalTexture="Textures/Cloth/CottonNormal.png",
                normalScale=0.58, tilingX=5, tilingY=5,
            },
            {
                name="牛仔布", templateId="prefab.surface.denim", cloth="Denim",
                model="Cube", collision="Box", physicsType="Surface", scale={2.4,0.012,2.4},
                surfaceDamping=0.22, collisionLoss=0.25,
                material={id="material.cloth.Denim", name="牛仔布", shader="Sheen"},
                color={0.068,0.145,0.29}, roughness=0.74, doubleSided=true, sheenColor={.12,.2,.36}, sheenRoughness=.58,
                texture="Textures/Cloth/Denim.png", normalTexture="Textures/Cloth/DenimNormal.png",
                normalScale=0.83, tilingX=4, tilingY=4,
            },
            {
                name="皮革", templateId="prefab.surface.leather", cloth="Leather",
                model="Cube", collision="Box", physicsType="Surface", scale={2.4,0.012,2.4},
                surfaceDamping=0.22, collisionLoss=0.25,
                material={id="material.cloth.Leather", name="皮革", shader="StandardLighting"},
                color={0.29,0.089,0.033}, roughness=0.41, doubleSided=true, metallic=0,
                texture="Textures/Cloth/Leather.png", normalTexture="Textures/Cloth/LeatherNormal.png",
                normalScale=0.68, tilingX=4, tilingY=4,
            },
        },
    },
    {
        group = "Example Models",
        prefabs = {
            {
                name = "ABeautifulGame",
                model = "Models/SampleAssets/ABeautifulGame.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "AnisotropyBarnLamp",
                model = "Models/SampleAssets/AnisotropyBarnLamp.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "CarbonFibre",
                model = "Models/SampleAssets/CarbonFibre.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "CarConcept",
                model = "Models/SampleAssets/CarConcept.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "ChairDamaskPurplegold",
                model = "Models/SampleAssets/ChairDamaskPurplegold.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "ChronographWatch",
                model = "Models/SampleAssets/ChronographWatch.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "CommercialRefrigerator",
                model = "Models/SampleAssets/CommercialRefrigerator.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "DiffuseTransmissionPlant",
                model = "Models/SampleAssets/DiffuseTransmissionPlant.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "DiffuseTransmissionTeacup",
                model = "Models/SampleAssets/DiffuseTransmissionTeacup.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "DragonAttenuation",
                model = "Models/SampleAssets/DragonAttenuation.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "DragonDispersion",
                model = "Models/SampleAssets/DragonDispersion.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "GlamVelvetSofa",
                model = "Models/SampleAssets/GlamVelvetSofa.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "GlassBrokenWindow",
                model = "Models/SampleAssets/GlassBrokenWindow.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "GlassHurricaneCandleHolder",
                model = "Models/SampleAssets/GlassHurricaneCandleHolder.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "GlassVaseFlowers",
                model = "Models/SampleAssets/GlassVaseFlowers.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "IridescenceAbalone",
                model = "Models/SampleAssets/IridescenceAbalone.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "IridescenceLamp",
                model = "Models/SampleAssets/IridescenceLamp.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "IridescentDishWithOlives",
                model = "Models/SampleAssets/IridescentDishWithOlives.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "MaterialsVariantsShoe",
                model = "Models/SampleAssets/MaterialsVariantsShoe.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "MosquitoInAmber",
                model = "Models/SampleAssets/MosquitoInAmber.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "PotOfCoals",
                model = "Models/SampleAssets/PotOfCoals.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "PotOfCoalsAnimationPointer",
                model = "Models/SampleAssets/PotOfCoalsAnimationPointer.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "SheenChair",
                model = "Models/SampleAssets/SheenChair.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "SheenCloth",
                model = "Models/SampleAssets/SheenCloth.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "SheenWoodLeatherSofa",
                model = "Models/SampleAssets/SheenWoodLeatherSofa.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "SpecularSilkPouf",
                model = "Models/SampleAssets/SpecularSilkPouf.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "SponzaGI",
                model = "Models/GlobalIllumination/SponzaGI.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "Sponza",
                model = "Models/SampleAssets/Sponza.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "StainedGlassLamp",
                model = "Models/SampleAssets/StainedGlassLamp.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "SunglassesKhronos",
                model = "Models/SampleAssets/SunglassesKhronos.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "ToyCar",
                model = "Models/SampleAssets/ToyCar.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "TrafficCone",
                model = "Models/SampleAssets/TrafficCone.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "AntiqueCamera",
                model = "Models/SampleAssets/AntiqueCamera.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "Avocado",
                model = "Models/SampleAssets/Avocado.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "BarramundiFish",
                model = "Models/SampleAssets/BarramundiFish.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "BoomBox",
                model = "Models/SampleAssets/BoomBox.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "BrainStem",
                model = "Models/SampleAssets/BrainStem.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "CesiumMan",
                model = "Models/SampleAssets/CesiumMan.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "CesiumMilkTruck",
                model = "Models/SampleAssets/CesiumMilkTruck.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "Corset",
                model = "Models/SampleAssets/Corset.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "DamagedHelmet",
                model = "Models/SampleAssets/DamagedHelmet.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "Duck",
                model = "Models/SampleAssets/Duck.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "FlightHelmet",
                model = "Models/SampleAssets/FlightHelmet.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "Fox",
                model = "Models/SampleAssets/Fox.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "IridescenceSuzanne",
                model = "Models/SampleAssets/IridescenceSuzanne.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "Lantern",
                model = "Models/SampleAssets/Lantern.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "LightsPunctualLamp",
                model = "Models/SampleAssets/LightsPunctualLamp.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "MandarinOrange",
                model = "Models/SampleAssets/MandarinOrange.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "PlaysetLightTest",
                model = "Models/SampleAssets/PlaysetLightTest.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "RiggedFigure",
                model = "Models/SampleAssets/RiggedFigure.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "RiggedSimple",
                model = "Models/SampleAssets/RiggedSimple.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "ScatteringSkull",
                model = "Models/SampleAssets/ScatteringSkull.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "SciFiHelmet",
                model = "Models/SampleAssets/SciFiHelmet.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "USDShaderBallForGltf",
                model = "Models/SampleAssets/USDShaderBallForGltf.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "VirtualCity",
                model = "Models/SampleAssets/VirtualCity.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },

            {
                name = "WaterBottle",
                model = "Models/SampleAssets/WaterBottle.glb", collision = "ConvexMesh",
                static = true, density = 10, color = {1, 1, 1}, material = "material.standard",
            },
            {
                name = "BreakfastRoom",
                model = "Models/GlobalIllumination/BreakfastRoom.glb", collision = "ConvexMesh",
                static = true, color = {1, 1, 1}, material = "material.standard",
            },
        },
    },
}
