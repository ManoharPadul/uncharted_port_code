# Source checkpoint before the independent local investigation

This snapshot preserves the user's current main source before new audit work.
It is not a release claim: black weapons, some floating/clipping, pub crashes
and heavy-scene FPS remain unresolved. Working DOF and centered save UI remain.

Game data, saves, caches, executables, local captures and logs are excluded.
Existing tracked UI artwork stays as already tracked; no official dump artwork
is added by this checkpoint. No new upstream implementation is imported.

The fsr-vulkan submodule stays pinned to its existing upstream commit. Two
pre-existing local changes in that submodule are preserved as
`patches/fsr-vulkan-local-20261018.patch` instead of trying to push into another
owner's repository. To reproduce that local dependency state on a clean clone:

```powershell
git submodule update --init --recursive
git -C gpu/third_party/fsr-vulkan apply --check ../../../patches/fsr-vulkan-local-20261018.patch
git -C gpu/third_party/fsr-vulkan apply ../../../patches/fsr-vulkan-local-20261018.patch
```

Do not apply twice. Already-patched working trees do not need it. This records
the existing dependency state; it does not establish those changes as a fix for
the current gun, physics, crash or performance symptoms.
