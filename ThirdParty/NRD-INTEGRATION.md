# NRD dependencies

This project vendors NVIDIA NRD 4.18.0, ShaderMake commit
`9c978c37ccd1c00b8669d633735823fe25ee3647`, and NVIDIA MathLib v11.
Their original licenses are included in their directories and under Licenses.

The Windows NRD build requires CMake 3.30 or newer.
The default Windows Vulkan build compiles SPIR-V using DXC from VULKAN_SDK;
no dependency downloads are performed during configuration. NRD is linked
statically. Its shader intermediates remain under the build directory.

Hardware per-pixel GI uses REBLUR_DIFFUSE and REBLUR_SPECULAR when denoising is enabled.
The diffuse signal is irradiance/pi before primary albedo modulation; the
specular signal is reflected radiance. The adapter supplies actual secondary
hit distance, world-space rigid and skeletal motion,
normal, view depth, and history confidence. Unsupported motion histories are
rejected. OpenGL image origin and clip-depth conventions are converted at the
adapter boundary. Diffuse and reflection pixel filtering are bypassed after successful NRD;
transmission has an independent REBLUR_SPECULAR instance. Reflection alpha
retains its positive validity contract and stores 1 + actual first hit distance.
The adapter normalizes specular hit distance using the traced roughness.

Build the engine, then run UtilitiesTools/TestNrdDiffuse.py from an x64 MSVC
developer shell for both NRD signals. Generated test files are isolated in
temporary directories.

## STBN sampling

Hardware per-pixel PBR uses NVIDIA STBN vec2 128x128x64 for diffuse path,
rough reflection and shadow directions, and NEE choices. The first diffuse
direction uses a reserved dimension before light-branch-dependent draws.
Fresh GI paths use fixed translated time slices. Translations decorrelate
streams but do not guarantee independent high-dimensional path samples.
DDGI, radiance cascades, Classic, software tracing and transmission retain
their previous sampling. Missing/invalid-size assets fall back to PCG.

The packed RGBA8 asset is 4 MiB, lives in the existing texture buffer/SSBO,
survives material-cache resets and is excluded from environment-only uploads.
No extra descriptor bindings or per-frame asset uploads are needed.
Assets/Textures/STBN/SOURCE.json records upstream provenance and SHA-256.
The upstream non-commercial license is retained there and in Licenses/STBN.txt.
Run UtilitiesTools/TestStbnSampling.py for provenance, actual GPU decoding,
sequence wrapping, stream separation, fallback and filtered sample statistics.
This sampling statistic is not a claim about scene image noise or performance.

## Temporal history and motion

NRD no longer resets because a generic geometry/probe refresh flag changed.
Compatible rigid/bone motion and geometry layout edits preserve denoiser
history while invalidating raw ray samples/probes. Settings, scene activation,
hard lighting changes, resize, camera cuts and projection jumps still reset.

Bone palettes are retained from the last successful input submission, not the
last UI frame. RayInputs rasterizes the interpolated previous world position
into one extra shared layer (13 without soft shadows, 15 with soft shadows).
NRD uses this guide for skeletal motion. Unsupported deformation,
animated UVs and incompatible materials reject history. Legacy transmission
and software filters continue to reject skeletal history conservatively.

REBLUR uses 30/6 diffuse and 24/4 specular main/fast history caps, local
8-pixel history reconstruction, 24/40 diffuse/specular prepass radii and
responsive accumulation below 0.15 specular roughness. Anti-firefly stays on.
No additional tuning controls are exposed in the normal UI.

TestNrdDiffuse.py covers rigid/deformation
motion, both NRD signals and abrupt-light history reset. RayMotionGpuTest.h is
a current-GL-context fixture for actual RayInputs skeletal motion and failed
submission/material rejection. Test executables are generated outside Assets.

## Continuous light edits

Sky uploads defer history invalidation until the solar direction is checked.
For hardware per-pixel GI, small continuous solar edits retain compatible NRD
history while raw ray/probe history is invalidated. Environment-only changes,
large solar jumps and intensity changes still restart incompatible history.
Other GI modes retain their previous environment invalidation behavior.

Solar and punctual-light edits select a responsive NRD profile for eight frames:
3 main / 1 fast / 1 stabilized frame, no sparse history reconstruction, and
more sensitive luminance rejection. Once editing stops, normal static caps
resume. Geometry motion alone does not select this global lighting profile.
This avoids restarting wide history reconstruction on every sun-drag frame,
while bounding the amount of obsolete illumination retained during edits.

Solar direction/radiance and punctual-light edits always invalidate soft-shadow
visibility history independently of NRD. The shadow masks store 8-bit visibility;
rounding a clipped old mask after temporal blending can otherwise pin obsolete
1/255 or 2/255 visibility over previously illuminated footprints. NRD irradiance
history remains independently controlled; a stationary receiver alone does not
make an old light's shadow mask reusable.

