# PhysX SDK subset

PhysX 5.10.0, Windows x64 Release, vc143 MD. The archive contains the engine's matching headers, the relevant SDK helper sources, the five runtime DLLs, four import libraries and the V-HACD 2.3 sources from Blast. It was assembled from the SDK used to build this project. The original SDK was a source snapshot without Git metadata. Its exact upstream commit is unknown.

CMake checks SHA-256 before the first extraction into the build tree and compiles CCT, FEM helpers, extensions and V-HACD with the application CRT. No CUDA compiler is needed to consume these prebuilt DLLs. For a different SDK, set PHYSX_ROOT, PHYSX_BINARY_DIR and ENGINE_VHACD_ROOT together in a fresh build directory. Keep headers, import libraries and GPU DLL from the same build.

When updating, replace the archive and SHA-256 in cmake/PhysX.cmake together. Preserve the [notices](../../Licenses/ThirdParty/PhysX/) in distributions.
