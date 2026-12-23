"""Check native material defaults and particle assets against OpenGL_Physx without loading a scene."""
import argparse
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", required=True, type=Path, help="Original OpenGL_Physx project containing Assets")
    args = parser.parse_args()
    assets = Path(__file__).resolve().parents[2] / "Assets"
    # The new solver has distinct fluid and granular actors. Preserve
    # reference material parameters, not the old shared-grid implementation.
    def material_defaults(project):
        text = (project / "src/Physics/Particle/SharedParticleSimulation.h").read_text("utf-8-sig")
        args = text.split("createPBDMaterial(", 1)[1].split(")", 1)[0]
        return "".join(args.split()).replace("solid_", "sand")
    assert material_defaults(args.source) == material_defaults(assets.parent), "PBD material defaults differ"
    shaders = list((assets / "Shaders/Particle").glob("*.glsl"))+list((assets / "Shaders/Particle").glob("*.comp"))
    assert len(shaders)==10
    for path in shaders:
        source = args.source / "Assets/Shaders" / path.name
        assert source.read_text("utf-8-sig") == path.read_text("utf-8-sig"), path
    assert (assets / "Textures/Particle/checker.png").read_bytes() == (args.source / "Assets/Textures/checker.png").read_bytes()


if __name__ == "__main__":
    main()