## Moving emissive occluders

Emitter motion still invalidates probe GI globally. Direct shadow history uses
a separate geometry-compatibility decision and retains swept old/new bounds
even for emissive meshes. Unchanged receivers outside these shadow footprints
keep their history; unknown deformation, layout edits and dirty-region overflow
still reject it conservatively.

Receivers inside moving-caster footprints use four fresh solar/local disk-shadow
samples instead of one. Source dimensions are kept stable between the one- and
four-sample paths. Unaffected receivers retain the original sample budget.

## Glass transmission denoising

Hardware PBR reflection and transmission use independent REBLUR_SPECULAR
instances, including when GI uses DDGI or radiance cascades. World-space GI
remains a direct reconstruction. Per-pixel GI and stochastic radiance-cascade
fallback use REBLUR_DIFFUSE; supported probe pixels bypass it.
Transmission resources are allocated only for scenes that contain transmission.
The legacy temporal/spatial filter bypasses each signal only after that signal's
NRD dispatch succeeds. Unsupported hardware / Classic / software retain fallback.

Transmitted alpha retains positive validity and carries 1 + the mean distance
of the dominant per-channel paths, including interfaces and internal reflections /
total internal reflections. Rough transmission uses its first traced hit.
Two immutable receiver guide banks are appended after all existing shared image
layers. Path keys distinguish receiver instances and internal reflection routes;
receiver movement / path changes reject history even if the glass itself is
stationary. All spectral receiver routes contribute to the combined path key
and receiver centroid, allowing static dispersion to accumulate safely; unsupported
correspondences still reject temporal reuse. Invalid / blocked rays remain unfilled.
The compact transmission profile uses 16/4/8 main/fast/stabilized caps, or 3/1/1
while lighting, geometry or the camera changes, with 2-pixel prepass / maximum blur radii to preserve transmitted texture detail.

This is conservative glass-surface reprojection with receiver validation, not a
curvature-aware primary surface replacement. Rapid camera / glass motion can
reject history rather than preserving an incorrect refraction correspondence.
Reflection and transmission histories are separate; enabling one never makes
the other read its samples. Original sampling and branch budgets are unchanged.

RC skeletal motion now occupies a dedicated layer after RC metadata. Shared
image initialization uses the exact same layer-count calculation as allocation,
so a stable viewport no longer reinitializes an already shared image each frame.
TestNrdDiffuse.py also exercises transmission noise / metadata, path changes,
receiver motion, dispersion, invalid rays and hard history reset on the GPU.

## Delta reflection and transmitted receiver guides

Opaque delta reflections use the same cached consistent-normal interpolation
bound as glass, at primary and recursively hit mirror surfaces. This prevents
smooth shading normals from sending rays below their geometric triangle and
turning valid mirror pixels into artificial black radiance.

Transmission stores two receiver position/key banks plus two normal/roughness
banks. Opaque receiver frames are transported into the primary view direction;
NRD gets the virtual receiver depth, receiver roughness and corresponding virtual
surface motion. Receiver/path validation still rejects incompatible history.
Environment or ambiguous spectral receivers retain conservative primary guides.
The bounded virtual mapping does not model curved-interface ray differentials.
This keeps lighting/shadow noise behind smooth glass from being classified as
an almost deterministic zero-roughness mirror signal. Sampling stays unchanged.

Receiver normals use octahedral packing with 24-bit receiver albedo in the spare
component. Transmission radiance is demodulated before REBLUR and remodulated
afterwards, preventing receiver texture lines from being filtered as lighting
noise. Emissive, unlit and metallic receivers use unit albedo; dark channels
are bounded at 0.04. The signal is unchanged without filtering, and no extra
shared-image layers are allocated for the albedo guide.

## Radiance cascade fallback denoising

RC enables REBLUR_DIFFUSE only for stochastic fallback pixels. Prepare marks
supported probe reconstruction as out of denoising range; resolve leaves those
pixels and their alpha metadata untouched. Reprojection rejects a previously
supported pixel when it becomes fallback, preventing probe lighting history
from entering the stochastic estimate. Fallback rays now carry their actual
mean first-hit distance, including shared representatives. Reflection and
transmission keep independent NRD histories. DDGI routing is unchanged.

Bounded sun rotation in RC refreshes probe lighting and rejects raw lighting
history while retaining compatible NRD reflection / fallback history, using
the responsive moving-light profile. An environment rebake caused by that sun
edit must not force NRD to restart each frame. Unrelated environment changes,
radiance changes and large sun jumps still invalidate history.

RC retains STBN for its screen-pixel reflection, transmission and shadow ray
passes, just like per-pixel GI mode. Probe tracing and integration keep their
existing sampling; switching GI must not degrade independent pixel signals.
