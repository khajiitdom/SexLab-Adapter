set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)

# Let vcpkg discover the active Visual Studio instance from the environment.
# Local machines may use VS 2022 BuildTools, while GitHub-hosted windows-2022
# runners use the VS 2022 Enterprise installation.
