"""Check the shared solver and particle assets against OpenGL_Physx without loading a scene."""
import argparse
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", required=True, type=Path, help="Original OpenGL_Physx project containing Assets")
    args = parser.parse_args()
    assets = Path(__file__).resolve().parents[2] / "Assets"
    def solver(project):
        text = (project / "src/Physics/Particle/SharedParticleSimulation.h").read_text("utf-8-sig")
        return [line.strip() for line in text.splitlines() if line.strip() and line.strip() not in
                ("namespace engine::particles {", "} // namespace engine::particles")]
    assert solver(args.source) == solver(assets.parent), "PBD shared solver differs"
    shaders = list((assets / "Shaders/Particle").glob("*.glsl"))+list((assets / "Shaders/Particle").glob("*.comp"))
    assert len(shaders)==10
    for path in shaders:
        source = args.source / "Assets/Shaders" / path.name
        assert source.read_text("utf-8-sig") == path.read_text("utf-8-sig"), path
    assert (assets / "Textures/Particle/checker.png").read_bytes() == (args.source / "Assets/Textures/checker.png").read_bytes()


if __name__ == "__main__":
    main()
