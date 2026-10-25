"""Build a round brilliant: 57 optical facets plus a 16-sided thin girdle."""
from pathlib import Path
import argparse
import math
from BuildLowPolyDiamond import write_convex_obj


def build(output):
    table_radius, star_radius, lower_radius = .55, .78, .28
    crown_height = (1-table_radius)*math.tan(math.radians(34.5))
    girdle_height, pavilion_depth = .025, math.tan(math.radians(40.75))
    star_height = crown_height*(1-(star_radius*math.cos(math.pi/8)-table_radius)/(1-table_radius))
    lower_height = -girdle_height-pavilion_depth*(1-lower_radius*math.cos(math.pi/8))
    center = (crown_height-girdle_height-pavilion_depth)/2
    vertices = []

    def ring(count, radius, height, rotation=0):
        first = len(vertices)
        for i in range(count):
            angle = math.tau*i/count+rotation+math.pi/8
            vertices.append((radius*math.cos(angle), height-center, radius*math.sin(angle)))
        return list(range(first, len(vertices)))

    table = ring(8, table_radius, crown_height)
    star = ring(8, star_radius, star_height, math.pi/8)
    upper = ring(16, 1, 0)
    lower = ring(16, 1, -girdle_height)
    halves = ring(8, lower_radius, lower_height, math.pi/8)
    tip = len(vertices)
    vertices.append((0, -girdle_height-pavilion_depth-center, 0))
    faces = [table]
    for i in range(8):
        j, previous = (i+1) % 8, (i-1) % 8
        even, odd, next_even = 2*i, 2*i+1, (2*i+2) % 16
        # Crown: eight stars, eight coplanar bezel kites, sixteen upper halves.
        faces += [[table[i], table[j], star[i]],
                  [table[i], star[i], upper[even], star[previous]],
                  [star[i], upper[even], upper[odd]],
                  [star[i], upper[odd], upper[next_even]]]
        # Pavilion: eight coplanar main kites and sixteen lower halves.
        faces += [[lower[even], halves[i], tip, halves[previous]],
                  [halves[i], lower[even], lower[odd]],
                  [halves[i], lower[odd], lower[next_even]]]
    for i in range(16):
        j = (i+1) % 16
        faces.append([upper[i], upper[j], lower[j], lower[i]])
    write_convex_obj(output, vertices, faces, 'BrilliantDiamond', 110)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path,
                        default=Path(__file__).resolve().parents[1]/'Assets/Models/BrilliantDiamond.obj')
    build(parser.parse_args().output)
