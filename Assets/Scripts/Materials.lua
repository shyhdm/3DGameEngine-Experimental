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
