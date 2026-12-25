# Used for libraries that ship in the installer and would otherwise record the build folder (and so the Windows user name)
# inside the DLL. faad2:  vcpkg install faad2:x64-windows --classic --x-install-root=build/vcpkg_dab --overlay-triplets=cmake/triplets
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE dynamic)
set(VCPKG_LINKER_FLAGS "/PDBALTPATH:%_PDB%")
